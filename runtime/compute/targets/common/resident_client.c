#include "resident_client.h"
#include <string.h>
/* Separate scalar toroidal oracle, reproduced by resident_lab.py. */
const uint32_t rw_expected_crc[RW_JOBS]={UINT32_C(0x7c92d0f5),UINT32_C(0xa045b652)};
static bool fail(rw_client *c,const char *reason){c->failure=reason;c->phase=RW_FAILED;return false;}
static uint64_t get64(const uint8_t *p){return (uint64_t)fr_get32(p)|(uint64_t)fr_get32(p+4)<<32;}
static uint32_t crc_update(uint32_t crc,const uint8_t *p,uint32_t count){
 for(uint32_t i=0;i<count;++i){
  crc^=p[i];
  for(unsigned bit=0;bit<8;++bit)crc=(crc>>1)^(UINT32_C(0xedb88320)&(0u-(crc&1u)));
 }return crc;
}

uint8_t rw_input_byte(uint32_t offset){
 if(offset>=RW_BYTES)return 0;
 uint32_t v=offset+1u;v^=v<<13;v^=v>>17;v^=v<<5;
 return (uint8_t)(v%7u<2u);
}
static void put_handle(uint8_t *p,fr_handle h){fr_put32(p,h.id);fr_put32(p+4,h.generation);}
static void put_ticket(uint8_t *p,cm_ticket t){fr_put32(p,t.id);fr_put32(p+4,t.generation);}
static void put_span(rw_client *c,unsigned object,uint32_t offset,uint32_t bytes){
 put_handle(c->body,c->objects[object]);fr_put32(c->body+8,offset);fr_put32(c->body+12,bytes);
}
bool rw_init(rw_client *c,uint16_t id,uint16_t bank,uint32_t ce,uint32_t be,uint64_t now){
 if(!c||now>UINT64_MAX-5000000u)return false;
 memset(c,0,sizeof *c);if(!fr_client_init(&c->client,id,bank,ce,be))return false;
 c->phase=RW_HELLO;c->now=now;c->operation_deadline=now+5000000u;return true;
}
bool rw_finished(const rw_client *c){return c&&(c->phase==RW_DONE||c->phase==RW_FAILED);}

