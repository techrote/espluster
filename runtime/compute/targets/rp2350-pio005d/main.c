/* 005D-B experimental NOR-boot resident machine. No automatic arm or bus probe. Build only until electrical admission. */
#include "cm_service.h"
#include "cm_pio_link.h"
#include "target005d.h"
#include "timing005d.h"
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/sync.h"
#include <string.h>
#ifndef CM_MACHINE_EXPERIMENTAL
#define CM_MACHINE_EXPERIMENTAL 0
#endif
#ifndef CM_SOURCE_SHA
#define CM_SOURCE_SHA "unverified-local-build"
#endif
enum { MACHINE_STATUS=1,MACHINE_ARM_SRAM=2,MACHINE_ARM_PSRAM=3,MACHINE_STOP=4 };
enum { MACHINE_IDLE=0,MACHINE_RUNNING=1,MACHINE_STOPPED=2,MACHINE_FAILED=3 };
#define MACHINE_ARM_KEY UINT32_C(0x434d3544)
#define B005D_POPULATION_KEY UINT32_C(0x3544424d)
typedef struct {
 uint32_t magic,version,command_sequence,command,arm_key,population_key;
 uint32_t tile,bank_epoch,client_epoch[2],worker_mask,requested_hz;
 uint32_t psram_requested_hz,verify_bytes,verify_seed,abort_requested;
 uint32_t snapshot_begin,result,state,experimental,completed_sequence;
 uint32_t bank_id,bank_capacity,psram_state,verified_bytes,psram_errors;
 uint32_t port_state[2],port_actual_hz[2],port_completed[2],port_faults[2];
 uint32_t bank_live_objects,bank_used_pages,job_submitted,job_completed,job_failed;
 uint32_t kernel_steps,kernel_time_us_low,kernel_time_us_high;
 uint32_t wire_bytes_low[2],wire_bytes_high[2],snapshot_end;char source[48];
} machine_mailbox;
/* Write arguments and command, then command_sequence LAST. */
volatile machine_mailbox cm_machine_mailbox={
 .magic=UINT32_C(0x434d3544),.version=2,.worker_mask=1,.requested_hz=100000,
 .psram_requested_hz=18750000u,.verify_bytes=4096,.verify_seed=0x2350a,
 .experimental=CM_MACHINE_EXPERIMENTAL,.source=CM_SOURCE_SHA
};
static fr_bank bank;static cm_service service;static cm_psram memory;static b005d_target target;
#if CM_MACHINE_EXPERIMENTAL
static uint8_t sram[32768];static bool attempted;
#endif
static cm_link links[2];static cm_pio_link drivers[2];static cm_link_ticket tickets[2];
static uint8_t cached[2][FR_SLOT];static uint16_t clients[2];
static uint32_t client_epochs[2],port_states[2],worker_mask,state,snapshot,last_command;
static bool pending[2],initialized;static uint64_t kernel_us,last_report;
static void report(uint32_t result){
 cm_machine_mailbox.snapshot_begin=++snapshot;__dmb();
 cm_machine_mailbox.result=result;cm_machine_mailbox.state=state;
 cm_machine_mailbox.experimental=CM_MACHINE_EXPERIMENTAL;cm_machine_mailbox.completed_sequence=last_command;
 cm_machine_mailbox.bank_id=bank.id;cm_machine_mailbox.bank_capacity=bank.capacity;
 cm_machine_mailbox.psram_state=(uint32_t)memory.state;cm_machine_mailbox.verified_bytes=memory.verified_bytes;
 cm_machine_mailbox.psram_errors=(uint32_t)memory.errors;
 cm_machine_mailbox.bank_live_objects=bank.stats.live_objects;cm_machine_mailbox.bank_used_pages=bank.stats.used_pages;
 cm_machine_mailbox.job_submitted=(uint32_t)service.stats.submitted;cm_machine_mailbox.job_completed=(uint32_t)service.stats.completed;
 cm_machine_mailbox.job_failed=(uint32_t)service.stats.failed;cm_machine_mailbox.kernel_steps=(uint32_t)service.stats.steps;
 cm_machine_mailbox.kernel_time_us_low=(uint32_t)kernel_us;cm_machine_mailbox.kernel_time_us_high=(uint32_t)(kernel_us>>32);
 for(unsigned p=0;p<2;p++){
  cm_machine_mailbox.port_state[p]=port_states[p];cm_machine_mailbox.port_actual_hz[p]=drivers[p].actual_hz;
  cm_machine_mailbox.port_completed[p]=(uint32_t)links[p].counters.completed;cm_machine_mailbox.port_faults[p]=(uint32_t)links[p].counters.faults;
  uint64_t bytes=links[p].counters.bytes_tx+links[p].counters.bytes_rx;
  cm_machine_mailbox.wire_bytes_low[p]=(uint32_t)bytes;cm_machine_mailbox.wire_bytes_high[p]=(uint32_t)(bytes>>32);
 }
 __dmb();cm_machine_mailbox.snapshot_end=++snapshot;__dmb();cm_machine_mailbox.snapshot_begin=snapshot;
}
static void stop_machine(uint32_t next_state){
 if(initialized)(void)cm_service_arm(&service,false);
 for(unsigned p=0;p<2;p++)if(drivers[p].opened){
  cm_pio_link_quarantine(&drivers[p],CM_LINK_CANCEL_UNCERTAIN);if(port_states[p]==1)port_states[p]=3;
 }
 if(memory.io.stop){
  if(next_state==MACHINE_FAILED&&memory.state!=CM_PSRAM_IDLE&&memory.state!=CM_PSRAM_STOPPED)cm_psram_quarantine(&memory);
  else if(memory.state!=CM_PSRAM_QUARANTINED)cm_psram_stop(&memory);
  else b005d_safe_idle(&target);
 }else b005d_safe_idle(&target);
 bank.capacity=0;
 memset(cached,0,sizeof cached);memset(pending,0,sizeof pending);
 state=next_state;
}
#if CM_MACHINE_EXPERIMENTAL
static bool arm_machine(uint32_t command){
 uint32_t tile=cm_machine_mailbox.tile,mask=cm_machine_mailbox.worker_mask;
 uint32_t epoch=cm_machine_mailbox.bank_epoch,hz=cm_machine_mailbox.requested_hz;
 uint32_t arm=cm_machine_mailbox.arm_key,population=cm_machine_mailbox.population_key;
 uint32_t ce[2]={cm_machine_mailbox.client_epoch[0],cm_machine_mailbox.client_epoch[1]};
 cm_machine_mailbox.arm_key=0;cm_machine_mailbox.population_key=0;
 if(attempted||state!=MACHINE_IDLE||cm_machine_mailbox.abort_requested||arm!=MACHINE_ARM_KEY||tile>1||
  !mask||mask>3||!epoch||hz<100000||hz>10000000||((mask&1)&&!ce[0])||((mask&2)&&!ce[1]))return false;
 if(command==MACHINE_ARM_PSRAM&&(population!=B005D_POPULATION_KEY||cm_machine_mailbox.verify_bytes!=CM_PSRAM_BYTES))return false;
 attempted=true;worker_mask=mask;uint16_t bank_id=(uint16_t)(101+tile);bool ok=false;
 if(command==MACHINE_ARM_SRAM)ok=fr_bank_init(&bank,bank_id,epoch,sram,sizeof sram);
 else if(command==MACHINE_ARM_PSRAM){
  cm_psram_profile profile;cm_psram_io io;fr_storage storage;uint32_t capacity;
  ok=b005d_target_bind(&target,true,&io)&&cm_psram_make_profile(clock_get_hz(clk_sys),cm_machine_mailbox.psram_requested_hz,&profile)&&
   cm_psram_init(&memory,&io,&profile)&&cm_psram_arm(&memory,CM_PSRAM_ARM_KEY,true)&&
   cm_psram_probe(&memory)&&cm_psram_verify(&memory,cm_machine_mailbox.verify_bytes,cm_machine_mailbox.verify_seed)&&
   cm_psram_storage(&memory,&storage,&capacity)&&fr_bank_init_backend(&bank,bank_id,epoch,&storage,capacity);
 }
 if(!ok||!cm_service_init(&service,&bank)){stop_machine(MACHINE_FAILED);return false;}
 initialized=true;
 for(unsigned p=0;p<2;p++){
  clients[p]=(uint16_t)(1+tile*2+p);client_epochs[p]=ce[p];if(!(mask&(1u<<p)))continue;
  cm_link_init(&links[p],(uint8_t)p);fr_frame idle={.type=FR_IDLE,.src=bank_id,.dst=clients[p],.epoch=epoch};
  if(!fr_bank_bind(&bank,clients[p],ce[p])||!fr_encode(cached[p],&idle)||
   cm_link_arm(&links[p],epoch,ce[p])!=CM_LINK_OK||
   !cm_pio_link_open(&drivers[p],&links[p],p?CM_PIO_WORKER1:CM_PIO_WORKER0,hz)){stop_machine(MACHINE_FAILED);return false;}
  port_states[p]=1;
 }
 if(!cm_service_arm(&service,true)){stop_machine(MACHINE_FAILED);return false;}
 state=MACHINE_RUNNING;return true;
}
#endif
static void port_fault(unsigned p,cm_link_status reason){
 cm_service_cancel_owner(&service,clients[p]);
 cm_pio_link_quarantine(&drivers[p],reason);port_states[p]=3;
}
static bool receive(unsigned p,const uint8_t *rx,uint64_t now){
 fr_frame f;
 if(!fr_decode(rx,FR_SLOT,&f)||f.src!=clients[p]||f.dst!=bank.id||f.epoch!=client_epochs[p])return false;
 /* Cache survives idle polls. Client ignores only exact last-response replay. */
 if(f.type==FR_IDLE)return !f.seq&&!f.ack&&!f.job&&!f.credit&&!f.len;
 return cm_service_exchange(&service,clients[p],rx,cached[p],now);
}
static bool memory_healthy(void){
 if(memory.state==CM_PSRAM_QUARANTINED||target.terminal){stop_machine(MACHINE_FAILED);report(1);return false;}
 return true;
}
static void poll_port(unsigned p,uint64_t now){
 if(state!=MACHINE_RUNNING||!(worker_mask&(1u<<p))||port_states[p]!=1||!memory_healthy())return;
 cm_pio_link_poll(&drivers[p],now);if(links[p].quarantined){port_fault(p,CM_LINK_QUARANTINED);return;}
 if(pending[p]){
  const uint8_t *rx;cm_link_status result=cm_link_result(&links[p],tickets[p],&rx);if(result==CM_LINK_BUSY)return;
  bool ok=result==CM_LINK_OK&&rx&&receive(p,rx,time_us_64());
  if(!memory_healthy())return;
  if(!ok){port_fault(p,CM_LINK_IO_ERROR);return;}
  if(cm_link_recycle(&links[p],tickets[p])!=CM_LINK_OK){port_fault(p,CM_LINK_IO_ERROR);return;}
  pending[p]=false;
  /* DONE precedes final READY-low; inspect only after ownership returns. */
  if(gpio_get(drivers[p].done)){
   cm_service_cancel_owner(&service,clients[p]);port_states[p]=2;return;
  }
 }
 uint8_t *tx,*rx;
 if(cm_link_claim(&links[p],&tickets[p],&tx,&rx)!=CM_LINK_OK){port_fault(p,CM_LINK_IO_ERROR);return;}
 if(!memory_healthy())return;
 memcpy(tx,cached[p],FR_SLOT);now=time_us_64();
 if(cm_link_submit(&links[p],tickets[p],now,now+5000000u)!=CM_LINK_OK){port_fault(p,CM_LINK_IO_ERROR);return;}
 pending[p]=true;
}
int main(void){
 cm_psram_profile profile;cm_psram_io io;
 if(!b005d_target_bind(&target,false,&io)||!cm_psram_make_profile(clock_get_hz(clk_sys),18750000u,&profile)||!cm_psram_init(&memory,&io,&profile))state=MACHINE_FAILED;
 report(0);
 for(;;){
  if(state==MACHINE_RUNNING)(void)memory_healthy();
  if(cm_machine_mailbox.abort_requested&&state==MACHINE_RUNNING){stop_machine(MACHINE_STOPPED);report(0);}
  uint32_t sequence=cm_machine_mailbox.command_sequence;
  if(sequence&&sequence!=last_command){
   __dmb();uint32_t command=cm_machine_mailbox.command;bool ok=false;
   if(last_command!=UINT32_MAX&&sequence==last_command+1u){
    if(command==MACHINE_STATUS)ok=true;
    else if(command==MACHINE_STOP){stop_machine(MACHINE_STOPPED);ok=true;}
#if CM_MACHINE_EXPERIMENTAL
    else if(command==MACHINE_ARM_SRAM||command==MACHINE_ARM_PSRAM)ok=arm_machine(command);
#else
    else{cm_machine_mailbox.arm_key=0;cm_machine_mailbox.population_key=0;}
#endif
    last_command=sequence;
   }report(ok?0u:1u);
  }
  if(state==MACHINE_RUNNING){
   for(unsigned p=0;p<2;p++)poll_port(p,time_us_64());
   if(state==MACHINE_RUNNING){uint64_t before=time_us_64();(void)cm_service_step(&service,before);kernel_us+=time_us_64()-before;(void)memory_healthy();}
  }
  uint64_t now=time_us_64();if(now-last_report>=100000u){last_report=now;report(cm_machine_mailbox.result);}
  tight_loop_contents();
 }
}
