/* Custom SRAM/SWD mailbox probe; no GPIO drive until explicit ARM. */
#include "cm_pio_link.h"
#include "pico/stdlib.h"
#include "hardware/sync.h"
#ifndef CM_SOURCE_SHA
#define CM_SOURCE_SHA "unverified-local-build"
#endif
typedef struct {
 uint32_t magic,version,command,command_sequence,acknowledged;
 uint32_t role,requested_hz,local_epoch,remote_epoch;
 uint32_t response,phase,actual_hz,wire_tx_bytes,wire_rx_bytes,descriptor_generation,transport_faults;
 uint8_t tx[CM_LINK_SLOT_BYTES],rx[CM_LINK_SLOT_BYTES];char source[48];
} transport_mailbox;
/* Commands1ARM,2TRANSFER,3TERMINAL. Write sequence last. No autonomous rearm. */
volatile transport_mailbox cm_transport_mailbox={.magic=0x434d5431u,.version=1,.source=CM_SOURCE_SHA};
static cm_link link;static cm_pio_link driver;static cm_link_ticket pending;static bool in_flight;
int main(void){
 cm_link_init(&link,0);uint32_t last=0;
 for(;;){
  uint64_t now=time_us_64();if(driver.opened)cm_pio_link_poll(&driver,now);
  if(in_flight){
   const uint8_t *rx;cm_link_status s=cm_link_result(&link,pending,&rx);
   if(s!=CM_LINK_BUSY){
    if(rx)for(unsigned i=0;i<CM_LINK_SLOT_BYTES;i++)cm_transport_mailbox.rx[i]=rx[i];
    cm_transport_mailbox.response=(uint32_t)s;
    if(s!=CM_LINK_QUARANTINED)(void)cm_link_recycle(&link,pending);
    in_flight=false;
   }
  }
  uint32_t seq=cm_transport_mailbox.command_sequence;
  if(seq&&seq!=last&&last!=UINT32_MAX){
   __dmb();uint32_t cmd=cm_transport_mailbox.command;cm_link_status s=CM_LINK_BAD_ARGUMENT;
   if(seq==last+1u){
    if(cmd==1&&!driver.opened&&!link.armed_once){
     if(cm_link_arm(&link,cm_transport_mailbox.local_epoch,cm_transport_mailbox.remote_epoch)==CM_LINK_OK&&
      cm_pio_link_open(&driver,&link,(cm_pio_role)cm_transport_mailbox.role,cm_transport_mailbox.requested_hz))s=CM_LINK_OK;
     else{cm_link_fault(&link,CM_LINK_IO_ERROR);s=CM_LINK_IO_ERROR;}
    }else if(cmd==2&&driver.opened&&!in_flight){
     uint8_t *tx,*rx;s=cm_link_claim(&link,&pending,&tx,&rx);
     if(s==CM_LINK_OK){
      for(unsigned i=0;i<CM_LINK_SLOT_BYTES;i++)tx[i]=cm_transport_mailbox.tx[i];
      s=cm_link_submit(&link,pending,now,now+5000000u);in_flight=s==CM_LINK_OK;
      cm_transport_mailbox.descriptor_generation=pending.generation;
     }
    }else if(cmd==3&&driver.opened){cm_pio_link_quarantine(&driver,CM_LINK_CANCEL_UNCERTAIN);s=CM_LINK_QUARANTINED;}
    last=seq;
   }
   cm_transport_mailbox.response=(uint32_t)s;cm_transport_mailbox.acknowledged=seq;
  }
  cm_transport_mailbox.phase=(uint32_t)driver.phase;cm_transport_mailbox.actual_hz=driver.actual_hz;
  cm_transport_mailbox.wire_tx_bytes=(uint32_t)link.counters.bytes_tx;cm_transport_mailbox.wire_rx_bytes=(uint32_t)link.counters.bytes_rx;
  cm_transport_mailbox.transport_faults=(uint32_t)link.counters.faults;tight_loop_contents();
 }
}
