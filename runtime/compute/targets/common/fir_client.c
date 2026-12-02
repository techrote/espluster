#include "fir_client.h"
#include <string.h>
/* Independent Python oracle; cross-checked against C at 240-sample quanta.
 * These constants are references, not hardware observations. */
const uint32_t ff_expected_output_crc[FF_JOBS]={
 UINT32_C(0x51e766e9),UINT32_C(0xe134fe8a),UINT32_C(0xe134fe8a),UINT32_C(0xe134fe8a),
 UINT32_C(0xe134fe8a),UINT32_C(0xe134fe8a),UINT32_C(0xe134fe8a),UINT32_C(0xe134fe8a)
};
static const uint32_t object_bytes[FF_OBJECTS]={
 FF_SAMPLE_BYTES,FF_SAMPLE_BYTES,FF_STATE_BYTES,FF_COEFFICIENT_BYTES
};
static bool fail(ff_client *c,const char *reason){c->failure=reason;c->phase=FF_FAILED;return false;}
static uint64_t get64(const uint8_t *p){return (uint64_t)fr_get32(p)|(uint64_t)fr_get32(p+4)<<32;}
static uint32_t crc_update(uint32_t crc,const uint8_t *p,uint32_t count){
 for(uint32_t i=0;i<count;++i){
  crc^=p[i];
  for(unsigned bit=0;bit<8;++bit)crc=(crc>>1)^(UINT32_C(0xedb88320)&(0u-(crc&1u)));
 }return crc;
}
uint8_t ff_input_byte(uint32_t offset){
 if(offset>=FF_SAMPLE_BYTES)return 0;
 uint32_t i=offset/2;int32_t sample=(int32_t)((73u*i+101u*(i/17u))%32768u)-16384;
 return (uint8_t)((uint16_t)sample>>(8u*(offset&1u)));
}
uint8_t ff_expected_state_byte(uint32_t offset){
 if(offset>=FF_STATE_BYTES)return 0;
 if(offset<4)return (uint8_t)(UINT32_C(0x31524946)>>(8u*offset));
 if(offset==4)return FF_TAPS;
 if(offset<8)return 0;
 return ff_input_byte((FF_SAMPLES-FF_TAPS)*2u+offset-8u);
}
static void put_handle(uint8_t *p,fr_handle h){fr_put32(p,h.id);fr_put32(p+4,h.generation);}
static void put_ticket(uint8_t *p,cm_ticket t){fr_put32(p,t.id);fr_put32(p+4,t.generation);}
static void put_span(ff_client *c,unsigned object,uint32_t offset,uint32_t bytes){
 put_handle(c->body,c->objects[object]);fr_put32(c->body+8,offset);fr_put32(c->body+12,bytes);
}
bool ff_init(ff_client *c,uint16_t id,uint16_t bank,uint32_t ce,uint32_t be,uint64_t now){
 if(!c||now>UINT64_MAX-5000000u)return false;
 memset(c,0,sizeof *c);if(!fr_client_init(&c->client,id,bank,ce,be))return false;
 c->phase=FF_HELLO;c->now=now;c->operation_deadline=now+5000000u;return true;
}
bool ff_finished(const ff_client *c){return c&&(c->phase==FF_DONE||c->phase==FF_FAILED);}
bool ff_success(const ff_client *c){
 return c&&c->phase==FF_DONE&&c->allocations==FF_OBJECTS&&c->frees==FF_OBJECTS&&
  c->jobs_completed==FF_JOBS&&c->repetitions==FF_JOBS&&c->outputs_verified==FF_JOBS&&
  c->state_verified&&c->final_state_crc==FF_EXPECTED_STATE_CRC&&c->kernel_macs==UINT64_C(1966080);
}
static bool begin(ff_client *c,uint64_t now){
 size_t bytes=0;uint8_t kind=0;c->pending_count=0;
 switch(c->phase){
 case FF_CAPS:kind=CM_CAPS;break;
 case FF_ALLOC:
  if(c->allocations>=FF_OBJECTS)return fail(c,"allocation_phase");
  fr_put32(c->body,object_bytes[c->allocations]);fr_put32(c->body+4,FR_PAGE);
  kind=FR_ALLOC;bytes=8;break;
 case FF_WRITE_INPUT:{
  uint32_t count=FF_SAMPLE_BYTES-c->offset;if(count>FR_BLOCK)count=FR_BLOCK;
  put_span(c,FF_SOURCE,c->offset,count);
  for(uint32_t i=0;i<count;++i)c->body[16+i]=ff_input_byte(c->offset+i);
  kind=FR_WRITE;bytes=16+count;c->pending_count=count;break;
 }
 case FF_WRITE_COEFFICIENTS:
  put_span(c,FF_COEFFICIENTS,0,FF_COEFFICIENT_BYTES);
  for(unsigned i=0;i<FF_TAPS;++i)fr_put16(c->body+16+i*2,512);
  kind=FR_WRITE;bytes=16+FF_COEFFICIENT_BYTES;break;
 case FF_ZERO_STATE:
  put_span(c,FF_STATE,0,FF_STATE_BYTES);c->body[16]=0;kind=FR_FILL;bytes=17;break;
 case FF_SUBMIT:{
  cm_submission q={.kernel=CM_FIR_Q15,.source=c->objects[FF_SOURCE],
   .destination=c->objects[FF_DESTINATION],.state=c->objects[FF_STATE],
   .auxiliary=c->objects[FF_COEFFICIENTS],.count=FF_SAMPLES,.param0=FF_TAPS,.deadline_us=5000000};
  cm_submission_encode(c->body,&q);kind=CM_SUBMIT;bytes=CM_SUBMIT_BYTES;break;
 }
 case FF_POLL:case FF_RELEASE:
  put_ticket(c->body,c->job);bytes=8;kind=c->phase==FF_POLL?CM_POLL:CM_RELEASE;break;
 case FF_READ_OUTPUT:{
  uint32_t count=FF_SAMPLE_BYTES-c->offset;if(count>FR_BLOCK)count=FR_BLOCK;
  put_span(c,FF_DESTINATION,c->offset,count);kind=FR_READ;bytes=16;c->pending_count=count;break;
 }
 case FF_READ_STATE:
  put_span(c,FF_STATE,0,FF_STATE_BYTES);kind=FR_READ;bytes=16;c->pending_count=FF_STATE_BYTES;break;
 case FF_FREE:
  if(c->frees>=FF_OBJECTS)return fail(c,"free_phase");
  put_handle(c->body,c->objects[c->frees]);kind=FR_FREE;bytes=8;break;
 case FF_STATUS:kind=FR_STATUS;break;
 default:return fail(c,"invalid_phase");
 }
 if(now>UINT64_MAX-5000000u||!fr_client_begin(&c->client,kind,c->body,bytes,c->client.next))
  return fail(c,"begin_request");
 c->request_kind=kind;c->op_slots=0;c->operation_deadline=now+5000000u;return true;
}
bool ff_prepare(ff_client *c,uint64_t now,const uint8_t **tx){
 if(!c||!tx||ff_finished(c)||c->prepared)return false;
 if(now<c->now)return fail(c,"backward_clock");
 c->now=now;
 if(c->phase!=FF_HELLO&&!c->client.pending&&!begin(c,now))return false;
 if(now>=c->operation_deadline||c->op_slots>=16)return fail(c,"reply_deadline");
 if(c->op_slots%4==0){
  if(c->phase==FF_HELLO){if(!fr_client_hello(&c->client,c->tx))return fail(c,"hello_encode");}
  else memcpy(c->tx,c->client.request,FR_SLOT);
  if(c->op_slots)c->retries++;
 }else{
  fr_frame f={.type=FR_IDLE,.src=c->client.id,.dst=c->client.bank,.epoch=c->client.epoch};
  if(!fr_encode(c->tx,&f))return fail(c,"idle_encode");
 }
 c->prepared=true;*tx=c->tx;return true;
}
static bool accepted(ff_client *c,const fr_frame *f){
 if(fr_get16(f->payload)!=FR_OK)return fail(c,"remote_status");
 switch(c->phase){
 case FF_CAPS:
  if(f->len!=CM_CAPS_BYTES+4||fr_get16(f->payload+4)!=CM_VERSION||
   (fr_get16(f->payload+6)&3u)!=3u||!(fr_get32(f->payload+8)&(1u<<CM_FIR_Q15))||
   fr_get32(f->payload+20)!=c->client.bank_epoch||fr_get16(f->payload+24)!=c->client.bank||
   fr_get16(f->payload+26)!=CM_SUBMIT_BYTES)return fail(c,"caps_admission");
  c->phase=FF_ALLOC;break;
 case FF_ALLOC:
  c->objects[c->allocations]=(fr_handle){fr_get32(f->payload+4),fr_get32(f->payload+8)};
  if(++c->allocations==FF_OBJECTS){c->phase=FF_WRITE_INPUT;c->offset=0;}
  break;
 case FF_WRITE_INPUT:
  c->offset+=c->pending_count;if(c->offset==FF_SAMPLE_BYTES)c->phase=FF_WRITE_COEFFICIENTS;break;
 case FF_WRITE_COEFFICIENTS:c->phase=FF_ZERO_STATE;break;
 case FF_ZERO_STATE:c->phase=FF_SUBMIT;break;
 case FF_SUBMIT:
  c->job=(cm_ticket){fr_get32(f->payload+4),fr_get32(f->payload+8)};
  c->phase=FF_POLL;c->polls=0;break;
 case FF_POLL:{
  if(fr_get32(f->payload+4)!=c->job.id||fr_get32(f->payload+8)!=c->job.generation)
   return fail(c,"job_ticket_mismatch");
  if(++c->polls>128)return fail(c,"kernel_poll_bound");
  uint16_t state=fr_get16(f->payload+12);
  if(state==CM_DONE){
   if(fr_get16(f->payload+14)||fr_get32(f->payload+16)!=FF_SAMPLES||
    fr_get32(f->payload+20)!=FF_SAMPLES||fr_get32(f->payload+24)||
    !(fr_get32(f->payload+28)&CM_OUTPUT_VALID))return fail(c,"invalid_completed_job");
   uint64_t reads=get64(f->payload+36),writes=get64(f->payload+44),macs=get64(f->payload+52);
   if(reads!=7944u||writes!=9856u||macs!=245760u||get64(f->payload+60)!=15360u)
    return fail(c,"kernel_accounting_mismatch");
   c->kernel_reads+=reads;c->kernel_writes+=writes;c->kernel_macs+=macs;c->jobs_completed++;
   c->phase=FF_READ_OUTPUT;c->offset=0;c->crc_accumulator=UINT32_MAX;
  }else if(state!=CM_QUEUED&&state!=CM_RUNNING)return fail(c,"kernel_failed");
  break;
 }
 case FF_READ_OUTPUT:
  if(f->len!=4+c->pending_count||c->repetitions>=FF_JOBS)return fail(c,"output_length");
  c->crc_accumulator=crc_update(c->crc_accumulator,f->payload+4,c->pending_count);
  c->offset+=c->pending_count;
  if(c->offset==FF_SAMPLE_BYTES){
   c->output_crc[c->repetitions]=~c->crc_accumulator;
   if(c->output_crc[c->repetitions]!=ff_expected_output_crc[c->repetitions])
    return fail(c,"fir_output_crc_mismatch");
   c->outputs_verified++;c->phase=c->repetitions+1u==FF_JOBS?FF_READ_STATE:FF_RELEASE;
  }break;
 case FF_READ_STATE:
  if(f->len!=4+FF_STATE_BYTES)return fail(c,"state_length");
  for(uint32_t i=0;i<FF_STATE_BYTES;++i)
   if(f->payload[4+i]!=ff_expected_state_byte(i))return fail(c,"fir_state_mismatch");
  c->final_state_crc=fr_crc32(f->payload+4,FF_STATE_BYTES);
  if(c->final_state_crc!=FF_EXPECTED_STATE_CRC)return fail(c,"fir_state_crc_mismatch");
  c->state_verified=true;c->phase=FF_RELEASE;break;
 case FF_RELEASE:
  c->job=(cm_ticket){0,0};c->phase=++c->repetitions==FF_JOBS?FF_FREE:FF_SUBMIT;break;
 case FF_FREE:
  c->objects[c->frees]=(fr_handle){0,0};if(++c->frees==FF_OBJECTS)c->phase=FF_STATUS;break;
 case FF_STATUS:
  if(fr_get32(f->payload+4)>FR_OBJECTS||fr_get32(f->payload+12)>FR_CAPACITY||
   fr_get32(f->payload+8)>fr_get32(f->payload+12)/FR_PAGE)return fail(c,"invalid_bank_status");
  c->phase=FF_DONE;break;
 default:return fail(c,"unexpected_reply");
 }
 c->operations++;c->op_slots=0;return true;
}
bool ff_complete(ff_client *c,const uint8_t *rx,size_t bytes,uint64_t now){
 if(!c||!c->prepared||ff_finished(c))return false;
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
 if(c->phase==FF_HELLO){
  if(!fr_client_caps(&c->client,rx,bytes,&f))return fail(c,"hello_rejected");
  if(fr_get32(f.payload+12)<FF_RESIDENT_PAGE_BYTES)return fail(c,"bank_too_small");
  c->phase=FF_CAPS;c->op_slots=0;c->has_reply=true;memcpy(c->last_reply,rx,FR_SLOT);return true;
 }
 bool ok=c->request_kind>=CM_CAPS&&c->request_kind<=CM_RELEASE?
  cm_client_accept(&c->client,rx,bytes,&f):fr_client_accept(&c->client,rx,bytes,&f);
 if(!ok)return fail(c,"reply_rejected");
 if(!accepted(c,&f))return false;
 c->has_reply=true;memcpy(c->last_reply,rx,FR_SLOT);return true;
}
