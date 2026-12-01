/* Logical compute client / physical SPI2 slave. No fabric drive before ARMC. */
#include "client_demo.h"
#include "driver/gpio.h"
#include "driver/spi_slave.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#ifndef CM_SOURCE_SHA
#define CM_SOURCE_SHA "unverified-local-build"
#endif
#ifndef CM_CLIENT_CRC_REPEATS
#define CM_CLIENT_CRC_REPEATS 8
#endif
_Static_assert(CM_CLIENT_CRC_REPEATS >= 1 && CM_CLIENT_CRC_REPEATS <= CD_MAX_REPEATS,
 "CRC repetition count must remain bounded");
enum { PIN_CS=10,PIN_MOSI=11,PIN_SCK=12,PIN_MISO=13,PIN_REQ=4,PIN_READY=5,PIN_STOP=6,PIN_DONE=7,DMA_BYTES=FR_SLOT+4 };
typedef struct {uint16_t client,bank;uint32_t client_epoch,bank_epoch;} arm_config;
static cd_client client;
DMA_ATTR static uint8_t wire_tx[DMA_BYTES],wire_rx[DMA_BYTES];
static spi_slave_transaction_t transaction;
static volatile bool allow_ready;static bool initialized;static char token[17];
static uint64_t now(void){return (uint64_t)esp_timer_get_time();}
static bool token_valid(const char *s){
 if(strlen(s)!=16)return false;
 for(unsigned i=0;i<16;i++)if(!((s[i]>='0'&&s[i]<='9')||(s[i]>='a'&&s[i]<='f')))return false;
 return true;
}
static bool number(const char **p,uint32_t *v){
 const char *s=*p;uint32_t n=0;if(*s<'0'||*s>'9')return false;
 do{uint32_t d=(uint32_t)(*s-'0');if(n>(UINT32_MAX-d)/10u)return false;n=n*10u+d;s++;}while(*s>='0'&&*s<='9');
 *p=s;*v=n;return true;
}
static bool parse_arm(const char *s,arm_config *c){
 if(!token_valid(token)||strlen(s)<23||strncmp(s,"ARMC ",5)||memcmp(s+5,token,16)||s[21]!=' ')return false;
 const char *p=s+22;uint32_t v[4];
 for(unsigned i=0;i<4;i++){if(i&&*p++!=' ')return false;if(!number(&p,&v[i]))return false;}
 if(*p||!v[0]||v[0]>UINT16_MAX||!v[1]||v[1]>UINT16_MAX||v[0]==v[1]||!v[2]||!v[3])return false;
 *c=(arm_config){(uint16_t)v[0],(uint16_t)v[1],v[2],v[3]};return true;
}
static void read_arm(arm_config *c){
 char line[160];unsigned n=0;bool over=false;
 puts("ESPL COMPUTE S3 CLIENT DRAFT/HOLD; no fabric drive until ARMC.");
 puts("IDENTC <16 lower-case hex>; ARMC token CLIENT_ID BANK_ID CLIENT_EPOCH BANK_EPOCH");fflush(stdout);
 for(;;){
  int ch=getchar();if(ch==EOF){clearerr(stdin);vTaskDelay(1);continue;}
  if(ch=='\n'||ch=='\r'){
   if(!n&&!over)continue;
   line[n]=0;
   if(!over&&!strncmp(line,"IDENTC ",7)&&token_valid(line+7)){
    memcpy(token,line+7,17);
    printf("COMPUTE_ID {\"board\":\"esp32s3\",\"source\":\"%s\",\"token\":\"%s\",\"crc_repeats_requested\":%u,\"physical_admission\":false}\n",CM_SOURCE_SHA,token,(unsigned)CM_CLIENT_CRC_REPEATS);
   }else if(!over&&parse_arm(line,c))return;
   else puts("COMPUTE_REFUSED");
   fflush(stdout);n=0;over=false;
  }else if(!over&&ch>=32&&ch<=126&&n<sizeof line-1)line[n++]=(char)ch;
  else over=true;
 }
}
static bool input(int p){
 gpio_config_t io={.pin_bit_mask=1ULL<<(unsigned)p,.mode=GPIO_MODE_INPUT,.pull_up_en=GPIO_PULLUP_DISABLE,
  .pull_down_en=GPIO_PULLDOWN_DISABLE,.intr_type=GPIO_INTR_DISABLE};return gpio_config(&io)==ESP_OK;
}
static bool output_low(int p){return gpio_reset_pin(p)==ESP_OK&&gpio_set_level(p,0)==ESP_OK&&gpio_set_direction(p,GPIO_MODE_OUTPUT)==ESP_OK;}
static void IRAM_ATTR loaded(spi_slave_transaction_t *t){(void)t;if(allow_ready)gpio_set_level(PIN_READY,1);}
static bool init_link(void){
 if(!output_low(PIN_READY)||!output_low(PIN_DONE)||!input(PIN_REQ)||!input(PIN_STOP)||!input(PIN_CS))return false;
 if(gpio_get_level(PIN_REQ)||gpio_get_level(PIN_STOP)||!gpio_get_level(PIN_CS))return false;
 spi_bus_config_t bus={.mosi_io_num=PIN_MOSI,.miso_io_num=PIN_MISO,.sclk_io_num=PIN_SCK,.quadwp_io_num=-1,
  .quadhd_io_num=-1,.data4_io_num=-1,.data5_io_num=-1,.data6_io_num=-1,.data7_io_num=-1,.max_transfer_sz=DMA_BYTES};
 spi_slave_interface_config_t sl={.spics_io_num=PIN_CS,.queue_size=1,.mode=0,.post_setup_cb=loaded};
 if(spi_slave_initialize(SPI2_HOST,&bus,&sl,SPI_DMA_CH_AUTO)!=ESP_OK)return false;
 initialized=true;return true;
}
static bool wait_level(int p,int level,uint64_t deadline,bool stop){
 for(;;){if(gpio_get_level(p)==level)return true;
  if(now()>=deadline||(stop&&gpio_get_level(PIN_STOP)))return false;
  vTaskDelay(1);
 }
}
void app_main(void){
 arm_config c;read_arm(&c);bool ok=init_link(),started=false;const char *reason=ok?"complete":"unsafe_initial_state";
 if(ok){printf("COMPUTE_ARMED {\"token\":\"%s\",\"client\":%u,\"bank\":%u,\"client_epoch\":%"PRIu32",\"bank_epoch\":%"PRIu32"}\n",
  token,(unsigned)c.client,(unsigned)c.bank,c.client_epoch,c.bank_epoch);fflush(stdout);}
 uint64_t start=now(),end=start+600000000u,wait_us=0;
 while(ok&&!cd_finished(&client)){
  if(now()>=end){ok=false;reason="run_deadline";break;}
  if(!wait_level(PIN_REQ,1,now()+(started?5000000u:300000000u),true)){ok=false;reason="request_timeout_or_stop";break;}
  if(gpio_get_level(PIN_STOP)||!gpio_get_level(PIN_CS)){ok=false;reason="unsafe_select";break;}
  if(!started){started=true;start=now();end=start+600000000u;
   if(!cd_init_repeats(&client,c.client,c.bank,c.client_epoch,c.bank_epoch,CM_CLIENT_CRC_REPEATS,start)){ok=false;reason="client_init";break;}}
  const uint8_t *tx;if(!cd_prepare(&client,now(),&tx)){ok=false;reason=client.failure?client.failure:"prepare";break;}
  memcpy(wire_tx,tx,FR_SLOT);memset(wire_tx+FR_SLOT,0,4);memset(wire_rx,0,sizeof wire_rx);
  memset(&transaction,0,sizeof transaction);transaction.length=DMA_BYTES*8u;transaction.tx_buffer=wire_tx;transaction.rx_buffer=wire_rx;
  allow_ready=true;
  if(spi_slave_queue_trans(SPI2_HOST,&transaction,pdMS_TO_TICKS(250))!=ESP_OK){ok=false;reason="queue_error";break;}
  spi_slave_transaction_t *returned=NULL;uint64_t waiting=now();
  esp_err_t error=spi_slave_get_trans_result(SPI2_HOST,&returned,pdMS_TO_TICKS(5000));wait_us+=now()-waiting;
  if(error!=ESP_OK||returned!=&transaction){ok=false;reason="unresolved_dma_ownership";break;}
  allow_ready=false;
  if(!wait_level(PIN_REQ,0,now()+1000000u,false)||!gpio_get_level(PIN_CS)){ok=false;reason="master_release";break;}
  if(transaction.trans_len!=FR_SLOT*8u){ok=false;reason="wrong_bit_count";break;}
  if(!cd_complete(&client,wire_rx,FR_SLOT,now())){ok=false;reason=client.failure?client.failure:"client_protocol";break;}
  if(cd_finished(&client))gpio_set_level(PIN_DONE,1);
  gpio_set_level(PIN_READY,0);
 }
 allow_ready=false;if(initialized){gpio_set_level(PIN_DONE,1);gpio_set_level(PIN_READY,0);}
 ok=ok&&cd_success(&client);
 printf("COMPUTE_RESULT {\"source\":\"%s\",\"token\":\"%s\",\"client_epoch\":%"PRIu32",\"bank_epoch\":%"PRIu32
  ",\"workload_ok\":%s,\"reason\":\"%s\",\"slots\":%"PRIu32",\"operations\":%"PRIu32",\"retries\":%"PRIu32
  ",\"resident_bytes\":%u,\"crc_repeats_requested\":%u,\"crc_repeats\":%"PRIu32",\"crc\":%"PRIu32",\"elapsed_us\":%"PRIu64",\"dma_wait_us\":%"PRIu64
  ",\"physical_admission\":false}\n",CM_SOURCE_SHA,token,c.client_epoch,c.bank_epoch,ok?"true":"false",reason,
  client.slots,client.operations,client.retries,(unsigned)CD_RESIDENT_BYTES,(unsigned)CM_CLIENT_CRC_REPEATS,client.repetitions,client.observed_crc,now()-start,wait_us);
 fflush(stdout);
 /* Retain unresolved DMA ownership. No free/deinit/reconnect/rearm. */
 for(;;)vTaskDelay(pdMS_TO_TICKS(1000));
}
