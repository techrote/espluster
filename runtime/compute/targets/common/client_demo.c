#include "client_demo.h"
#include <string.h>
static bool fail(cd_client *c,const char *s){c->phase=CD_FAILED;c->failure=s;return false;}
static void handle(uint8_t *p,fr_handle h){fr_put32(p,h.id);fr_put32(p+4,h.generation);}
static void ticket(uint8_t *p,cm_ticket t){fr_put32(p,t.id);fr_put32(p+4,t.generation);}
static void span(cd_client *c,uint32_t o,uint32_t n){handle(c->body,c->object);fr_put32(c->body+8,o);fr_put32(c->body+12,n);}
bool cd_init(cd_client *c,uint16_t id,uint16_t bank,uint32_t ce,uint32_t be,uint64_t now){
 return cd_init_repeats(c,id,bank,ce,be,CD_REPEATS,now);
}
bool cd_init_repeats(cd_client *c,uint16_t id,uint16_t bank,uint32_t ce,uint32_t be,uint32_t repeats,uint64_t now){
 if(!c||!repeats||repeats>CD_MAX_REPEATS||now>UINT64_MAX-5000000u)return false;
 memset(c,0,sizeof *c);if(!fr_client_init(&c->client,id,bank,ce,be))return false;
 c->phase=CD_HELLO;c->target_repetitions=repeats;c->now=now;c->operation_deadline=now+5000000u;
 for(uint32_t i=0;i<CD_RESIDENT_BYTES;i++)c->pattern[i]=(uint8_t)((i*37u+(i>>8)*19u)^0xa5u);
 c->expected_crc=fr_crc32(c->pattern,sizeof c->pattern);return true;
}
bool cd_finished(const cd_client *c){return c&&(c->phase==CD_DONE||c->phase==CD_FAILED);}
bool cd_success(const cd_client *c){return c&&c->phase==CD_DONE&&c->repetitions==c->target_repetitions&&c->observed_crc==c->expected_crc;}
static bool begin(cd_client *c,uint64_t now){
 size_t n=0;uint8_t k=0;
 switch(c->phase){
 case CD_CAPS:k=CM_CAPS;break;
 case CD_ALLOC:k=FR_ALLOC;fr_put32(c->body,CD_RESIDENT_BYTES);fr_put32(c->body+4,256);n=8;break;
 case CD_WRITE:{
  uint32_t count=CD_RESIDENT_BYTES-c->offset;if(count>FR_BLOCK)count=FR_BLOCK;
  span(c,c->offset,count);memcpy(c->body+16,c->pattern+c->offset,count);n=16+count;k=FR_WRITE;break;
 }
 case CD_SUBMIT:{
  cm_submission q={.kernel=CM_CRC,.source=c->object,.count=CD_RESIDENT_BYTES,.deadline_us=5000000u};
  cm_submission_encode(c->body,&q);n=CM_SUBMIT_BYTES;k=CM_SUBMIT;break;
 }
 case CD_POLL:case CD_RELEASE:ticket(c->body,c->job);n=8;k=c->phase==CD_POLL?CM_POLL:CM_RELEASE;break;
 case CD_READ:span(c,0,256);n=16;k=FR_READ;break;
 case CD_FREE:handle(c->body,c->object);n=8;k=FR_FREE;break;
 case CD_STATUS:k=FR_STATUS;break;
 default:return fail(c,"invalid_phase");
 }
 if(now>UINT64_MAX-5000000u||!fr_client_begin(&c->client,k,c->body,n,c->client.next))return fail(c,"begin_request");
 c->request_kind=k;c->op_slots=0;c->operation_deadline=now+5000000u;return true;
}
bool cd_prepare(cd_client *c,uint64_t now,const uint8_t **tx){
 if(!c||!tx||cd_finished(c)||c->prepared)return false;
 if(now<c->now)return fail(c,"backward_clock");
 c->now=now;
 if(c->phase!=CD_HELLO&&!c->client.pending&&!begin(c,now))return false;
 if(now>=c->operation_deadline||c->op_slots>=16)return fail(c,"reply_deadline");
 if(c->op_slots%4==0){
  if(c->phase==CD_HELLO){if(!fr_client_hello(&c->client,c->tx))return fail(c,"hello_encode");}
  else memcpy(c->tx,c->client.request,FR_SLOT);
  if(c->op_slots)c->retries++;
 }else{
  fr_frame q={.type=FR_IDLE,.src=c->client.id,.dst=c->client.bank,.epoch=c->client.epoch};
  if(!fr_encode(c->tx,&q))return fail(c,"idle_encode");
 }
 c->prepared=true;*tx=c->tx;return true;
}
static bool accepted(cd_client *c,const fr_frame *f){
 if(fr_get16(f->payload)!=FR_OK)return fail(c,"remote_status");
 switch(c->phase){
 case CD_CAPS:
  if(f->len!=CM_CAPS_BYTES+4||fr_get16(f->payload+4)!=CM_VERSION||
   (fr_get16(f->payload+6)&3)!=3||!(fr_get32(f->payload+8)&(1u<<CM_CRC))||
   fr_get32(f->payload+20)!=c->client.bank_epoch||fr_get16(f->payload+24)!=c->client.bank||
   fr_get16(f->payload+26)!=CM_SUBMIT_BYTES)return fail(c,"caps_admission");
  c->phase=CD_ALLOC;break;
 case CD_ALLOC:c->object=(fr_handle){fr_get32(f->payload+4),fr_get32(f->payload+8)};c->phase=CD_WRITE;c->offset=0;break;
 case CD_WRITE:
  c->offset+=CD_RESIDENT_BYTES-c->offset>FR_BLOCK?FR_BLOCK:CD_RESIDENT_BYTES-c->offset;
  if(c->offset==CD_RESIDENT_BYTES)c->phase=CD_SUBMIT;
  break;
 case CD_SUBMIT:c->job=(cm_ticket){fr_get32(f->payload+4),fr_get32(f->payload+8)};c->phase=CD_POLL;c->polls=0;break;
 case CD_POLL:{
  if(fr_get32(f->payload+4)!=c->job.id||fr_get32(f->payload+8)!=c->job.generation)return fail(c,"job_ticket_mismatch");
  uint32_t s=fr_get16(f->payload+12);if(++c->polls>128)return fail(c,"kernel_poll_bound");
  if(s==CM_DONE){
   if(fr_get16(f->payload+14)||fr_get32(f->payload+16)!=CD_RESIDENT_BYTES||
    fr_get32(f->payload+20)!=CD_RESIDENT_BYTES||!(fr_get32(f->payload+28)&CM_OUTPUT_VALID))return fail(c,"invalid_completed_job");
   c->observed_crc=fr_get32(f->payload+24);if(c->observed_crc!=c->expected_crc)return fail(c,"resident_crc_mismatch");
   c->phase=CD_RELEASE;
  }else if(s!=CM_QUEUED&&s!=CM_RUNNING)return fail(c,"kernel_failed");
  break;
 }
 case CD_RELEASE:if(++c->repetitions==c->target_repetitions)c->phase=CD_READ;else c->phase=CD_SUBMIT;break;
 case CD_READ:if(f->len!=260||memcmp(f->payload+4,c->pattern,256))return fail(c,"readback_mismatch");c->phase=CD_FREE;break;
 case CD_FREE:c->phase=CD_STATUS;break;
 case CD_STATUS:
  /* STATUS is bank-global; other admitted clients may still own objects. */
  if(fr_get32(f->payload+4)>FR_OBJECTS||fr_get32(f->payload+12)>FR_CAPACITY||
   fr_get32(f->payload+8)>fr_get32(f->payload+12)/FR_PAGE)return fail(c,"invalid_bank_status");
  c->phase=CD_DONE;break;
 default:return fail(c,"unexpected_reply");
 }
 c->operations++;c->op_slots=0;return true;
}
bool cd_complete(cd_client *c,const uint8_t *rx,size_t bytes,uint64_t now){
 if(!c||!c->prepared||cd_finished(c))return false;
 c->prepared=false;c->slots++;c->op_slots++;
 if(now<c->now)return fail(c,"backward_clock");
 c->now=now;fr_frame f;if(!fr_decode(rx,bytes,&f))return fail(c,"malformed_frame");
 if(f.type==FR_IDLE){
  if(f.src!=c->client.bank||f.dst!=c->client.id||f.epoch!=c->client.bank_epoch||f.seq||f.ack||f.job||f.credit||f.len)return fail(c,"wrong_idle_identity");
  return true;
 }
 /* A cached previous response can accompany the first slot of a new request.
  * Ignore only exact accepted bytes; do not advance or rewrite current request. */
 if(c->has_reply&&!memcmp(rx,c->last_reply,FR_SLOT))return true;
 if(c->phase==CD_HELLO){
  if(!fr_client_caps(&c->client,rx,bytes,&f))return fail(c,"hello_rejected");
  c->phase=CD_CAPS;c->op_slots=0;c->has_reply=true;memcpy(c->last_reply,rx,FR_SLOT);return true;
 }
 bool ok=c->request_kind>=CM_CAPS&&c->request_kind<=CM_RELEASE?
  cm_client_accept(&c->client,rx,bytes,&f):fr_client_accept(&c->client,rx,bytes,&f);
 if(!ok)return fail(c,"reply_rejected");
 if(!accepted(c,&f))return false;
 c->has_reply=true;memcpy(c->last_reply,rx,FR_SLOT);return true;
}