bool rw_success(const rw_client *c){
 return c&&c->phase==RW_DONE&&c->allocations==RW_OBJECTS&&c->frees==RW_OBJECTS&&
 c->jobs_completed==RW_JOBS&&c->repetitions==RW_JOBS&&c->observations_verified==RW_JOBS&&
 c->final_verified&&c->output_crc[0]==rw_expected_crc[0]&&c->output_crc[1]==rw_expected_crc[1];
}
static bool begin(rw_client *c,uint64_t now){
 size_t bytes=0;uint8_t kind=0;c->pending_count=0;
 switch(c->phase){
 case RW_CAPS:fr_put32(c->body,CM_RESIDENT_SELECTOR);bytes=4;kind=CM_CAPS;break;
 case RW_ALLOC:
  if(c->allocations>=RW_OBJECTS)return fail(c,"allocation_phase");
  fr_put32(c->body,RW_BYTES);fr_put32(c->body+4,FR_PAGE);kind=FR_ALLOC;bytes=8;break;
 case RW_UPLOAD:{
  uint32_t n=RW_BYTES-c->offset;if(n>FR_BLOCK)n=FR_BLOCK;
  put_span(c,0,c->offset,n);
  for(uint32_t i=0;i<n;i++)c->body[16+i]=rw_input_byte(c->offset+i);
  kind=FR_WRITE;bytes=16+n;c->pending_count=n;break;
 }
 case RW_SUBMIT:{
  if(c->repetitions>=RW_JOBS)return fail(c,"repetition_bound");
  unsigned source=c->repetitions%2u;
  cm_submission q={.kernel=CM_CA_WORLD,.flags=CM_WORLD_PERIODIC,
   .source=c->objects[source],.destination=c->objects[1u-source],.state=c->objects[2],
   .count=RW_BYTES*RW_STEPS,.param0=RW_WIDTH,.param1=RW_HEIGHT,.deadline_us=CM_MAX_DEADLINE_US};
  cm_submission_encode(c->body,&q);kind=CM_SUBMIT;bytes=CM_SUBMIT_BYTES;break;
 }
 case RW_POLL:case RW_RELEASE:
  put_ticket(c->body,c->job);bytes=8;kind=c->phase==RW_POLL?CM_POLL:CM_RELEASE;break;
 case RW_READ:{
  uint32_t n=RW_BYTES-c->offset;if(n>FR_BLOCK)n=FR_BLOCK;
  put_span(c,1u-c->repetitions%2u,c->offset,n);
  kind=FR_READ;bytes=16;c->pending_count=n;break;
 }
 case RW_FREE:
  if(c->frees>=RW_OBJECTS)return fail(c,"free_phase");
  put_handle(c->body,c->objects[c->frees]);kind=FR_FREE;bytes=8;break;
 case RW_STATUS:kind=FR_STATUS;break;
 default:return fail(c,"invalid_phase");
 }
 if(now>UINT64_MAX-5000000u||!fr_client_begin(&c->client,kind,c->body,bytes,c->client.next))
  return fail(c,"begin_request");
 c->request_kind=kind;c->op_slots=0;c->operation_deadline=now+5000000u;return true;
}
bool rw_prepare(rw_client *c,uint64_t now,const uint8_t **tx){
 if(!c||!tx||rw_finished(c)||c->prepared)return false;
 if(now<c->now)return fail(c,"backward_clock");
 c->now=now;
 if(c->phase!=RW_HELLO&&!c->client.pending&&!begin(c,now))return false;
 if(now>=c->operation_deadline||c->op_slots>=16)return fail(c,"reply_deadline");
 if(c->op_slots%4==0){
  if(c->phase==RW_HELLO){if(!fr_client_hello(&c->client,c->tx))return fail(c,"hello_encode");}
  else memcpy(c->tx,c->client.request,FR_SLOT);
  if(c->op_slots)c->retries++;
 }else{
  fr_frame f={.type=FR_IDLE,.src=c->client.id,.dst=c->client.bank,.epoch=c->client.epoch};
  if(!fr_encode(c->tx,&f))return fail(c,"idle_encode");
 }
 c->prepared=true;*tx=c->tx;return true;
}

