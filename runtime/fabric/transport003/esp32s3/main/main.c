#include "bench3.h"
#include "driver/gpio.h"
#include "driver/spi_slave.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#include <string.h>
#ifndef BT_SOURCE_SHA
#define BT_SOURCE_SHA "unverified-local-build"
#endif
/* Candidate S3 GPIO numbers, not SuperMini silk labels. Verify actual clone. */
enum { PIN_CS=10,PIN_MOSI=11,PIN_SCK=12,PIN_MISO=13,
       PIN_REQ=4,PIN_READY=5,PIN_STOP=6,PIN_DONE=7 };
static bt_actor actor;
static uint8_t arena[BT_ARENA];
/* Word aligned internal DMA-capable arrays, extra guard clocks distinguish
 * exact slot from overlong transfer even if driver saturates trans_len. */
DMA_ATTR static uint8_t wire_tx[BT_DMA_SLOT];
DMA_ATTR static uint8_t wire_rx[BT_DMA_SLOT];
static spi_slave_transaction_t transaction;
static volatile bool allow_ready;
static bool initialized;
static char token[17];
static uint64_t now(void){return (uint64_t)esp_timer_get_time();}
static void IRAM_ATTR armed(spi_slave_transaction_t *t){
    (void)t;
    /* UNICORE: task cannot race past callback after disabling allow_ready. */
    if(allow_ready)gpio_set_level(PIN_READY,1);
}
static bool wait_pin_raw(int pin,int level,uint64_t deadline,bool watch_stop){
    for(;;){
        if(gpio_get_level(pin)==level)return true;
        if(now()>=deadline||(watch_stop&&gpio_get_level(PIN_STOP)))return false;
        vTaskDelay(1);
    }
}
static bool wait_pin(int pin,int level,uint64_t deadline,bool watch_stop){
    uint64_t t=now();bool ok=wait_pin_raw(pin,level,deadline,watch_stop);actor.wait_us+=now()-t;return ok;
}
static bool input(int pin){
    gpio_config_t io={.pin_bit_mask=1ULL<<(unsigned)pin,.mode=GPIO_MODE_INPUT,
        .pull_up_en=GPIO_PULLUP_DISABLE,.pull_down_en=GPIO_PULLDOWN_DISABLE,.intr_type=GPIO_INTR_DISABLE};
    return gpio_config(&io)==ESP_OK;
}
static bool output_low(int pin){
    if(gpio_reset_pin(pin)!=ESP_OK||gpio_set_level(pin,0)!=ESP_OK)return false;
    return gpio_set_direction(pin,GPIO_MODE_OUTPUT)==ESP_OK;
}
static bool init_link(void){
    /* External bias required. Slave armed first, master not requesting. */
    if(!output_low(PIN_READY)||!output_low(PIN_DONE)||!input(PIN_REQ)||!input(PIN_STOP)||!input(PIN_CS))return false;
    if(gpio_get_level(PIN_REQ)||gpio_get_level(PIN_STOP)||!gpio_get_level(PIN_CS))return false;
    spi_bus_config_t bus={.mosi_io_num=PIN_MOSI,.miso_io_num=PIN_MISO,.sclk_io_num=PIN_SCK,
        .quadwp_io_num=-1,.quadhd_io_num=-1,.data4_io_num=-1,.data5_io_num=-1,.data6_io_num=-1,.data7_io_num=-1,
        .max_transfer_sz=BT_DMA_SLOT};
    spi_slave_interface_config_t sl={.spics_io_num=PIN_CS,.queue_size=1,.mode=0,.post_setup_cb=armed};
    if(spi_slave_initialize(SPI2_HOST,&bus,&sl,SPI_DMA_CH_AUTO)!=ESP_OK)return false;
    initialized=true;return true;
}
static bool read_arm(bt_config *cfg){
    char line[128];size_t n=0;bool over=false;
    puts("FABRIC TRANSPORT 003 ESP32-S3 SPI slave; no link drive until explicit ARM3.");
    puts("IDENT3 token; ARM3 token MODE CLIENT_EPOCH BANK_EPOCH HZ BLOCK_BYTES BLOCKS CYCLES FAULT MAX_SECONDS");fflush(stdout);
    for(;;){
        int ch=getchar();
        if(ch==EOF){clearerr(stdin);vTaskDelay(1);continue;}
        if(ch=='\r'||ch=='\n'){
            if(!n&&!over)continue;
            line[n]=0;
            enum bt_console_kind k=over?BT_CONSOLE_REFUSED:bt_console(line,token,cfg);
            if(k==BT_CONSOLE_ARM)return true;
            if(k==BT_CONSOLE_IDENT)bt_identity("esp32s3",BT_SOURCE_SHA,token);else {puts("FABRIC3_REFUSED");fflush(stdout);}
            n=0;over=false;
        }else if(!over&&ch>=32&&ch<=126&&n<sizeof line-1)line[n++]=(char)ch;
        else over=true;
    }
}
void app_main(void){
    bt_config cfg;
    if(!read_arm(&cfg)||!bt_init(&actor,&cfg,false,arena,now()))return;
    bool ok=init_link();const char *reason=ok?"complete":"initial_state";
    if(ok)bt_armed("esp32s3",token,&cfg);
    uint64_t run_start=now(),overall=run_start+((uint64_t)cfg.max_seconds+35u)*1000000u;
    uint64_t cpu_start=run_start,idle_start=(uint64_t)ulTaskGetIdleRunTimeCounter();
    _Static_assert(sizeof(configRUN_TIME_COUNTER_TYPE)==8,"require 64-bit ESP timer runtime stats");
    while(ok&&!bt_finished(&actor)){
        if(now()>=overall){ok=false;reason="run_deadline";break;}
        if(gpio_get_level(PIN_STOP)){
            if(gpio_get_level(PIN_REQ)||!bt_success(&actor)){ok=false;reason="peer_stopped_early";}
            break;
        }
        uint64_t wait_us=actor.slots?2000000u:30000000u;
        if(!wait_pin(PIN_REQ,1,now()+wait_us,true)){
            if(gpio_get_level(PIN_STOP)&&!gpio_get_level(PIN_REQ)&&bt_success(&actor))break;
            ok=false;reason="request_timeout_or_stop";break;
        }
        if(gpio_get_level(PIN_STOP)||!gpio_get_level(PIN_CS)){ok=false;reason="unsafe_select";break;}
        const uint8_t *tx;uint8_t *rx;
        uint64_t service=now();
        if(!bt_prepare(&actor,service,&tx,&rx)){ok=false;reason="prepare";break;}
        memset(wire_tx,0,sizeof wire_tx);memset(wire_rx,0,sizeof wire_rx);
        memcpy(wire_tx,tx,FR_SLOT);
        memset(&transaction,0,sizeof transaction);
        transaction.length=BT_DMA_SLOT*8u;transaction.tx_buffer=wire_tx;transaction.rx_buffer=wire_rx;
        /* Mark logical ownership before queue; READY only from post_setup
         * after hardware descriptor is loaded. Queue failure quarantines. */
        if(!bt_queued(&actor)){ok=false;reason="queue_state";break;}
        actor.service_us+=now()-service;
        allow_ready=true;
        if(spi_slave_queue_trans(SPI2_HOST,&transaction,pdMS_TO_TICKS(250))!=ESP_OK){
            ok=false;reason="driver_queue";break;
        }
        spi_slave_transaction_t *returned=NULL;
        uint64_t waiting=now();
        esp_err_t err=spi_slave_get_trans_result(SPI2_HOST,&returned,pdMS_TO_TICKS(1500));
        actor.wait_us+=now()-waiting;
        if(err!=ESP_OK||returned!=&transaction){
            /* Driver may still own DMA: no free, retry, deinit or reuse. */
            ok=false;reason="driver_completion_timeout";break;
        }
        allow_ready=false;
        if(!wait_pin(PIN_REQ,0,now()+1000000u,false)||!gpio_get_level(PIN_CS)){
            ok=false;reason="master_release";break;
        }
        service=now();
        size_t n=transaction.trans_len==FR_SLOT*8u?FR_SLOT:0;
        if(n==FR_SLOT)memcpy(rx,wire_rx,FR_SLOT);
        bool completed=bt_complete(&actor,n,now());actor.service_us+=now()-service;
        if(!completed){ok=false;reason="length_or_protocol";break;}
        /* READY remains high throughout transfer and release; client done
         * precedes READY low so clock master cannot launch another slot. */
        if(bt_finished(&actor))gpio_set_level(PIN_DONE,1);
        gpio_set_level(PIN_READY,0);
    }
    allow_ready=false;
    if(initialized||ok){gpio_set_level(PIN_DONE,1);gpio_set_level(PIN_READY,0);}
    if(ok&&!bt_success(&actor)){ok=false;reason="workload_incomplete";}
    uint64_t finish=now(),idle_end=(uint64_t)ulTaskGetIdleRunTimeCounter();
    actor.cpu_window_us=finish-cpu_start;
    if(idle_end>=idle_start&&idle_end-idle_start<=actor.cpu_window_us){
        actor.cpu_idle_us=idle_end-idle_start;actor.cpu_valid=true;
    }
    bt_report(&actor,"esp32s3",BT_SOURCE_SHA,token,0,finish-run_start,ok,reason);
    /* On timeout, driver may still own descriptor. No automatic rearm.
     * Joint power/reset and fresh session required; do not hot-unplug. */
    for(;;)vTaskDelay(pdMS_TO_TICKS(1000));
}
