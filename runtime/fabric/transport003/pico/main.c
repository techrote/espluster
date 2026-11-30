#include "bench3.h"
#include "pico/stdlib.h"
#include "hardware/spi.h"
#include "hardware/dma.h"
#include "hardware/sync.h"
#include <stdio.h>
#include <string.h>
#include <limits.h>
#ifndef BT_SOURCE_SHA
#define BT_SOURCE_SHA "unverified-local-build"
#endif
#ifndef BT_BOARD
#define BT_BOARD "pico2"
#endif
enum { PIN_MISO=16,PIN_CS=17,PIN_SCK=18,PIN_MOSI=19,
       PIN_REQ=20,PIN_READY=21,PIN_STOP=22,PIN_DONE=26 };
static bt_actor actor;
static _Alignas(4) uint8_t arena[BT_ARENA],wire_tx[FR_SLOT],wire_rx[FR_SLOT];
static int tx_ch=-1,rx_ch=-1;
static uint32_t actual_hz;
static bool quarantined;
static char token[17];
static uint64_t now(void){return time_us_64();}
static void output(uint pin,bool v){gpio_init(pin);gpio_put(pin,v);gpio_set_dir(pin,GPIO_OUT);}
static void input(uint pin){gpio_init(pin);gpio_set_dir(pin,GPIO_IN);gpio_disable_pulls(pin);}
static bool wait_pin_raw(uint pin,bool level,uint64_t deadline,bool watch_done){
    for(;;){
        if(gpio_get(pin)==level)return true;
        if(now()>=deadline||(watch_done&&gpio_get(PIN_DONE)))return false;
        tight_loop_contents();
    }
}
static bool wait_pin(uint pin,bool level,uint64_t deadline,bool watch_done){
    uint64_t t=now();bool ok=wait_pin_raw(pin,level,deadline,watch_done);actor.wait_us+=now()-t;return ok;
}
/* Cooperative abort at a slot boundary only. External isolation/kill remains
 * required if CPU/driver is wedged. No blocking console output while running. */
