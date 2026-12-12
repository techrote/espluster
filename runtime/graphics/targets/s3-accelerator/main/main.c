#include "cm_service.h"
#include "gfx_kernels.h"
#include "gfx_uart_console.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef GFX_SOURCE_SHA
#define GFX_SOURCE_SHA "unverified-local-build"
#endif
#ifndef GFX_ACCEL_PROFILE
#define GFX_ACCEL_PROFILE "conditional-s3-uart0-custom-build"
#endif
#if CONFIG_GFX_BANK_PSRAM
#if CONFIG_SPIRAM_MODE_OCT
#define GFX_BANK_MEMORY_MODE "octal-psram"
#else
#define GFX_BANK_MEMORY_MODE "quad-psram"
#endif
#else
#define GFX_BANK_MEMORY_MODE "internal-sram"
#endif
#if CONFIG_SPIRAM
#define GFX_PSRAM_REQUESTED_MHZ CONFIG_SPIRAM_SPEED
#else
#define GFX_PSRAM_REQUESTED_MHZ 0
#endif
static fr_bank bank;static cm_service service;
static uint8_t request[FR_SLOT],reply[FR_SLOT];static char token[17],text_buffer[768];
static uint32_t dropped_telemetry;
static bool arm_session_consumed;
static bool kernels_checked;
static bool say(const char *format,...){
 va_list args;va_start(args,format);int n=vsnprintf(text_buffer,sizeof text_buffer,format,args);va_end(args);
 if(n<0||n>=(int)sizeof text_buffer||!gfx_uart_write(text_buffer,(size_t)n,gfx_uart_now()+250000)){dropped_telemetry++;return false;}return true;
}
static bool token_valid(const char *p){
 if(strlen(p)!=16)return false;
 for(unsigned i=0;i<16;i++)if(!((p[i]>='0'&&p[i]<='9')||(p[i]>='a'&&p[i]<='f')))return false;
 return true;
}
static bool number(const char **at,uint32_t *out){
 const char *p=*at;uint32_t n=0;if(*p<'0'||*p>'9')return false;
 do{uint32_t d=(uint32_t)(*p-'0');if(n>(UINT32_MAX-d)/10u)return false;n=n*10u+d;p++;}while(*p>='0'&&*p<='9');
 *at=p;*out=n;return true;
}
static bool command(const char *line,const char *verb,uint32_t *values,unsigned count){
 size_t length=strlen(verb);if(!token_valid(token)||strncmp(line,verb,length)||line[length]!=' ')return false;
 const char *p=line+length+1;if(strlen(p)<17||memcmp(p,token,16)||p[16]!=' ')return false;p+=17;
 for(unsigned i=0;i<count;i++){if(i&&*p++!=' ')return false;if(!number(&p,&values[i]))return false;}return !*p;
}
static void identify(void){
 say("GFX_ID {\"source\":\"%s\",\"token\":\"%s\",\"chip\":\"esp32s3\",\"board_profile\":\"%s\",\"sdk\":\"5.5.1\",\"clock_cpu_mhz\":240,\"console_baud\":115200,\"bank_memory_mode\":\"%s\",\"bank_bytes_requested\":%u,\"heap_free_internal\":%u,\"heap_largest_internal\":%u,\"psram_allocatable_total\":%u,\"psram_free\":%u,\"psram_requested_mhz\":%u,\"experimental_pie_compiled\":%s,\"physical_admission\":false}\n",GFX_SOURCE_SHA,token,GFX_ACCEL_PROFILE,GFX_BANK_MEMORY_MODE,(unsigned)CONFIG_GFX_BANK_BYTES,(unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),(unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),(unsigned)heap_caps_get_total_size(MALLOC_CAP_SPIRAM),(unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),(unsigned)GFX_PSRAM_REQUESTED_MHZ,gxk_get_capabilities().has_target_simd?"true":"false");
}
static bool kernel_selftest(void){
 if(kernels_checked)return true;
 _Alignas(16) uint8_t a[192],b[192],out[192],reference[192];
 const unsigned lengths[]={0,1,2,7,15,16,17,31,32,33,63,64,65,127,128,129};
 for(unsigned i=0;i<sizeof a;i++){a[i]=(uint8_t)(i*79u+13u);b[i]=(uint8_t)(i*23u+19u);}
 unsigned cases=0;bool okay=true;
 for(unsigned mode=0;mode<4&&okay;mode++)for(unsigned offset=0;offset<16&&okay;offset++)for(unsigned k=0;k<sizeof lengths/sizeof *lengths&&okay;k++){
  unsigned n=lengths[k],ao=32+(mode==0||mode==1?offset:0),bo=32+(mode==0||mode==2?offset:0),d=32+(mode==0||mode==3?offset:0);
  memset(out,0xa5,sizeof out);memset(reference,0xa5,sizeof reference);
  for(unsigned i=0;i<n;i++)reference[d+i]=a[ao+i]^b[bo+i];
  okay=gxk_xor(a+ao,b+bo,out+d,n)==GXK_OK&&!memcmp(out,reference,sizeof out);
  memset(out,0xa5,sizeof out);memset(reference,0xa5,sizeof reference);memcpy(reference+d,a+ao,n);
  okay=okay&&gxk_copy(a+ao,out+d,n)==GXK_OK&&!memcmp(out,reference,sizeof out);
  memcpy(out,a,sizeof out);memcpy(reference,a,sizeof reference);
  for(unsigned i=0;i<n;i++)reference[d+i]=a[d+i]^b[bo+i];
  okay=okay&&gxk_xor(out+d,b+bo,out+d,n)==GXK_OK&&!memcmp(out,reference,sizeof out);
  memcpy(out,a,sizeof out);memcpy(reference,a,sizeof reference);memmove(reference+33,reference+32,n);
  okay=okay&&gxk_copy(out+32,out+33,n)==GXK_OK&&!memcmp(out,reference,sizeof out);
  cases++;if((cases&63u)==0)vTaskDelay(1);
 }
 bool reported=say("GFX_SELFTEST {\"cases\":%u,\"exact\":%s,\"experimental_pie_compiled\":%s,\"scope\":\"alignment-tail-inplace-overlap-guard\"}\n",cases,okay?"true":"false",gxk_get_capabilities().has_target_simd?"true":"false");
 kernels_checked=okay&&reported;return kernels_checked;
}
static void bench(unsigned repeats){
 /* Each independent benchmark capture carries a fresh finite self-test record.
  * A successful earlier session is not telemetry for this command. */
 kernels_checked=false;
 if(!kernel_selftest()){say("GFX_REFUSED selftest-or-telemetry\n");return;}
 enum{N=4096};uint8_t *memory=heap_caps_aligned_alloc(16,N*2u*5u+512u,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
 if(!memory){say("GFX_REFUSED allocation\n");return;}
 uint8_t *a=memory,*b=a+N*2,*out=b+N*2,*ref=out+N*2,*indices=ref+N*2,*palette=indices+N*2;
 for(unsigned i=0;i<N*2;i++){a[i]=(uint8_t)(i*79u+11u);b[i]=(uint8_t)(i*23u+7u);indices[i]=(uint8_t)i;}
 for(unsigned i=0;i<512;i++)palette[i]=(uint8_t)(i*37u);
 const unsigned sizes[]={1,7,16,64,240,320,1024,4096};
 for(unsigned k=0;k<sizeof sizes/sizeof *sizes;k++)for(unsigned op=0;op<6;op++){
  unsigned n=sizes[k];bool ok=true;uint32_t checksum=0;
  for(unsigned repeat=0;repeat<repeats;repeat++){
   for(unsigned order=0;order<2;order++){
    bool optimized=((repeat+order)&1)!=0;uint64_t start=gfx_uart_now();
    for(unsigned inner=0;inner<32;inner++){
     gxk_status status=GXK_OK;
     if(op==0)status=optimized?gxk_palette_expand(indices,palette,out,n):gxk_palette_expand_ref(indices,palette,out,n);
     else if(op==1)status=optimized?gxk_byteswap16(a,out,n):gxk_byteswap16_ref(a,out,n);
     else if(op==2)status=optimized?gxk_xor(a,b,out,n*2):gxk_xor_ref(a,b,out,n*2);
     else if(op==3)status=optimized?gxk_blend565(a,b,out,n,137):gxk_blend565_ref(a,b,out,n,137);
     else if(op==4)checksum=optimized?gxk_crc32(a,n*2):gxk_crc32_ref(a,n*2);
     else if(optimized)status=gxk_copy(a,out,n*2);
     else memcpy(out,a,n*2);
     ok=ok&&status==GXK_OK;
    }
    uint64_t elapsed=gfx_uart_now()-start;
    if(op==0)ok=ok&&gxk_palette_expand_ref(indices,palette,ref,n)==GXK_OK;
    else if(op==1)ok=ok&&gxk_byteswap16_ref(a,ref,n)==GXK_OK;
    else if(op==2)ok=ok&&gxk_xor_ref(a,b,ref,n*2)==GXK_OK;
    else if(op==3)ok=ok&&gxk_blend565_ref(a,b,ref,n,137)==GXK_OK;
    else if(op==5)memcpy(ref,a,n*2);
    if(op!=4){ok=ok&&!memcmp(ref,out,n*2);checksum=gxk_crc32(out,n*2);}else ok=ok&&checksum==gxk_crc32_ref(a,n*2);
    if(!say("GFX_SAMPLE {\"kind\":\"kernel\",\"op\":%u,\"candidate\":%u,\"pixels\":%u,\"repeat\":%u,\"calls\":32,\"elapsed_us\":%" PRIu64 ",\"crc32\":\"%08" PRIx32 "\",\"exact\":%s,\"timer\":\"esp_timer_on_target\",\"heap_min\":%u,\"stack_high_water_bytes\":%u}\n",op,optimized,n,repeat,elapsed,checksum,ok?"true":"false",(unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),(unsigned)uxTaskGetStackHighWaterMark(NULL))){free(memory);say("GFX_BENCH_INCONCLUSIVE telemetry-lost\n");return;}
   }
  }
  if(!ok){say("GFX_FAILED kernel-exactness\n");free(memory);return;}
 }
 free(memory);say("GFX_BENCH_DONE {\"dropped_telemetry\":%" PRIu32 "}\n",dropped_telemetry);
}
static void serve(const uint32_t *v){
 uint16_t owner=(uint16_t)v[0],bank_id=(uint16_t)v[1];uint32_t client_epoch=v[2],bank_epoch=v[3],run_ms=v[4];
 if(!v[0]||v[0]>65535||!v[1]||v[1]>65535||owner==bank_id||!client_epoch||!bank_epoch||run_ms<1000||run_ms>600000){say("GFX_REFUSED arm-parameters\n");return;}
 if(arm_session_consumed){say("GFX_REFUSED one-arm-session-per-boot; fresh durable epochs required after an authorized reset\n");return;}
 if(!kernel_selftest()){say("GFX_REFUSED selftest-or-telemetry\n");return;}
 arm_session_consumed=true;
 /* Fresh epochs come from the external durable authority. The firmware has no
  * persistent epoch allocator and must never invent a reboot-safe identity.
  * At most one bank allocation/session per boot prevents resetting handle
  * generations under reused volatile epochs after an ordinary session stop. */
#if CONFIG_GFX_BANK_PSRAM
 const uint32_t caps=MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT;
#else
 const uint32_t caps=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
#endif
 uint8_t *memory=heap_caps_calloc(1,CONFIG_GFX_BANK_BYTES,caps);
 if(!memory){say("GFX_REFUSED bank-allocation\n");return;}
 if(!fr_bank_init(&bank,bank_id,bank_epoch,memory,CONFIG_GFX_BANK_BYTES)||!fr_bank_bind(&bank,owner,client_epoch)||!cm_service_init(&service,&bank)||!cm_service_arm(&service,true)){free(memory);say("GFX_REFUSED bank-initialization\n");return;}
 if(!say("GFX_BINARY_READY {\"slot_bytes\":1024,\"bank\":%u,\"owner\":%u,\"client_epoch\":%" PRIu32 ",\"bank_epoch\":%" PRIu32 ",\"run_ms\":%" PRIu32 ",\"bank_bytes\":%u}\n",bank_id,owner,client_epoch,bank_epoch,run_ms,(unsigned)CONFIG_GFX_BANK_BYTES)||!gfx_uart_wait_idle(gfx_uart_now()+250000)){cm_service_arm(&service,false);free(memory);return;}
 uint64_t deadline=gfx_uart_now()+(uint64_t)run_ms*1000,slot_started=0;size_t received=0;uint32_t invalid=0,timeouts=0,requests=0;bool tx_failed=false;
 while(gfx_uart_now()<deadline){
  uint8_t byte;unsigned budget=128;
  while(budget--&&gfx_uart_try_read(&byte)){
   if(!received){if(byte!='E')continue;slot_started=gfx_uart_now();}
   request[received++]=byte;
   if(received<=4&&byte!=(uint8_t)"ESPL"[received-1]){received=byte=='E'?1:0;if(received)request[0]='E';continue;}
   if(received==FR_SLOT){
    fr_frame decoded;
    if(fr_decode(request,FR_SLOT,&decoded)&&decoded.src==owner&&decoded.dst==bank_id&&cm_service_exchange(&service,owner,request,reply,gfx_uart_now())){
     uint64_t tx_deadline=gfx_uart_now()+250000;if(tx_deadline>deadline)tx_deadline=deadline;
     if(!gfx_uart_write(reply,FR_SLOT,tx_deadline)||!gfx_uart_wait_idle(tx_deadline)){tx_failed=true;break;}requests++;
    }else invalid++;
    received=0;slot_started=0;
   }
  }
  if(tx_failed)break;
  uint64_t current=gfx_uart_now();if(received&&current-slot_started>=500000){received=0;slot_started=0;timeouts++;}
  cm_service_step(&service,current);vTaskDelay(1);
 }
 /* No DMA ever references memory. Bounded cancellation precedes release. */
 cm_service_arm(&service,false);free(memory);
 say("\nGFX_BINARY_DONE {\"requests\":%" PRIu32 ",\"invalid_slots\":%" PRIu32 ",\"slot_timeouts\":%" PRIu32 ",\"tx_failed\":%s,\"dropped_telemetry\":%" PRIu32 "}\n",requests,invalid,timeouts,tx_failed?"true":"false",dropped_telemetry);
}
void app_main(void){
 esp_log_level_set("*",ESP_LOG_NONE);
 /* All text and binary traffic below has one owner and finite FIFO deadlines. */
 say("ESPluster Graphics Lab Draft/HOLD. No automatic job. UART0 115200 board-conditional.\nIDENTG <16 lower-case hex>\nBENCHG token REPEATS(1..100)\nARMG token OWNER BANK CLIENT_EPOCH BANK_EPOCH RUN_MS(1000..600000)\n");
 char line[160];unsigned used=0;bool overflow=false;uint64_t began=0;
 for(;;){
  uint8_t byte;if(!gfx_uart_try_read(&byte)){if(used&&gfx_uart_now()-began>2000000){used=0;overflow=false;}vTaskDelay(1);continue;}
  if(!used)began=gfx_uart_now();
  if(byte=='\r'||byte=='\n'){
   line[used]=0;uint32_t values[5];
   if(!used&&!overflow)continue;
   if(!overflow&&!strncmp(line,"IDENTG ",7)&&token_valid(line+7)){memcpy(token,line+7,17);identify();}
   else if(!overflow&&command(line,"BENCHG",values,1)&&values[0]>=1&&values[0]<=100)bench(values[0]);
   else if(!overflow&&command(line,"ARMG",values,5))serve(values);
   else say("GFX_REFUSED command\n");
   used=0;overflow=false;
  }else if(byte>=32&&byte<=126&&!overflow&&used<sizeof line-1)line[used++]=(char)byte;
  else overflow=true;
 }
}
