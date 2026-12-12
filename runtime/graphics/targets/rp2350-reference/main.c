/* Stock Pico 2 SRAM-only resident graphics reference, controlled through SWD.
 * This target never initializes external GPIO, USB, UART, DMA, QMI PSRAM or PIO.
 * Loading/running through SWD is a separate owner-authorized physical action. */
#include "cm_service.h"
#include "gfx_kernels.h"
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/sync.h"
#include <string.h>
#ifndef GFX_SOURCE_SHA
#define GFX_SOURCE_SHA "unverified-local-build"
#endif
#define ARM_KEY UINT32_C(0x47584631)
enum { STATUS=1, ARM=2, EXCHANGE=3, STEP=4, STOP=5, BENCH=6 };
enum { IDLE=0, ACTIVE=1, STOPPED=2, FAILED=3 };
typedef struct {
 uint32_t magic,version,command_sequence,command,arm_key;
 uint32_t owner,bank,client_epoch,bank_epoch,run_ms,steps,abort_requested;
 uint32_t snapshot_begin,completed_sequence,result,state,actual_cpu_hz,bank_capacity;
 uint32_t submitted,completed,failed,kernel_steps,wire_requests,reply_valid;
 uint32_t bench_reference_us,bench_candidate_us,bench_crc32,bench_exact;
 uint32_t time_us_low,time_us_high,snapshot_end;
 char source[48];uint8_t request[FR_SLOT],response[FR_SLOT];
} gfx_rp_mailbox_type;
/* SWD writer publishes arguments/command, then command_sequence LAST.
 * SWD reader accepts an even, unchanged snapshot_begin/snapshot_end only. */
volatile gfx_rp_mailbox_type gfx_rp_mailbox={.magic=UINT32_C(0x47585031),.version=1,.source=GFX_SOURCE_SHA};
static fr_bank bank;static cm_service service;static uint8_t memory[65536],request[FR_SLOT],response[FR_SLOT];
static uint32_t state,last_command,snapshot,wire_requests;static uint64_t deadline,last_report;
static bool attempted,initialized;static uint16_t owner;
static void begin_update(void){
 if(!(snapshot&1u)){gfx_rp_mailbox.snapshot_begin=++snapshot;__dmb();}
}
static void report(uint32_t result){
 begin_update();
 gfx_rp_mailbox.completed_sequence=last_command;gfx_rp_mailbox.result=result;gfx_rp_mailbox.state=state;
 gfx_rp_mailbox.actual_cpu_hz=clock_get_hz(clk_sys);gfx_rp_mailbox.bank_capacity=sizeof memory;
 gfx_rp_mailbox.submitted=(uint32_t)service.stats.submitted;gfx_rp_mailbox.completed=(uint32_t)service.stats.completed;
 gfx_rp_mailbox.failed=(uint32_t)service.stats.failed;gfx_rp_mailbox.kernel_steps=(uint32_t)service.stats.steps;
 gfx_rp_mailbox.wire_requests=wire_requests;uint64_t now=time_us_64();
 gfx_rp_mailbox.time_us_low=(uint32_t)now;gfx_rp_mailbox.time_us_high=(uint32_t)(now>>32);
 __dmb();gfx_rp_mailbox.snapshot_end=++snapshot;__dmb();gfx_rp_mailbox.snapshot_begin=snapshot;
}
static void stop(void){if(initialized)(void)cm_service_arm(&service,false);state=STOPPED;}
static bool arm(void){
 uint32_t key=gfx_rp_mailbox.arm_key,o=gfx_rp_mailbox.owner,b=gfx_rp_mailbox.bank;
 uint32_t ce=gfx_rp_mailbox.client_epoch,be=gfx_rp_mailbox.bank_epoch,ms=gfx_rp_mailbox.run_ms;
 gfx_rp_mailbox.arm_key=0;
 if(attempted||state!=IDLE||key!=ARM_KEY||!o||o>65535||!b||b>65535||o==b||!ce||!be||ms<1000||ms>600000||gfx_rp_mailbox.abort_requested)return false;
 attempted=true;owner=(uint16_t)o;
 if(!fr_bank_init(&bank,(uint16_t)b,be,memory,sizeof memory)||!fr_bank_bind(&bank,owner,ce)||
    !cm_service_init(&service,&bank)||!cm_service_arm(&service,true)){state=FAILED;return false;}
 initialized=true;deadline=time_us_64()+(uint64_t)ms*1000;state=ACTIVE;return true;
}
static bool exchange(void){
 if(state!=ACTIVE)return false;
 for(unsigned i=0;i<FR_SLOT;i++)request[i]=gfx_rp_mailbox.request[i];
 fr_frame f;if(!fr_decode(request,FR_SLOT,&f)||f.src!=owner||f.dst!=bank.id||
    !cm_service_exchange(&service,owner,request,response,time_us_64()))return false;
 for(unsigned i=0;i<FR_SLOT;i++)gfx_rp_mailbox.response[i]=response[i];
 wire_requests++;gfx_rp_mailbox.reply_valid=last_command;return true;
}
static bool bench(void){
 /* An explicit finite command; no empirical result is asserted by this source. */
 static uint8_t indices[4096],palette[512],candidate[8192],reference[8192];
 if(state==ACTIVE)return false;
 for(unsigned i=0;i<sizeof indices;i++)indices[i]=(uint8_t)(i*79u+3u);
 for(unsigned i=0;i<sizeof palette;i++)palette[i]=(uint8_t)(i*37u+7u);
 uint64_t begin=time_us_64();
 for(unsigned i=0;i<32;i++)if(gxk_palette_expand_ref(indices,palette,reference,4096)!=GXK_OK)return false;
 gfx_rp_mailbox.bench_reference_us=(uint32_t)(time_us_64()-begin);begin=time_us_64();
 for(unsigned i=0;i<32;i++)if(gxk_palette_expand(indices,palette,candidate,4096)!=GXK_OK)return false;
 gfx_rp_mailbox.bench_candidate_us=(uint32_t)(time_us_64()-begin);
 gfx_rp_mailbox.bench_crc32=gxk_crc32(candidate,sizeof candidate);
 bool exact=!memcmp(reference,candidate,sizeof candidate);gfx_rp_mailbox.bench_exact=exact;return exact;
}
int main(void){
 report(0);
 for(;;){
  uint64_t now=time_us_64();
  if(state==ACTIVE&&(gfx_rp_mailbox.abort_requested||now>=deadline)){stop();report(0);}
  uint32_t sequence=gfx_rp_mailbox.command_sequence;
  if(sequence&&sequence!=last_command){
   begin_update();
   __dmb();uint32_t command=gfx_rp_mailbox.command;bool ok=false;
   if(last_command!=UINT32_MAX&&sequence==last_command+1){
    last_command=sequence;
    if(command==STATUS)ok=true;else if(command==ARM)ok=arm();else if(command==EXCHANGE)ok=exchange();
    else if(command==STOP){stop();ok=true;}
    else if(command==BENCH)ok=bench();
    else if(command==STEP&&state==ACTIVE&&gfx_rp_mailbox.steps<=16){
     unsigned n=gfx_rp_mailbox.steps;
     while(n--&&time_us_64()<deadline)(void)cm_service_step(&service,time_us_64());
     ok=true;
    }
   }report(ok?0:1);
  }
  if(state==ACTIVE)(void)cm_service_step(&service,time_us_64());
  if(now-last_report>=100000){last_report=now;report(gfx_rp_mailbox.result);}
  tight_loop_contents();
 }
}