static bool abort_requested(void){
    static char line[64];static unsigned n;static bool over;
    for(unsigned i=0;i<128;i++){
        int ch=getchar_timeout_us(0);if(ch<0)break;
        if(ch=='\r'||ch=='\n'){
            line[n]=0;bool stop=!over&&bt_abort_command(line,token);n=0;over=false;if(stop)return true;
        }else if(!over&&ch>=32&&ch<=126&&n<sizeof line-1)line[n++]=(char)ch;else over=true;
    }return false;
}
static void terminal(void){
    /* CS goes inactive first; if DMA is unresolved, do not read, abort,
     * recycle, deinit, or release channels. Coordinated reset is required.
     * Pending SCK edges with inactive CS are possible on fault. */
    gpio_put(PIN_CS,1);gpio_put(PIN_REQ,0);gpio_put(PIN_STOP,1);
}
static bool init_link(const bt_config *cfg){
    /* External receiver-side pulls are mandatory; no pins driven before ARM. */
    input(PIN_READY);input(PIN_DONE);
    output(PIN_CS,1);output(PIN_REQ,0);output(PIN_STOP,0);
    if(gpio_get(PIN_READY)||gpio_get(PIN_DONE))return false;
    actual_hz=spi_init(spi0,cfg->hz);
    if(!actual_hz||actual_hz>cfg->hz)return false;
    spi_set_format(spi0,8,SPI_CPOL_0,SPI_CPHA_0,SPI_MSB_FIRST);
    gpio_set_function(PIN_MISO,GPIO_FUNC_SPI);gpio_set_function(PIN_MOSI,GPIO_FUNC_SPI);gpio_set_function(PIN_SCK,GPIO_FUNC_SPI);
    tx_ch=dma_claim_unused_channel(false);rx_ch=dma_claim_unused_channel(false);
    if(tx_ch<0||rx_ch<0)return false;
    dma_channel_set_irq0_enabled((uint)tx_ch,false);dma_channel_set_irq0_enabled((uint)rx_ch,false);
    dma_channel_set_irq1_enabled((uint)tx_ch,false);dma_channel_set_irq1_enabled((uint)rx_ch,false);
    return true;
}
static bool transfer(void){
    if(quarantined||!gpio_get(PIN_READY)||gpio_get(PIN_DONE)||dma_channel_is_busy((uint)tx_ch)||dma_channel_is_busy((uint)rx_ch)||
       spi_is_busy(spi0)||spi_is_readable(spi0))return false;
    dma_channel_config tx=dma_channel_get_default_config((uint)tx_ch);
    dma_channel_config rx=dma_channel_get_default_config((uint)rx_ch);
    channel_config_set_transfer_data_size(&tx,DMA_SIZE_8);channel_config_set_read_increment(&tx,true);
    channel_config_set_write_increment(&tx,false);channel_config_set_dreq(&tx,spi_get_dreq(spi0,true));
    channel_config_set_transfer_data_size(&rx,DMA_SIZE_8);channel_config_set_read_increment(&rx,false);
    channel_config_set_write_increment(&rx,true);channel_config_set_dreq(&rx,spi_get_dreq(spi0,false));
    dma_channel_configure((uint)rx_ch,&rx,wire_rx,&spi_get_hw(spi0)->dr,dma_encode_transfer_count(FR_SLOT),false);
    dma_channel_configure((uint)tx_ch,&tx,&spi_get_hw(spi0)->dr,wire_tx,FR_SLOT,false);
    __dmb();
    uint64_t start=now(),deadline=start+100000u;
    gpio_put(PIN_CS,0);busy_wait_us_32(2);
    dma_start_channel_mask((1u<<(uint)rx_ch)|(1u<<(uint)tx_ch));
    while(dma_channel_is_busy((uint)rx_ch)||dma_channel_is_busy((uint)tx_ch)||spi_is_busy(spi0)){
        if(now()>=deadline||!gpio_get(PIN_READY)){
            gpio_put(PIN_CS,1);quarantined=true;return false;
        }
        tight_loop_contents();
    }
    __dmb();busy_wait_us_32(2);gpio_put(PIN_CS,1);
    if(dma_channel_hw_addr((uint)tx_ch)->transfer_count||dma_channel_hw_addr((uint)rx_ch)->transfer_count||
       (dma_channel_hw_addr((uint)tx_ch)->ctrl_trig&DMA_CH0_CTRL_TRIG_AHB_ERROR_BITS)||
       (dma_channel_hw_addr((uint)rx_ch)->ctrl_trig&DMA_CH0_CTRL_TRIG_AHB_ERROR_BITS))return false;
    actor.wire_us+=now()-start;
    /* A completed descriptor does not establish valid wire framing;
     * CRC and independent S3 trans_len witness provide that check. */
    return !spi_is_readable(spi0)&&gpio_get(PIN_READY);
}
static bool read_arm(bt_config *cfg){
    char line[128];size_t n=0;bool over=false;
    puts("FABRIC TRANSPORT 003 RP clock master; no link drive until explicit ARM3.");
    puts("IDENT3 token; ARM3 token MODE CLIENT_EPOCH BANK_EPOCH HZ BLOCK_BYTES BLOCKS CYCLES FAULT MAX_SECONDS");
    for(;;){
        int ch=getchar_timeout_us(10000);
        if(ch<0)continue;
        if(ch=='\r'||ch=='\n'){
            if(!n&&!over)continue;
            line[n]=0;
            enum bt_console_kind k=over?BT_CONSOLE_REFUSED:bt_console(line,token,cfg);
            if(k==BT_CONSOLE_ARM)return true;
            if(k==BT_CONSOLE_IDENT)bt_identity(BT_BOARD,BT_SOURCE_SHA,token);else puts("FABRIC3_REFUSED");
            n=0;over=false;
        }else if(!over&&ch>=32&&ch<=126&&n<sizeof line-1)line[n++]=(char)ch;
        else over=true;
    }
}
int main(void){
    stdio_init_all();
    /* Allow host USB CDC enumeration before the banner; no automatic arm. */
    sleep_ms(1000);
    bt_config cfg;
    if(!read_arm(&cfg)||!bt_init(&actor,&cfg,true,arena,now()))return 1;
    bool ok=init_link(&cfg);const char *reason=ok?"complete":"initial_state";
    if(ok)bt_armed(BT_BOARD,token,&cfg);
    uint64_t run_start=now(),overall=run_start+(uint64_t)cfg.max_seconds*1000000u;
    while(ok&&!bt_finished(&actor)){
        if(now()>=overall){ok=false;reason="run_deadline";break;}
        if(abort_requested()){ok=false;reason="host_abort";break;}
        if(gpio_get(PIN_DONE)){
            if(actor.client_role||!bt_success(&actor)){ok=false;reason="peer_ended_early";}
            break;
        }
        if(!wait_pin(PIN_READY,false,now()+1000000u,true)){ok=false;reason="stale_ready";break;}
        const uint8_t *tx;uint8_t *rx;
        uint64_t service=now();
        if(!bt_prepare(&actor,service,&tx,&rx)){ok=false;reason="prepare";break;}
        memcpy(wire_tx,tx,FR_SLOT);memset(wire_rx,0,FR_SLOT);actor.service_us+=now()-service;
        gpio_put(PIN_REQ,1);
        if(!wait_pin(PIN_READY,true,now()+1000000u,true)){ok=false;reason="ready_timeout";break;}
        if(!bt_queued(&actor)){ok=false;reason="queue_state";break;}
        if(!transfer()){ok=false;reason="dma_or_ready_fault";break;}
        gpio_put(PIN_REQ,0);
        if(!wait_pin(PIN_READY,false,now()+1000000u,false)){ok=false;reason="rearm_timeout";break;}
        service=now();memcpy(rx,wire_rx,FR_SLOT);
        bool completed=bt_complete(&actor,FR_SLOT,now());actor.service_us+=now()-service;
        if(!completed){ok=false;reason="protocol";break;}
    }
    terminal();
    if(ok&&!wait_pin(PIN_DONE,true,now()+1000000u,false)){ok=false;reason="done_timeout";}
    if(ok&&!bt_success(&actor)){ok=false;reason="workload_incomplete";}
    uint64_t finish=now();
    bt_report(&actor,BT_BOARD,BT_SOURCE_SHA,token,actual_hz,finish-run_start,ok,reason);
    /* Terminal state requires both devices safely reset and fresh epochs.
     * No automatic rearm, no DMA buffers returned after unresolved timeout. */
    for(;;)sleep_ms(1000);
}