static bool accepted(rw_client *c,const fr_frame *f){
 if(fr_get16(f->payload)!=FR_OK)return fail(c,"remote_status");
 switch(c->phase){
 case RW_CAPS:
  if(f->len!=CM_CAPS_BYTES+4||fr_get16(f->payload+4)!=CM_RESIDENT_VERSION||
   (fr_get16(f->payload+6)&3u)!=3u||!(fr_get32(f->payload+8)&(1u<<CM_CA_WORLD)))
   return fail(c,"caps_admission");
  c->phase=RW_ALLOC;break;
 case RW_ALLOC:
  c->objects[c->allocations]=(fr_handle){fr_get32(f->payload+4),fr_get32(f->payload+8)};
  if(++c->allocations==RW_OBJECTS){c->phase=RW_UPLOAD;c->offset=0;}
  break;
 case RW_UPLOAD:
  c->offset+=c->pending_count;if(c->offset==RW_BYTES)c->phase=RW_SUBMIT;break;
 case RW_SUBMIT:
  c->job=(cm_ticket){fr_get32(f->payload+4),fr_get32(f->payload+8)};c->phase=RW_POLL;c->polls=0;break;
 case RW_POLL:{
  if(++c->polls>2048)return fail(c,"poll_bound");
  uint16_t state=fr_get16(f->payload+12);
  if(state==CM_DONE){
   uint32_t crc=fr_get32(f->payload+24);
   if(fr_get16(f->payload+14)||fr_get32(f->payload+16)!=RW_BYTES*RW_STEPS||
    fr_get32(f->payload+20)!=RW_BYTES*RW_STEPS||fr_get32(f->payload+28)!=CM_OUTPUT_VALID||
    crc!=rw_expected_crc[c->repetitions])return fail(c,"world_result");
   uint64_t reads=get64(f->payload+36),writes=get64(f->payload+44);
   if(reads!=3u*RW_BYTES*RW_STEPS||writes!=RW_BYTES*RW_STEPS)return fail(c,"world_accounting");
   c->output_crc[c->repetitions]=crc;c->kernel_reads+=reads;c->kernel_writes+=writes;
   c->jobs_completed++;c->observations_verified++;
   if(c->repetitions+1u==RW_JOBS){c->phase=RW_READ;c->offset=0;c->crc_accumulator=UINT32_MAX;}
   else c->phase=RW_RELEASE;
  }else if(state!=CM_QUEUED&&state!=CM_RUNNING)return fail(c,"kernel_failed");
  break;
 }
 case RW_READ:
  if(f->len!=4+c->pending_count)return fail(c,"read_length");
  c->crc_accumulator=crc_update(c->crc_accumulator,f->payload+4,c->pending_count);
  c->offset+=c->pending_count;
  if(c->offset==RW_BYTES){
   if((~c->crc_accumulator)!=rw_expected_crc[RW_JOBS-1])return fail(c,"final_readback");
   c->final_verified=true;c->phase=RW_RELEASE;
  }break;
 case RW_RELEASE:
  c->job=(cm_ticket){0,0};c->phase=++c->repetitions==RW_JOBS?RW_FREE:RW_SUBMIT;break;
 case RW_FREE:
  c->objects[c->frees]=(fr_handle){0,0};if(++c->frees==RW_OBJECTS)c->phase=RW_STATUS;break;
 case RW_STATUS:
  if(fr_get32(f->payload+4)>FR_OBJECTS||fr_get32(f->payload+12)>FR_CAPACITY||
   fr_get32(f->payload+8)>fr_get32(f->payload+12)/FR_PAGE)return fail(c,"invalid_bank_status");
  c->phase=RW_DONE;break;
 default:return fail(c,"unexpected_reply");
 }
 c->operations++;c->op_slots=0;return true;
}
bool rw_complete(rw_client *c,const uint8_t *rx,size_t bytes,uint64_t now){
 if(!c||!c->prepared||rw_finished(c))return false;
 c->prepared=false;c->slots++;c->op_slots++;
 if(now<c->now)return fail(c,"backward_clock");
 c->now=now;if(now>=c->operation_deadline)return fail(c,"reply_deadline");
 fr_frame f;if(!fr_decode(rx,bytes,&f))return fail(c,"malformed_frame");
 if(f.type==FR_IDLE){
  if(f.src!=c->client.bank||f.dst!=c->client.id||f.epoch!=c->client.bank_epoch||
   f.seq||f.ack||f.job||f.credit||f.len)return fail(c,"wrong_idle_identity");
  return true;
 }
 if(c->has_reply&&!memcmp(rx,c->last_reply,FR_SLOT))return true;
 if(c->phase==RW_HELLO){
  if(!fr_client_caps(&c->client,rx,bytes,&f))return fail(c,"hello_rejected");
  if(fr_get32(f.payload+12)<RW_RESIDENT_PAGE_BYTES)return fail(c,"bank_too_small");
  c->phase=RW_CAPS;c->op_slots=0;c->has_reply=true;memcpy(c->last_reply,rx,FR_SLOT);return true;
 }
 bool ok=c->request_kind>=CM_CAPS&&c->request_kind<=CM_RELEASE?
  cm_client_accept(&c->client,rx,bytes,&f):fr_client_accept(&c->client,rx,bytes,&f);
 if(!ok)return fail(c,"reply_rejected");
 if(!accepted(c,&f))return false;
 c->has_reply=true;memcpy(c->last_reply,rx,FR_SLOT);return true;
}

