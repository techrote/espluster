#include "target005c.h"
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "hardware/pio_instructions.h"
#include "serial005c.pio.h"
#include "psram005c_spi_quad.pio.h"
#include <string.h>
enum { CLK=24, CE=25, DQ=26 };
#define MASK (UINT32_C(63)<<CLK)
#define SIDE_IDLE pio_encode_sideset(2,2)
static void sio_idle(void){
    gpio_init(CE);gpio_put(CE,1);gpio_set_dir(CE,GPIO_OUT);
    gpio_init(CLK);gpio_put(CLK,0);gpio_set_dir(CLK,GPIO_OUT);
    for(uint i=DQ;i<DQ+4;i++)gpio_init(i);
}
/* Build-only experiment. Reconfiguring PIO on each block is deliberately
 * conservative and slow. CPU timeout is detection, NOT an independent
 * CE cutoff. All PIO2 ownership is exclusive to this serialized specimen. */
static bool transaction(b005c_target *t,int kind,const uint32_t *tx,unsigned ntx,uint32_t *rx,unsigned nrx,unsigned bits){
    if(!t||t->terminal||!t->attempted||!t->sys_hz||clock_get_hz(clk_sys)!=t->sys_hz)return false;
    PIO p=pio2;
    for(uint i=0;i<4;i++)if(pio_sm_is_claimed(p,i))return false;
    const struct pio_program *prog=kind==0?&psram005c_serial_program:kind==1?&psram005c_spi_read16_program:&psram005c_spi_write12_program;
    if(!pio_can_add_program(p,prog))return false;
    int sm=pio_claim_unused_sm(p,false);if(sm<0)return false;
    uint off=pio_add_program(p,prog);pio_sm_config c=kind==0?psram005c_serial_program_get_default_config(off):kind==1?psram005c_spi_read16_program_get_default_config(off):psram005c_spi_write12_program_get_default_config(off);
    sm_config_set_sideset_pins(&c,CLK);sm_config_set_out_pins(&c,DQ,4);sm_config_set_set_pins(&c,DQ,4);sm_config_set_in_pins(&c,kind==0?DQ+1:DQ);
    sm_config_set_out_shift(&c,false,kind!=1,32);sm_config_set_in_shift(&c,false,kind!=2,32);
    sm_config_set_fifo_join(&c,kind==2?PIO_FIFO_JOIN_TX:PIO_FIFO_JOIN_NONE);
    uint32_t max_pio=4u*t->requested_hz;uint32_t div=kind==0?1u:(t->sys_hz+max_pio-1u)/max_pio;if(!div)div=1;
    /* 6 PIO cycles/serial bit: 20–25MHz ID at 120–150MHz system clock. */
    sm_config_set_clkdiv(&c,(float)div);
    sio_idle();pio_sm_init(p,(uint)sm,off,&c);pio_sm_set_pins_with_mask(p,(uint)sm,UINT32_C(1)<<CE,MASK);
    pio_sm_set_consecutive_pindirs(p,(uint)sm,CLK,2,true);pio_sm_set_consecutive_pindirs(p,(uint)sm,DQ,4,false);
    if(kind==0){pio_sm_put(p,(uint)sm,bits-1u);pio_sm_exec_wait_blocking(p,(uint)sm,pio_encode_pull(false,true)|SIDE_IDLE);pio_sm_exec_wait_blocking(p,(uint)sm,pio_encode_mov(pio_x,pio_osr)|SIDE_IDLE);}
    for(unsigned i=0;i<ntx;i++)pio_sm_put(p,(uint)sm,tx[i]);
    if(kind!=1)pio_sm_put(p,(uint)sm,0); /* sentinel, fits unjoined serial or joined write FIFO */
    pio_sm_exec_wait_blocking(p,(uint)sm,pio_encode_nop()|SIDE_IDLE);pio_interrupt_clear(p,0);
    pio_gpio_init(p,CLK);for(uint i=DQ;i<DQ+4;i++)pio_gpio_init(p,i);pio_gpio_init(p,CE);
    sleep_us(1);uint64_t until=time_us_64()+12;
    pio_sm_set_enabled(p,(uint)sm,true);
    while(!pio_interrupt_get(p,0)&&time_us_64()<until)tight_loop_contents();
    bool ok=pio_interrupt_get(p,0);
    /* Establish CE high through SIO before disabling/releasing the SM.
     * This is software recovery, not an authenticated reset ordering. */
    gpio_set_function(CE,GPIO_FUNC_SIO);gpio_set_function(CLK,GPIO_FUNC_SIO);
    for(uint i=DQ;i<DQ+4;i++)gpio_set_function(i,GPIO_FUNC_SIO);
    pio_sm_set_enabled(p,(uint)sm,false);
    if(pio_sm_get_rx_fifo_level(p,(uint)sm)!=nrx)ok=false;
    if(ok)for(unsigned i=0;i<nrx;i++)rx[i]=pio_sm_get(p,(uint)sm);
    pio_interrupt_clear(p,0);pio_sm_clear_fifos(p,(uint)sm);pio_remove_program(p,prog,off);pio_sm_unclaim(p,(uint)sm);sleep_us(1);
    if(!ok)t->terminal=true;
    return ok;
}
static bool identify(void *ctx,uint8_t id[8]){
    b005c_target *t=ctx;if(!t||!t->cold_session||t->attempted||t->terminal)return false;
    t->attempted=true;sio_idle();sleep_us(200);
    uint32_t tx=UINT32_C(0x66000000);
    if(!transaction(t,0,&tx,1,NULL,0,8))return false;
    tx=UINT32_C(0x99000000);if(!transaction(t,0,&tx,1,NULL,0,8))return false;sleep_us(1);
    uint32_t words[3]={UINT32_C(0x9f000000),0,0},rx[3];
    if(!transaction(t,0,words,3,rx,3,96))return false;
    for(unsigned i=0;i<8;i++)id[i]=(uint8_t)(rx[1+i/4]>>(24-8*(i%4)));
    return true;
}
static bool rd16(void *ctx,uint32_t a,uint8_t out[16]){
    if(a>B005C_CAPACITY-16||a/1024!=(a+15)/1024)return false;
    uint32_t tx=UINT32_C(0xeb000000)|a,rx[4];if(!transaction(ctx,1,&tx,1,rx,4,0))return false;
    for(unsigned i=0;i<16;i++)out[i]=(uint8_t)(rx[i/4]>>(24-8*(i%4)));
    return true;
}
static bool wr12(void *ctx,uint32_t a,const uint8_t in[12]){
    if(a>B005C_CAPACITY-12||a/1024!=(a+11)/1024)return false;
    uint32_t tx[4]={UINT32_C(0x38000000)|a,0,0,0};for(unsigned i=0;i<12;i++)tx[1+i/4]|=(uint32_t)in[i]<<(24-8*(i%4));
    return transaction(ctx,2,tx,4,NULL,0,0);
}
static void stop(void *ctx){b005c_target *t=ctx;if(t){t->terminal=true;if(t->attempted)sio_idle();}}
static bool probe_cb(void *ctx,const cm_psram_profile *p,uint8_t id[8]){b005c_target *t=ctx;if(!t||!p||p->requested_hz<5000000||p->requested_hz>18750000||p->sys_hz!=clock_get_hz(clk_sys))return false;t->sys_hz=p->sys_hz;t->requested_hz=p->requested_hz;return b005c_identify(&t->storage,id);}
static bool read_cb(void *ctx,uint32_t off,uint8_t *out,uint32_t n){return b005c_read(&((b005c_target *)ctx)->storage,off,out,n);}
static bool write_cb(void *ctx,uint32_t off,const uint8_t *in,uint32_t n){return b005c_write(&((b005c_target *)ctx)->storage,off,in,n);}
static void stop_cb(void *ctx){b005c_stop(&((b005c_target *)ctx)->storage);}
bool b005c_target_bind(b005c_target *t,bool cold_session,cm_psram_io *io){
    if(!t||!io)return false;
    memset(t,0,sizeof *t);t->cold_session=cold_session;b005c_bus bus={t,identify,rd16,wr12,stop};
    if(!b005c_init(&t->storage,&bus))return false;
    *io=(cm_psram_io){t,probe_cb,read_cb,write_cb,stop_cb};return true;
}
