#include "cm_transport.h"
#include <limits.h>
#include <string.h>
static void add(uint64_t *v,uint64_t n){*v=UINT64_MAX-*v<n?UINT64_MAX:*v+n;}
static cm_descriptor *desc(cm_link *l,cm_link_ticket t){
 if(!l||t.index>=CM_LINK_BUFFERS||!t.generation)return NULL;
 cm_descriptor *d=&l->buffers[t.index];
 return d->generation==t.generation&&d->state!=CM_BUFFER_FREE?d:NULL;
}
static const cm_descriptor *cdesc(const cm_link *l,cm_link_ticket t){
 if(!l||t.index>=CM_LINK_BUFFERS||!t.generation)return NULL;
 const cm_descriptor *d=&l->buffers[t.index];
 return d->generation==t.generation&&d->state!=CM_BUFFER_FREE?d:NULL;
}
void cm_link_init(cm_link *l,uint8_t id){
 if(!l)return;
 memset(l,0,sizeof *l);l->port_id=id;l->active=-1;l->next_generation=l->next_order=1;
}
cm_link_status cm_link_arm(cm_link *l,uint32_t a,uint32_t b){
 if(!l||!a||!b)return CM_LINK_BAD_ARGUMENT;
 if(l->quarantined)return CM_LINK_QUARANTINED;
 if(l->armed_once)return CM_LINK_BUSY;
 l->local_epoch=a;l->remote_epoch=b;l->armed=l->armed_once=true;return CM_LINK_OK;
}
cm_link_status cm_link_claim(cm_link *l,cm_link_ticket *t,uint8_t **tx,uint8_t **rx){
 if(!l||!t||!tx||!rx)return CM_LINK_BAD_ARGUMENT;
 if(l->quarantined)return CM_LINK_QUARANTINED;
 if(!l->armed)return CM_LINK_NOT_ARMED;
 if(l->exhausted||l->next_generation==UINT32_MAX){l->exhausted=true;return CM_LINK_EXHAUSTED;}
 for(uint8_t i=0;i<CM_LINK_BUFFERS;i++){
  cm_descriptor *d=&l->buffers[i];if(d->state!=CM_BUFFER_FREE)continue;
  memset(d,0,sizeof *d);d->generation=l->next_generation++;d->state=CM_BUFFER_CPU;
  t->index=i;t->generation=d->generation;*tx=d->tx;*rx=d->rx;return CM_LINK_OK;
 }return CM_LINK_BUSY;
}
cm_link_status cm_link_submit(cm_link *l,cm_link_ticket t,uint64_t now,uint64_t deadline){
 cm_descriptor *d=desc(l,t);if(!d)return CM_LINK_BAD_TICKET;
 if(l->quarantined)return CM_LINK_QUARANTINED;
 if(d->state!=CM_BUFFER_CPU)return CM_LINK_BUSY;
 if(deadline<=now)return CM_LINK_BAD_ARGUMENT;
 if(l->next_order==UINT32_MAX){l->exhausted=true;return CM_LINK_EXHAUSTED;}
 d->order=l->next_order++;d->deadline_us=deadline;d->submitted_us=now;d->state=CM_BUFFER_QUEUED;
 add(&l->counters.submitted,1);uint32_t n=0;
 for(unsigned i=0;i<CM_LINK_BUFFERS;i++)n+=l->buffers[i].state==CM_BUFFER_QUEUED;
 if(n>l->counters.peak_queued)l->counters.peak_queued=n;
 return CM_LINK_OK;
}
cm_link_status cm_link_cancel(cm_link *l,cm_link_ticket t){
 cm_descriptor *d=desc(l,t);if(!d)return CM_LINK_BAD_TICKET;
 if(d->state==CM_BUFFER_CPU||d->state==CM_BUFFER_QUEUED){
  d->state=CM_BUFFER_COMPLETE;d->result=CM_LINK_CANCELLED;add(&l->counters.queued_cancel,1);return CM_LINK_CANCELLED;
 }
 if(d->state==CM_BUFFER_DMA||d->state==CM_BUFFER_RELEASE){
  if(!d->cancel_requested)add(&l->counters.in_flight_cancel,1);
  d->cancel_requested=true;return CM_LINK_CANCEL_UNCERTAIN;
 }return d->state==CM_BUFFER_QUARANTINED?CM_LINK_QUARANTINED:CM_LINK_BUSY;
}
void cm_link_fault(cm_link *l,cm_link_status reason){
 if(!l||l->quarantined)return;
 l->quarantined=true;l->armed=false;add(&l->counters.faults,1);
 for(unsigned i=0;i<CM_LINK_BUFFERS;i++){
  cm_descriptor *d=&l->buffers[i];
  if(d->state==CM_BUFFER_DMA||d->state==CM_BUFFER_RELEASE){d->state=CM_BUFFER_QUARANTINED;d->result=reason;}
  else if(d->state==CM_BUFFER_CPU||d->state==CM_BUFFER_QUEUED){d->state=CM_BUFFER_COMPLETE;d->result=CM_LINK_QUARANTINED;}
 }
}
void cm_link_tick(cm_link *l,uint64_t now){
 if(!l||l->quarantined)return;
 for(unsigned i=0;i<CM_LINK_BUFFERS;i++){
  cm_descriptor *d=&l->buffers[i];
  if((d->state==CM_BUFFER_DMA||d->state==CM_BUFFER_RELEASE)&&now>=d->deadline_us){
   add(&l->counters.expired,1);cm_link_fault(l,CM_LINK_DEADLINE);return;
  }
  if(d->state==CM_BUFFER_QUEUED&&now>=d->deadline_us){
   d->state=CM_BUFFER_COMPLETE;d->result=CM_LINK_DEADLINE;add(&l->counters.expired,1);
  }
 }
}
cm_link_status cm_link_next(cm_link *l,uint64_t now,cm_link_ticket *t,const uint8_t **tx,uint8_t **rx){
 if(!l||!t||!tx||!rx)return CM_LINK_BAD_ARGUMENT;
 cm_link_tick(l,now);if(l->quarantined)return CM_LINK_QUARANTINED;
 if(!l->armed)return CM_LINK_NOT_ARMED;
 if(l->active>=0)return CM_LINK_BUSY;
 int n=-1;
 for(unsigned i=0;i<CM_LINK_BUFFERS;i++)if(l->buffers[i].state==CM_BUFFER_QUEUED&&
  (n<0||l->buffers[i].order<l->buffers[n].order))n=(int)i;
 if(n<0)return CM_LINK_BUSY;
 cm_descriptor *d=&l->buffers[n];
 if(now<d->submitted_us){cm_link_fault(l,CM_LINK_IO_ERROR);return CM_LINK_IO_ERROR;}
 d->state=CM_BUFFER_DMA;d->dma_started_us=now;add(&l->counters.queue_wait_us,now-d->submitted_us);
 l->active=(int8_t)n;t->index=(uint8_t)n;t->generation=d->generation;*tx=d->tx;*rx=d->rx;return CM_LINK_OK;
}
cm_link_status cm_link_dma_complete(cm_link *l,cm_link_ticket t,size_t tx,size_t rx,bool ok,uint64_t now){
 cm_descriptor *d=desc(l,t);if(!d)return CM_LINK_BAD_TICKET;
 if(l->quarantined)return CM_LINK_QUARANTINED;
 if(d->state!=CM_BUFFER_DMA||l->active!=(int8_t)t.index)return CM_LINK_BUSY;
 cm_link_tick(l,now);if(l->quarantined)return CM_LINK_QUARANTINED;
 if(!ok||tx!=CM_LINK_SLOT_BYTES||rx!=CM_LINK_SLOT_BYTES){
  cm_link_status e=ok?CM_LINK_BAD_LENGTH:CM_LINK_IO_ERROR;cm_link_fault(l,e);return e;
 }
 if(now<d->dma_started_us){cm_link_fault(l,CM_LINK_IO_ERROR);return CM_LINK_IO_ERROR;}
 d->dma_finished_us=now;d->state=CM_BUFFER_RELEASE;add(&l->counters.dma_wait_us,now-d->dma_started_us);return CM_LINK_OK;
}
cm_link_status cm_link_released(cm_link *l,cm_link_ticket t,uint64_t now){
 cm_descriptor *d=desc(l,t);if(!d)return CM_LINK_BAD_TICKET;
 if(l->quarantined)return CM_LINK_QUARANTINED;
 if(d->state!=CM_BUFFER_RELEASE||l->active!=(int8_t)t.index)return CM_LINK_BUSY;
 cm_link_tick(l,now);if(l->quarantined)return CM_LINK_QUARANTINED;
 if(now<d->dma_finished_us){cm_link_fault(l,CM_LINK_IO_ERROR);return CM_LINK_IO_ERROR;}
 d->state=CM_BUFFER_COMPLETE;d->result=d->cancel_requested?CM_LINK_CANCEL_UNCERTAIN:CM_LINK_OK;l->active=-1;
 add(&l->counters.release_wait_us,now-d->dma_finished_us);add(&l->counters.completed,1);
 add(&l->counters.bytes_tx,CM_LINK_SLOT_BYTES);add(&l->counters.bytes_rx,CM_LINK_SLOT_BYTES);return d->result;
}
cm_link_status cm_link_result(const cm_link *l,cm_link_ticket t,const uint8_t **rx){
 const cm_descriptor *d=cdesc(l,t);if(!d||!rx)return CM_LINK_BAD_TICKET;*rx=NULL;
 if(d->state==CM_BUFFER_QUARANTINED)return CM_LINK_QUARANTINED;
 if(d->state!=CM_BUFFER_COMPLETE)return CM_LINK_BUSY;
 if(d->result==CM_LINK_OK||d->result==CM_LINK_CANCEL_UNCERTAIN)*rx=d->rx;
 return d->result;
}
cm_link_status cm_link_recycle(cm_link *l,cm_link_ticket t){
 cm_descriptor *d=desc(l,t);if(!d)return CM_LINK_BAD_TICKET;
 if(d->state==CM_BUFFER_QUARANTINED)return CM_LINK_QUARANTINED;
 if(d->state!=CM_BUFFER_COMPLETE&&d->state!=CM_BUFFER_CPU)return CM_LINK_BUSY;
 d->state=CM_BUFFER_FREE;return CM_LINK_OK;
}
bool cm_link_has_queued(const cm_link *l){
 if(!l||!l->armed||l->quarantined||l->active>=0)return false;
 for(unsigned i=0;i<CM_LINK_BUFFERS;i++)if(l->buffers[i].state==CM_BUFFER_QUEUED)return true;
 return false;
}
int cm_links_round_robin(cm_link *const *ports,size_t count,uint8_t *cursor){
 if(!ports||!cursor||!count||count>CM_LINK_MAX_PORTS)return -1;
 for(size_t n=0;n<count;n++){size_t i=((size_t)*cursor+n)%count;
  if(cm_link_has_queued(ports[i])){*cursor=(uint8_t)((i+1u)%count);return (int)i;}}
 return -1;
}
const char *cm_link_status_name(cm_link_status s){
 static const char *const names[]={"ok","busy","not_armed","bad_ticket","bad_argument","deadline","cancelled","cancel_uncertain","io_error","bad_length","quarantined","exhausted"};
 return (unsigned)s<sizeof names/sizeof names[0]?names[s]:"unknown";
}
