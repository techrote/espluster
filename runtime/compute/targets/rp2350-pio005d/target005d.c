#include "target005d.h"
#include "timing005d.h"
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "hardware/pio_instructions.h"
#include "hardware/dma.h"
#include "serial005c.pio.h"
#include "psram005c_spi_quad.pio.h"
#include <string.h>
enum { CLK=24, CE=25, DQ=26 };
#define MASK (UINT32_C(63)<<CLK)
#define SIDE_IDLE pio_encode_sideset(2,2)
static const struct pio_program *program(unsigned k){
 return k==0?&psram005c_serial_program:k==1?&psram005c_spi_read16_program:&psram005c_spi_write12_program;
}
static void sio_idle(void){
 gpio_init(CE);gpio_put(CE,1);gpio_set_dir(CE,GPIO_OUT);
 gpio_init(CLK);gpio_put(CLK,0);gpio_set_dir(CLK,GPIO_OUT);
 for(uint i=DQ;i<DQ+4;i++)gpio_init(i);
}
static void release_resources(b005d_target *t){
 if(!t)return;
 if(t->attempted)sio_idle();
 if(t->sm>=0)pio_sm_set_enabled(pio2,(uint)t->sm,false);
 if(t->dma>=0){dma_channel_abort((uint)t->dma);dma_channel_unclaim((uint)t->dma);t->dma=-1;}
 for(unsigned k=0;k<3;k++)if(t->loaded[k]){pio_remove_program(pio2,program(k),t->offset[k]);t->loaded[k]=false;}
 if(t->sm>=0){pio_sm_clear_fifos(pio2,(uint)t->sm);pio_sm_unclaim(pio2,(uint)t->sm);t->sm=-1;}
}
void b005d_safe_idle(b005d_target *t){if(t&&t->attempted)release_resources(t);}
static bool load(b005d_target *t,unsigned k){
 if(t->loaded[k])return true;
 if(!pio_can_add_program(pio2,program(k)))return false;
 t->offset[k]=pio_add_program(pio2,program(k));t->loaded[k]=true;return true;
}
static bool reserve(b005d_target *t){
 for(uint i=0;i<4;i++)if(pio_sm_is_claimed(pio2,i))return false;
 t->sm=pio_claim_unused_sm(pio2,false);if(t->sm<0)return false;
 t->dma=dma_claim_unused_channel(false);if(t->dma<0)return false;
 return load(t,0);
}
static bool bulk_phase(b005d_target *t){
 /* Serial init program can no longer execute. Two quad programs remain
  * resident together for the rest of this terminal-or-power-cycle session. */
 if(!t->loaded[0])return false;
 pio_remove_program(pio2,program(0),t->offset[0]);t->loaded[0]=false;
 return load(t,1)&&load(t,2);
}
static bool stage(b005d_target *t,bool rx,uint32_t *words,unsigned count){
 if(!count)return true;
 if(t->dma<0||t->sm<0||count>8)return false;
 uint sm=(uint)t->sm,ch=(uint)t->dma;
 /* CE is under SIO high ownership; SM disabled. DMA cannot be
  * involved in an active memory transaction. Stack buffer lives until
  * completion or synchronous abort. PIO2 and channel are exclusive. */
 dma_channel_config cfg=dma_channel_get_default_config(ch);
 channel_config_set_transfer_data_size(&cfg,DMA_SIZE_32);
 channel_config_set_read_increment(&cfg,!rx);
 channel_config_set_write_increment(&cfg,rx);
 channel_config_set_dreq(&cfg,pio_get_dreq(pio2,sm,!rx));
 if(rx)dma_channel_configure(ch,&cfg,words,&pio2->rxf[sm],count,true);
 else dma_channel_configure(ch,&cfg,&pio2->txf[sm],words,count,true);
 uint64_t deadline=time_us_64()+1000u;
 while(dma_channel_is_busy(ch)&&time_us_64()<deadline)tight_loop_contents();
 if(dma_channel_is_busy(ch)){dma_channel_abort(ch);return false;}
 return dma_channel_hw_addr(ch)->transfer_count==0;
}
static bool transaction(b005d_target *t,unsigned kind,const uint32_t *tx,unsigned ntx,uint32_t *rx,unsigned nrx,unsigned bits){
 if(!t||t->terminal||!t->attempted||t->sm<0||kind>2||!t->loaded[kind]||clock_get_hz(clk_sys)!=t->sys_hz)return false;
 uint32_t div;
 if(!b005d_timing(t->sys_hz,kind==0?18750000u:t->requested_hz,kind,bits,&div))return false;
 if((kind==0&&!((bits==8&&ntx==1&&!nrx)||(bits==96&&ntx==3&&nrx==3)))||
    (kind==1&&(ntx!=1||nrx!=4))||(kind==2&&(ntx!=4||nrx)))return false;
 PIO p=pio2;uint sm=(uint)t->sm,off=t->offset[kind];
 pio_sm_config c=kind==0?psram005c_serial_program_get_default_config(off):kind==1?psram005c_spi_read16_program_get_default_config(off):psram005c_spi_write12_program_get_default_config(off);
 sm_config_set_sideset_pins(&c,CLK);sm_config_set_out_pins(&c,DQ,4);sm_config_set_set_pins(&c,DQ,4);sm_config_set_in_pins(&c,kind==0?DQ+1:DQ);
 sm_config_set_out_shift(&c,false,false,32);sm_config_set_in_shift(&c,false,kind!=2,32);
 sm_config_set_fifo_join(&c,kind==2?PIO_FIFO_JOIN_TX:PIO_FIFO_JOIN_NONE);sm_config_set_clkdiv(&c,(float)div);
 sio_idle();pio_sm_init(p,sm,off,&c);pio_sm_clear_fifos(p,sm);
 pio_sm_set_pins_with_mask(p,sm,UINT32_C(1)<<CE,MASK);
 pio_sm_set_consecutive_pindirs(p,sm,CLK,2,true);pio_sm_set_consecutive_pindirs(p,sm,DQ,4,false);
 if(kind==0){pio_sm_put(p,sm,bits-1u);pio_sm_exec_wait_blocking(p,sm,pio_encode_pull(false,true)|SIDE_IDLE);pio_sm_exec_wait_blocking(p,sm,pio_encode_out(pio_x,32)|SIDE_IDLE);}
 uint32_t staging[8]={0};memcpy(staging,tx,ntx*sizeof(uint32_t));unsigned words=ntx+(kind!=1);
 if(!stage(t,false,staging,words)||pio_sm_get_tx_fifo_level(p,sm)!=words||pio_sm_get_rx_fifo_level(p,sm)!=0)return false;
 /* Enable autopull only after staging and consuming the serial count word.
  * PULL with autopull is a fence, not a forced replacement of a full OSR. */
 sm_config_set_out_shift(&c,false,kind!=1,32);pio_sm_set_config(p,sm,&c);
 pio_sm_exec_wait_blocking(p,sm,pio_encode_nop()|SIDE_IDLE);pio_interrupt_clear(p,0);
 pio_gpio_init(p,CLK);for(uint i=DQ;i<DQ+4;i++)pio_gpio_init(p,i);pio_gpio_init(p,CE);
 sleep_us(1);
 /* Healthy clock bound is independent of CPU scheduling. Timeout is
  * only detection; cannot authenticate a stalled/clock-stopped SM. */
 uint64_t until=time_us_64()+8u;pio_sm_set_enabled(p,sm,true);
 while(!pio_interrupt_get(p,0)&&time_us_64()<until)tight_loop_contents();
 bool ok=pio_interrupt_get(p,0);
 gpio_set_function(CE,GPIO_FUNC_SIO);gpio_set_function(CLK,GPIO_FUNC_SIO);
 for(uint i=DQ;i<DQ+4;i++)gpio_set_function(i,GPIO_FUNC_SIO);
 pio_sm_set_enabled(p,sm,false);
 if(pio_sm_get_rx_fifo_level(p,sm)!=nrx)ok=false;
 if(ok&&nrx)ok=stage(t,true,rx,nrx)&&pio_sm_get_rx_fifo_level(p,sm)==0;
 pio_interrupt_clear(p,0);pio_sm_clear_fifos(p,sm);sleep_us(1);
 return ok;
}
static bool identify(void *ctx,uint8_t id[8]){
    b005d_target *t=ctx;if(!t||!t->cold_session||t->attempted||t->terminal)return false;
    t->attempted=true;sio_idle();sleep_us(200);if(!reserve(t))return false;
    uint32_t tx=UINT32_C(0x66000000);
    if(!transaction(t,0,&tx,1,NULL,0,8))return false;
    tx=UINT32_C(0x99000000);if(!transaction(t,0,&tx,1,NULL,0,8))return false;sleep_us(1);
    uint32_t words[3]={UINT32_C(0x9f000000),0,0},rx[3];
    if(!transaction(t,0,words,3,rx,3,96))return false;
    for(unsigned i=0;i<8;i++)id[i]=(uint8_t)(rx[1+i/4]>>(24-8*(i%4)));
    return b005d_id(id)&&bulk_phase(t);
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
static void stop(void *ctx){b005d_target *t=ctx;if(t){t->terminal=true;release_resources(t);}}
static bool probe_cb(void *ctx,const cm_psram_profile *p,uint8_t id[8]){b005d_target *t=ctx;if(!t||!p||p->requested_hz<5000000||p->requested_hz>18750000||p->sys_hz!=clock_get_hz(clk_sys))return false;uint32_t d;if(!b005d_timing(p->sys_hz,p->requested_hz,B005D_READ16,0,&d)||!b005d_timing(p->sys_hz,p->requested_hz,B005D_WRITE12,0,&d))return false;t->sys_hz=p->sys_hz;t->requested_hz=p->requested_hz;return b005c_identify(&t->storage,id);}
static bool read_cb(void *ctx,uint32_t off,uint8_t *out,uint32_t n){return b005c_read(&((b005d_target *)ctx)->storage,off,out,n);}
static bool write_cb(void *ctx,uint32_t off,const uint8_t *in,uint32_t n){return b005c_write(&((b005d_target *)ctx)->storage,off,in,n);}
static void stop_cb(void *ctx){b005c_stop(&((b005d_target *)ctx)->storage);}
bool b005d_target_bind(b005d_target *t,bool cold_session,cm_psram_io *io){
    if(!t||!io)return false;
    memset(t,0,sizeof *t);t->sm=-1;t->dma=-1;t->cold_session=cold_session;b005c_bus bus={t,identify,rd16,wr12,stop};
    if(!b005c_init(&t->storage,&bus))return false;
    *io=(cm_psram_io){t,probe_cb,read_cb,write_cb,stop_cb};return true;
}
