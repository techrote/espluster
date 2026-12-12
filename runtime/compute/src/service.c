#include "cm_service.h"
#include "../../graphics/kernels/include/gfx_kernels.h"
#include <float.h>
#include <limits.h>
#include <math.h>
#include <string.h>
_Static_assert(sizeof(float)==4 && FLT_RADIX==2 && FLT_MANT_DIG==24,"FFT requires binary32");
#define FIR_MAGIC UINT32_C(0x31524946)
#define DELAY_MAGIC UINT32_C(0x314c4445)
#define DECIMATE_MAGIC UINT32_C(0x32444352)
#define SPECTRUM_MAGIC UINT32_C(0x32505352)
#define SYNTH_MAGIC UINT32_C(0x32595352)
static void put64(uint8_t *p,uint64_t n){fr_put32(p,(uint32_t)n);fr_put32(p+4,(uint32_t)(n>>32));}
static bool active(const cm_job *j){return j->state==CM_QUEUED||j->state==CM_RUNNING;}
static bool present(fr_handle h){return h.id!=0||h.generation!=0;}
static bool equal(fr_handle a,fr_handle b){return a.id==b.id&&a.generation==b.generation;}
static uint32_t peer_epoch(const fr_bank *b,uint16_t owner){
 for(unsigned i=0;i<FR_PEERS;i++)if(b->peers[i].id==owner)return b->peers[i].epoch;
 return 0;
}
static void sync_epoch(cm_service *s){
 bool reset=s->bank_epoch!=s->bank->epoch;
 for(unsigned i=0;i<CM_JOBS;i++){
  cm_job *j=&s->jobs[i];
  if(reset||(j->state!=CM_FREE&&j->client_epoch!=peer_epoch(s->bank,j->owner))){
   if(active(j))s->stats.failed++;
   uint32_t gen=j->generation;memset(j,0,sizeof *j);j->generation=gen;
  }
 }
 if(reset){s->armed=false;s->bank_epoch=s->bank->epoch;memset(s->resident_client_epoch,0,sizeof s->resident_client_epoch);memset(s->graphics_client_epoch,0,sizeof s->graphics_client_epoch);}
}
void cm_submission_encode(uint8_t out[CM_SUBMIT_BYTES],const cm_submission *q){
 memset(out,0,CM_SUBMIT_BYTES);fr_put16(out,q->kernel);fr_put16(out+2,q->flags);
 fr_handle h[4]={q->source,q->destination,q->state,q->auxiliary};
 for(unsigned i=0;i<4;i++){fr_put32(out+4+i*8,h[i].id);fr_put32(out+8+i*8,h[i].generation);}
 uint32_t a[7]={q->source_offset,q->destination_offset,q->state_offset,q->count,q->param0,q->param1,q->deadline_us};
 for(unsigned i=0;i<7;i++)fr_put32(out+36+i*4,a[i]);
}
bool cm_submission_decode(cm_submission *q,const uint8_t *p,size_t n){
 if(!q||!p||n!=CM_SUBMIT_BYTES)return false;
 memset(q,0,sizeof *q);q->kernel=fr_get16(p);q->flags=fr_get16(p+2);
 fr_handle *h[4]={&q->source,&q->destination,&q->state,&q->auxiliary};
 for(unsigned i=0;i<4;i++){h[i]->id=fr_get32(p+4+i*8);h[i]->generation=fr_get32(p+8+i*8);}
 q->source_offset=fr_get32(p+36);q->destination_offset=fr_get32(p+40);q->state_offset=fr_get32(p+44);
 q->count=fr_get32(p+48);q->param0=fr_get32(p+52);q->param1=fr_get32(p+56);q->deadline_us=fr_get32(p+60);return true;
}
static enum fr_status check_span(cm_service *s,uint16_t owner,fr_handle h,uint32_t off,uint32_t n){
 uint32_t size=0;enum fr_status e=fr_bank_local_info(s->bank,owner,s->bank_epoch,h,&size);
 if(e!=FR_OK)return e;
 return n&&off<=size&&n<=size-off?FR_OK:FR_BOUNDS;
}
static enum fr_status validate(cm_service *s,uint16_t owner,const cm_submission *q){
 if(q->kernel>=CM_GRAPHICS_KERNEL_COUNT||q->state_offset||!q->count||q->count>CM_MAX_UNITS||
    ((q->kernel==CM_CA_WORLD||q->kernel==CM_DIFFUSION_WORLD)?q->flags>CM_WORLD_CLAMP:
     (q->kernel==CM_FIELD_OBSERVE?q->flags>1:q->flags!=0))||
    !q->deadline_us||q->deadline_us>CM_MAX_DEADLINE_US||s->now>UINT64_MAX-q->deadline_us)return FR_BAD_REQUEST;
 fr_handle hs[4]={q->source,q->destination,q->state,q->auxiliary};
 for(unsigned i=0;i<4;i++)if(present(hs[i])){
  if(!hs[i].id||!hs[i].generation)return FR_BAD_HANDLE;
  for(unsigned j=i+1;j<4;j++)if(equal(hs[i],hs[j]))return FR_BAD_REQUEST;
 }
 uint32_t in=q->count,out=q->count,state=0,aux=0;
 switch(q->kernel){
 case CM_FILL:in=0;if(q->param0>255||q->param1)return FR_BAD_REQUEST;break;
 case CM_COPY:case CM_CRC:
  if(q->param0||q->param1)return FR_BAD_REQUEST;
  if(q->kernel==CM_CRC)out=0;
  break;
 case CM_FIR_Q15:
  if(!q->param0||q->param0>EC_MAX_FIR_TAPS||q->param1)return FR_BAD_REQUEST;
  in=out=q->count*2;aux=q->param0*2;if(present(q->state))state=CM_FIR_STATE_BYTES;break;
 case CM_DELAY_Q15:
  if(q->param0<2||q->param0>(FR_CAPACITY-CM_DELAY_HEADER_BYTES)/2||(q->param1&65535u)>32768)return FR_BAD_REQUEST;
  in=out=q->count*2;state=CM_DELAY_HEADER_BYTES+q->param0*2;break;
 case CM_CA_STEP:case CM_DIFFUSION:
  if(!q->param0||q->param0>EC_MAX_TILE_WIDTH||!q->param1||q->param1>CM_MAX_UNITS/q->param0||
     q->param0*q->param1!=q->count)return FR_BAD_REQUEST;
  in=(q->param0+2)*(q->param1+2);if(q->kernel==CM_DIFFUSION){in*=2;out*=2;}break;
 case CM_CA_WORLD:case CM_DIFFUSION_WORLD:{
  if(!q->param0||q->param0>EC_MAX_TILE_WIDTH||!q->param1||q->param1>CM_MAX_UNITS/q->param0)return FR_BAD_REQUEST;
  uint32_t area=q->param0*q->param1;
  if(q->count%area)return FR_BAD_REQUEST;
  in=out=state=area*(q->kernel==CM_CA_WORLD?1u:2u);break;
 }
 case CM_SPECTRUM256:
  if(q->count%256u||q->count/256u>CM_SPECTRUM_MAX_FRAMES||q->param0||q->param1)return FR_BAD_REQUEST;
  in=q->count*8u;out=CM_SPECTRUM_BANDS*4u;state=CM_SPECTRUM_STATE_BYTES;aux=1024;break;
 case CM_FIR_DECIMATE:
  if(!q->param0||q->param0>EC_MAX_FIR_TAPS||q->param1<2||q->param1>64)return FR_BAD_REQUEST;
  in=q->count*2u;out=((q->count+q->param1-1)/q->param1)*2u;
  state=CM_DECIMATE_STATE_BYTES;aux=q->param0*2u;break;
 case CM_SYNTH_DELAY_Q15:{
  if(!q->param0||q->param0>EC_MAX_OSCILLATORS)return FR_BAD_REQUEST;
  uint32_t header=CM_SYNTH_HEADER_BYTES+CM_SYNTH_VOICE_BYTES*q->param0;
  if(q->param1<2||q->param1>(FR_CAPACITY-header)/2u)return FR_BAD_REQUEST;
  in=0;out=q->count*2u;state=header+2u*q->param1;break;
 }
 case CM_FIELD_OBSERVE:{
  if(!q->param0||q->param0>256u||!q->param1||q->param1>256u||q->count!=q->param0*q->param1)return FR_BAD_REQUEST;
  uint32_t ow=q->param0>CM_OBSERVE_EDGE?CM_OBSERVE_EDGE:q->param0;
  uint32_t oh=q->param1>CM_OBSERVE_EDGE?CM_OBSERVE_EDGE:q->param1;
  in=q->count*(q->flags?2u:1u);out=ow*oh;break;
 }
 case CM_GFX_PALETTE_EXPAND:
  if(q->param0||q->param1)return FR_BAD_REQUEST;
  in=q->count;out=q->count*2u;aux=512;break;
 case CM_GFX_BYTESWAP:
  if(q->param0||q->param1)return FR_BAD_REQUEST;
  in=out=q->count*2u;break;
 case CM_GFX_XOR:
  if(q->param0||q->param1)return FR_BAD_REQUEST;
  in=out=aux=q->count;break;
 case CM_GFX_BLEND:
  if(q->param0>255u||q->param1)return FR_BAD_REQUEST;
  in=out=aux=q->count*2u;break;
 case CM_GFX_SCALE_NEAREST:{
  uint32_t sw=q->param0&65535u,sh=q->param0>>16,w=q->param1&65535u,h=q->param1>>16;
  if(!sw||sw>CM_GRAPHICS_SCALE_SOURCE_WIDTH||!sh||sh>1024u||!w||w>1024u||!h||h>1024u||q->count!=w*h)return FR_BAD_REQUEST;
  in=sw*sh*2u;out=w*h*2u;break;
 }
 case CM_GFX_COMPARE:
  if(q->param0||q->param1)return FR_BAD_REQUEST;
  in=aux=q->count;out=0;break;
 case CM_GFX_PUBLISH:{
  uint32_t size=0;
  if(q->source_offset||q->param1)return FR_BAD_REQUEST;
  enum fr_status e=fr_bank_local_info(s->bank,owner,s->bank_epoch,q->source,&size);
  if(e!=FR_OK)return e;
  if(size!=q->count)return FR_BOUNDS;
  in=q->count;out=0;break;
 }
 case CM_FFT:
  if(q->count<2||q->count>128||(q->count&(q->count-1))||q->param0||q->param1>1)return FR_BAD_REQUEST;
  in=out=q->count*8;break;
 default:return FR_UNSUPPORTED;
 }
 uint32_t sizes[4]={in,out,state,aux},offsets[4]={q->source_offset,q->destination_offset,0,0};
 for(unsigned i=0;i<4;i++){
  if(sizes[i]){
   /* Reject writes to an already published/borrowed object at admission. A
    * rejected request must never later drop someone else's immutable output. */
   if(i==1||i==2){uint32_t capacity=0;enum fr_status e=fr_bank_local_writable(s->bank,owner,s->bank_epoch,hs[i],&capacity);if(e!=FR_OK)return e;}
   enum fr_status e=check_span(s,owner,hs[i],offsets[i],sizes[i]);if(e!=FR_OK)return e;
  }else if(present(hs[i])||offsets[i])return FR_BAD_REQUEST;
 }
 return FR_OK;
}
static enum fr_status load_bytes(cm_service *s,cm_job *j,fr_handle h,uint32_t off,uint8_t *p,uint32_t n){
 while(n){uint32_t k=n>FR_BLOCK?FR_BLOCK:n;
  enum fr_status e=fr_bank_local_read(s->bank,j->owner,j->bank_epoch,h,off,p,k);if(e!=FR_OK)return e;
  j->read_bytes+=k;p+=k;off+=k;n-=k;
 }return FR_OK;
}
static enum fr_status save_bytes(cm_service *s,cm_job *j,fr_handle h,uint32_t off,const uint8_t *p,uint32_t n){
 while(n){uint32_t k=n>FR_BLOCK?FR_BLOCK:n;
  enum fr_status e=fr_bank_local_write(s->bank,j->owner,j->bank_epoch,h,off,p,k);if(e!=FR_OK)return e;
  j->write_bytes+=k;p+=k;off+=k;n-=k;
 }return FR_OK;
}
static void fail_job(cm_service *s,cm_job *j,enum cm_failure why){
 /* Accepted destination is provisional. Discard it; discard mutable state if
    a quantum may have changed it. Never discard source or coefficient objects. */
 if(present(j->request.destination)){
  (void)fr_bank_local_drop(s->bank,j->owner,j->bank_epoch,j->request.destination);j->flags|=CM_OUTPUT_DROPPED;
 }
 if(j->touched_state&&present(j->request.state)){
  (void)fr_bank_local_drop(s->bank,j->owner,j->bank_epoch,j->request.state);j->flags|=CM_STATE_DROPPED;
 }
 j->failure=why;j->state=why==CM_FAILURE_CANCEL?CM_CANCELLED:CM_FAILED;
 if(why==CM_FAILURE_CANCEL)s->stats.cancelled++;else s->stats.failed++;
 if(why==CM_FAILURE_DEADLINE)s->stats.expired++;
}
static cm_job *ticket(cm_service *s,uint16_t owner,const uint8_t *p){
 uint32_t id=fr_get32(p),gen=fr_get32(p+4);if(!id||id>CM_JOBS)return NULL;
 cm_job *j=&s->jobs[id-1];
 return j->state!=CM_FREE&&j->owner==owner&&j->generation==gen&&j->bank_epoch==s->bank_epoch&&
        j->client_epoch==peer_epoch(s->bank,owner)?j:NULL;
}
static void describe(cm_service *s,cm_job *j,uint8_t *p){
 memset(p,0,CM_POLL_BYTES);fr_put32(p,(uint32_t)(j-s->jobs)+1);fr_put32(p+4,j->generation);
 fr_put16(p+8,(uint16_t)j->state);fr_put16(p+10,(uint16_t)j->failure);fr_put32(p+12,j->progress);
 fr_put32(p+16,j->request.count);fr_put32(p+20,j->result);fr_put32(p+24,j->flags);
 put64(p+32,j->read_bytes);put64(p+40,j->write_bytes);put64(p+48,j->metrics.macs);put64(p+56,j->metrics.scalar_ops);
}
static enum fr_status admission(void *ctx,const fr_frame *f){
 cm_service *s=ctx;sync_epoch(s);
 if(f->type>=CM_CAPS||f->type==FR_STATUS)return FR_OK;
 for(unsigned i=0;i<CM_JOBS;i++)if(active(&s->jobs[i])&&s->jobs[i].owner==f->src)return FR_DENIED;
 return FR_OK;
}
static enum fr_status extension(void *ctx,const fr_frame *f,uint8_t *out,uint16_t *bytes){
 cm_service *s=ctx;sync_epoch(s);const uint8_t *p=f->payload+4;uint16_t n=(uint16_t)(f->len-4);*bytes=0;
 if(f->type==CM_CAPS){
  bool graphics=n==4&&fr_get32(p)==CM_GRAPHICS_SELECTOR;
  bool resident=graphics||(n==4&&fr_get32(p)==CM_RESIDENT_SELECTOR);
  if(n&&!resident)return FR_BAD_REQUEST;
  if(resident)for(unsigned i=0;i<FR_PEERS;i++)if(s->bank->peers[i].id==f->src){s->resident_client_epoch[i]=f->epoch;if(graphics)s->graphics_client_epoch[i]=f->epoch;}
  memset(out,0,CM_CAPS_BYTES);fr_put16(out,graphics?CM_GRAPHICS_VERSION:resident?CM_RESIDENT_VERSION:CM_VERSION);
  fr_put16(out+2,(uint16_t)((s->armed?CM_CAP_ARMED:0)|(!s->bank->io_failed?CM_CAP_STORAGE_HEALTHY:0)));
  fr_put32(out+4,(1u<<(graphics?CM_GRAPHICS_KERNEL_COUNT:resident?CM_RESIDENT_KERNEL_COUNT:CM_KERNEL_COUNT))-1);fr_put16(out+8,CM_JOBS);fr_put16(out+10,CM_CHUNK_SAMPLES);
  fr_put32(out+12,CM_MAX_UNITS);fr_put32(out+16,s->bank_epoch);fr_put16(out+20,s->bank->id);
  fr_put16(out+22,CM_SUBMIT_BYTES);fr_put32(out+24,(uint32_t)sizeof *s);*bytes=CM_CAPS_BYTES;return FR_OK;
 }
 if(f->type==CM_SUBMIT){
  if(!s->armed)return FR_DENIED;
  cm_submission q;if(!cm_submission_decode(&q,p,n))return FR_BAD_REQUEST;
  if(q.kernel>=CM_KERNEL_COUNT&&q.kernel<CM_RESIDENT_KERNEL_COUNT){
   bool admitted=false;
   for(unsigned i=0;i<FR_PEERS;i++)if(s->bank->peers[i].id==f->src&&s->resident_client_epoch[i]==f->epoch)admitted=true;
   if(!admitted)return FR_UNSUPPORTED;
  }
  if(q.kernel>=CM_RESIDENT_KERNEL_COUNT&&q.kernel<CM_GRAPHICS_KERNEL_COUNT){
   bool admitted=false;
   for(unsigned i=0;i<FR_PEERS;i++)if(s->bank->peers[i].id==f->src&&s->graphics_client_epoch[i]==f->epoch)admitted=true;
   if(!admitted)return FR_UNSUPPORTED;
  }
  enum fr_status e=validate(s,f->src,&q);if(e!=FR_OK)return e;
  cm_job *j=NULL;uint32_t used=0;
  for(unsigned i=0;i<CM_JOBS;i++){
   if(s->jobs[i].state!=CM_FREE){used++;if(s->jobs[i].owner==f->src)return FR_NO_SPACE;}
   else if(!j&&s->jobs[i].generation!=UINT32_MAX)j=&s->jobs[i];
  }
  if(!j)return FR_NO_SPACE;
  uint32_t gen=j->generation+1;memset(j,0,sizeof *j);j->generation=gen;j->request=q;
  j->owner=f->src;j->client_epoch=f->epoch;j->bank_epoch=s->bank_epoch;
  j->deadline=s->now+q.deadline_us;j->state=CM_QUEUED;j->result=UINT32_MAX;
  fr_put32(out,(uint32_t)(j-s->jobs)+1);fr_put32(out+4,gen);*bytes=8;s->stats.submitted++;
  if(used+1>s->stats.queue_high_water)s->stats.queue_high_water=used+1;
  return FR_OK;
 }
 if(n!=8)return FR_BAD_REQUEST;
 cm_job *j=ticket(s,f->src,p);if(!j)return FR_BAD_HANDLE;
 if(f->type==CM_CANCEL){if(active(j))fail_job(s,j,CM_FAILURE_CANCEL);}
 else if(f->type==CM_RELEASE){
  if(active(j))return FR_DENIED;
  uint32_t gen=j->generation;memset(j,0,sizeof *j);j->generation=gen;return FR_OK;
 }else if(f->type!=CM_POLL)return FR_UNSUPPORTED;
 describe(s,j,out);*bytes=CM_POLL_BYTES;return FR_OK;
}
bool cm_service_init(cm_service *s,fr_bank *b){
 if(!s||!b||!b->id||!b->epoch)return false;
 memset(s,0,sizeof *s);s->bank=b;s->bank_epoch=b->epoch;
 fr_bank_set_extension(b,s,extension,admission);return true;
}
bool cm_service_arm(cm_service *s,bool arm){
 if(!s||!s->bank)return false;
 sync_epoch(s);if(arm&&s->bank->io_failed)return false;
 if(!arm)for(unsigned i=0;i<CM_JOBS;i++)if(active(&s->jobs[i]))fail_job(s,&s->jobs[i],CM_FAILURE_CANCEL);
 s->armed=arm;return true;
}
uint32_t cm_service_cancel_owner(cm_service *s,uint16_t owner){
 if(!s||!s->bank||!owner)return 0;
 sync_epoch(s);uint32_t count=0;
 for(unsigned i=0;i<CM_JOBS;i++)if(active(&s->jobs[i])&&s->jobs[i].owner==owner){
  fail_job(s,&s->jobs[i],CM_FAILURE_CANCEL);count++;
 }
 return count;
}
bool cm_service_time(cm_service *s,uint64_t now){
 if(!s||now<s->now){if(s)s->stats.bad_clock++;return false;}
 s->now=now;return true;
}
bool cm_service_exchange(cm_service *s,uint16_t ingress,const uint8_t req[FR_SLOT],uint8_t out[FR_SLOT],uint64_t now){
 return cm_service_time(s,now)&&fr_bank_exchange(s->bank,ingress,req,FR_SLOT,out);
}
static int16_t signed16(uint16_t u){return (int16_t)(u<32768u?(int32_t)u:(int32_t)u-65536);}
static void unpack16(int16_t *d,const uint8_t *p,uint32_t n){for(uint32_t i=0;i<n;i++)d[i]=signed16(fr_get16(p+2*i));}
static void pack16(uint8_t *p,const int16_t *d,uint32_t n){for(uint32_t i=0;i<n;i++)fr_put16(p+2*i,(uint16_t)d[i]);}
static enum fr_status prepare(cm_service *s,cm_job *j){
 cm_submission *q=&j->request;enum fr_status e;
 if(q->kernel==CM_FIR_Q15||q->kernel==CM_FIR_DECIMATE){
  bool decimate=q->kernel==CM_FIR_DECIMATE;
  if(decimate)j->result=0;
  e=load_bytes(s,j,q->auxiliary,0,s->bytes,q->param0*2);if(e!=FR_OK)return e;
  unpack16(j->coefficients,s->bytes,q->param0);
  if(ec_fir_q15_init(&j->fir,(uint16_t)q->param0)!=EC_OK)return FR_BAD_REQUEST;
  if(present(q->state)){
   uint32_t length=decimate?CM_DECIMATE_STATE_BYTES:CM_FIR_STATE_BYTES;
   e=load_bytes(s,j,q->state,0,s->bytes,length);if(e!=FR_OK)return e;
   bool blank=true;for(unsigned i=0;i<length;i++)if(s->bytes[i])blank=false;
   if(!blank){
    if(fr_get32(s->bytes)!=(decimate?DECIMATE_MAGIC:FIR_MAGIC)||fr_get16(s->bytes+4)!=q->param0||fr_get16(s->bytes+6)>=q->param0)return FR_BAD_REQUEST;
    j->fir.cursor=fr_get16(s->bytes+6);unpack16(j->fir.history,s->bytes+8,EC_MAX_FIR_TAPS);
    if(decimate){
     if(fr_get16(s->bytes+136)!=q->param1||fr_get16(s->bytes+138)>=q->param1)return FR_BAD_REQUEST;
     j->delay_cursor=fr_get16(s->bytes+138);
    }
   }
  }
 }else if(q->kernel==CM_DELAY_Q15){
  e=load_bytes(s,j,q->state,0,s->bytes,CM_DELAY_HEADER_BYTES);if(e!=FR_OK)return e;
  bool blank=true;for(unsigned i=0;i<CM_DELAY_HEADER_BYTES;i++)if(s->bytes[i])blank=false;
  if(!blank){
   if(fr_get32(s->bytes)!=DELAY_MAGIC||fr_get32(s->bytes+4)!=q->param0||fr_get32(s->bytes+8)>=q->param0||fr_get32(s->bytes+12))return FR_BAD_REQUEST;
   j->delay_cursor=fr_get32(s->bytes+8);
  }
 }
 if(q->kernel==CM_FIELD_OBSERVE||q->kernel==CM_GFX_COMPARE)j->result=0;
 j->prepared=true;return FR_OK;
}
/* A complete job is the publication transaction. The original source is never
 * overwritten; parity selects the working buffer so the final generation is
 * always in destination. The owner's ordinary accesses remain denied while
 * active. A failed job drops provisional destination and any modified scratch. */
static enum fr_status world_quantum(cm_service *s,cm_job *j){
 cm_submission *q=&j->request;
 uint32_t w=q->param0,h=q->param1,area=w*h,step=j->progress/area,row=(j->progress%area)/w;
 uint32_t repeats=q->count/area,unit=q->kernel==CM_CA_WORLD?1u:2u,stride=w+2u;
 bool to_dest=((repeats-step)&1u)!=0;
 fr_handle dst=to_dest?q->destination:q->state;
 fr_handle src=step==0?q->source:(to_dest?q->state:q->destination);
 uint32_t src_off=step==0?q->source_offset:(to_dest?0:q->destination_offset);
 uint32_t dst_off=to_dest?q->destination_offset:0;
 for(unsigned r=0;r<3;r++){
  uint8_t *p=s->bytes+r*stride*unit;int32_t y=(int32_t)row+(int32_t)r-1;
  if(y<0||y>=(int32_t)h){
   if(q->flags==CM_WORLD_ZERO){memset(p,0,stride*unit);continue;}
   if(q->flags==CM_WORLD_PERIODIC)y=y<0?(int32_t)h-1:0;
   else y=y<0?0:(int32_t)h-1;
  }
  enum fr_status e=load_bytes(s,j,src,src_off+(uint32_t)y*w*unit,p+unit,w*unit);
  if(e!=FR_OK)return e;
  if(q->flags==CM_WORLD_ZERO){memset(p,0,unit);memset(p+(w+1)*unit,0,unit);}
  else{
   memcpy(p,p+(q->flags==CM_WORLD_PERIODIC?w:1u)*unit,unit);
   memcpy(p+(w+1)*unit,p+(q->flags==CM_WORLD_PERIODIC?1u:w)*unit,unit);
  }
 }
 uint8_t *out=s->bytes;
 if(unit==1){
  if(ec_ca_step_halo(s->bytes,stride,(uint8_t *)s->field_out,w,w,1,&j->metrics)!=EC_OK)return FR_BAD_REQUEST;
  out=(uint8_t *)s->field_out;
 }else{
  for(uint32_t i=0;i<3*stride;i++)s->field[i]=fr_get16(s->bytes+2*i);
  if(ec_diffusion_u16_halo(s->field,stride,s->field_out,w,w,1,&j->metrics)!=EC_OK)return FR_BAD_REQUEST;
  for(uint32_t i=0;i<w;i++)fr_put16(out+2*i,s->field_out[i]);
 }
 if(!to_dest)j->touched_state=true;
 enum fr_status e=save_bytes(s,j,dst,dst_off+row*w*unit,out,w*unit);
 if(e!=FR_OK)return e;
 if(step+1==repeats){
  for(uint32_t i=0;i<w*unit;i++){
   j->result^=out[i];for(unsigned b=0;b<8;b++)j->result=(j->result>>1)^(UINT32_C(0xedb88320)&(0u-(j->result&1u)));
  }
  j->metrics.scalar_ops+=(uint64_t)w*unit*8u;
 }
 j->progress+=w;return FR_OK;
}
static float get_float(const uint8_t *p){uint32_t bits=fr_get32(p);float v;memcpy(&v,&bits,4);return v;}
static void put_float(uint8_t *p,float v){uint32_t bits;memcpy(&bits,&v,4);fr_put32(p,bits);}
/* 256 complex normalized binary32 samples; immutable caller-supplied window;
 * cumulative mean power per bin, with explicit frame count. One FFT per quantum.
 * Sixteen contiguous band sums are published only after the final input frame. */
static enum fr_status spectrum_quantum(cm_service *s,cm_job *j){
 cm_submission *q=&j->request;enum fr_status e;
 e=load_bytes(s,j,q->source,q->source_offset+j->progress*8u,s->bytes,2048);if(e!=FR_OK)return e;
 for(unsigned i=0;i<256;i++){
  float re=get_float(s->bytes+8*i),im=get_float(s->bytes+8*i+4);
  if(!isfinite(re)||!isfinite(im)||fabsf(re)>1.0f||fabsf(im)>1.0f)return FR_BAD_REQUEST;
  s->fft[i].real=re;s->fft[i].imag=im;
 }
 e=load_bytes(s,j,q->auxiliary,0,s->bytes,1024);if(e!=FR_OK)return e;
 for(unsigned i=0;i<256;i++){
  float w=get_float(s->bytes+4*i);if(!isfinite(w)||w<0.0f||w>1.0f)return FR_BAD_REQUEST;
  s->fft[i].real*=w;s->fft[i].imag*=w;
 }
 if(ec_fft_f32(s->fft,256,0,&j->metrics)!=EC_OK)return FR_BAD_REQUEST;
 e=load_bytes(s,j,q->state,0,s->bytes,CM_SPECTRUM_STATE_BYTES);if(e!=FR_OK)return e;
 uint32_t magic=fr_get32(s->bytes),frames=fr_get32(s->bytes+4);
 if((magic!=SPECTRUM_MAGIC&&(magic!=0||frames!=0))||frames>=CM_SPECTRUM_MAX_ACCUMULATED_FRAMES||(magic==SPECTRUM_MAGIC&&!frames))return FR_BAD_REQUEST;
 float bands[CM_SPECTRUM_BANDS]={0};
 for(unsigned i=0;i<256;i++){
  float old=get_float(s->bytes+8+4*i);
  if(!isfinite(old)||old<0.0f||old>2.001f||(!frames&&old!=0.0f))return FR_BAD_REQUEST;
  float re=s->fft[i].real/256.0f,im=s->fft[i].imag/256.0f;
  float power=re*re+im*im,mean=old+(power-old)/(float)(frames+1u);
  if(!isfinite(mean)||mean<0.0f||mean>2.001f)return FR_BAD_REQUEST;
  put_float(s->bytes+8+4*i,mean);bands[i/16]+=mean;
 }
 fr_put32(s->bytes,SPECTRUM_MAGIC);fr_put32(s->bytes+4,frames+1u);
 j->touched_state=true;
 e=save_bytes(s,j,q->state,0,s->bytes,CM_SPECTRUM_STATE_BYTES);if(e!=FR_OK)return e;
 if(j->progress+256u==q->count){
  for(unsigned i=0;i<CM_SPECTRUM_BANDS;i++)put_float(s->bytes+4*i,bands[i]);
  e=save_bytes(s,j,q->destination,q->destination_offset,s->bytes,CM_SPECTRUM_BANDS*4u);if(e!=FR_OK)return e;
 }
 j->metrics.scalar_ops+=256u*12u;j->progress+=256u;j->result=frames+1u;return FR_OK;
}
static enum fr_status decimate_quantum(cm_service *s,cm_job *j){
 cm_submission *q=&j->request;uint32_t n=q->count-j->progress;
 if(n>CM_CHUNK_SAMPLES)n=CM_CHUNK_SAMPLES;
 enum fr_status e=load_bytes(s,j,q->source,q->source_offset+j->progress*2u,s->bytes,n*2u);if(e!=FR_OK)return e;
 unpack16(s->input,s->bytes,n);
 if(ec_fir_q15_process(&j->fir,j->coefficients,s->input,s->output,n,&j->metrics)!=EC_OK)return FR_BAD_REQUEST;
 uint32_t emitted=0;
 for(uint32_t i=0;i<n;i++){
  if(++j->delay_cursor==q->param1){j->delay_cursor=0;s->output[emitted++]=s->output[i];}
 }
 if(emitted){
  pack16(s->bytes,s->output,emitted);
  e=save_bytes(s,j,q->destination,q->destination_offset+j->result*2u,s->bytes,emitted*2u);if(e!=FR_OK)return e;
 }
 fr_put32(s->bytes,DECIMATE_MAGIC);fr_put16(s->bytes+4,j->fir.taps);fr_put16(s->bytes+6,j->fir.cursor);
 pack16(s->bytes+8,j->fir.history,EC_MAX_FIR_TAPS);
 fr_put16(s->bytes+136,(uint16_t)q->param1);fr_put16(s->bytes+138,(uint16_t)j->delay_cursor);
 j->touched_state=true;
 e=save_bytes(s,j,q->state,0,s->bytes,CM_DECIMATE_STATE_BYTES);if(e!=FR_OK)return e;
 j->progress+=n;j->result+=emitted;j->metrics.scalar_ops+=n;return FR_OK;
}
/* A fixed synthesis graph: phase-accumulating oscillator bank -> feedback
 * delay -> PCM. The entire mutable configuration/ring is one owned state
 * object. A failed partial mutation drops that object; no mutable auxiliary. */
static enum fr_status synth_quantum(cm_service *s,cm_job *j){
 cm_submission *q=&j->request;
 uint32_t header=CM_SYNTH_HEADER_BYTES+CM_SYNTH_VOICE_BYTES*q->param0;
 enum fr_status e=load_bytes(s,j,q->state,0,s->bytes,header);if(e!=FR_OK)return e;
 uint32_t cursor=fr_get32(s->bytes+12);uint16_t feedback=fr_get16(s->bytes+16),wet=fr_get16(s->bytes+18);
 if(fr_get32(s->bytes)!=SYNTH_MAGIC||fr_get16(s->bytes+4)!=q->param0||fr_get16(s->bytes+6)||
    fr_get32(s->bytes+8)!=q->param1||cursor>=q->param1||wet>32768u||fr_get32(s->bytes+20))return FR_BAD_REQUEST;
 ec_oscillator voices[EC_MAX_OSCILLATORS];
 for(uint32_t i=0;i<q->param0;i++){
  uint8_t *p=s->bytes+CM_SYNTH_HEADER_BYTES+i*CM_SYNTH_VOICE_BYTES;
  if(fr_get16(p+10))return FR_BAD_REQUEST;
  voices[i]=(ec_oscillator){fr_get32(p),fr_get32(p+4),signed16(fr_get16(p+8))};
 }
 uint32_t n=q->count-j->progress;
 if(n>CM_CHUNK_SAMPLES)n=CM_CHUNK_SAMPLES;
 if(n>q->param1-cursor)n=q->param1-cursor;
 if(ec_oscillator_bank_q15(voices,q->param0,s->input,n,&j->metrics)!=EC_OK)return FR_BAD_REQUEST;
 e=load_bytes(s,j,q->state,header+2u*cursor,s->bytes,n*2u);if(e!=FR_OK)return e;
 unpack16(s->old,s->bytes,n);
 if(ec_delay_q15_chunk(s->input,s->old,s->update,s->output,n,signed16(feedback),wet,&j->metrics)!=EC_OK)return FR_BAD_REQUEST;
 pack16(s->bytes,s->output,n);
 e=save_bytes(s,j,q->destination,q->destination_offset+j->progress*2u,s->bytes,n*2u);if(e!=FR_OK)return e;
 j->touched_state=true;
 pack16(s->bytes,s->update,n);
 e=save_bytes(s,j,q->state,header+2u*cursor,s->bytes,n*2u);if(e!=FR_OK)return e;
 memset(s->bytes,0,header);
 fr_put32(s->bytes,SYNTH_MAGIC);fr_put16(s->bytes+4,(uint16_t)q->param0);
 fr_put32(s->bytes+8,q->param1);fr_put32(s->bytes+12,(cursor+n)%q->param1);
 fr_put16(s->bytes+16,feedback);fr_put16(s->bytes+18,wet);
 for(uint32_t i=0;i<q->param0;i++){
  uint8_t *p=s->bytes+CM_SYNTH_HEADER_BYTES+i*CM_SYNTH_VOICE_BYTES;
  fr_put32(p,voices[i].phase);fr_put32(p+4,voices[i].increment);fr_put16(p+8,(uint16_t)voices[i].amplitude);
 }
 e=save_bytes(s,j,q->state,0,s->bytes,header);if(e!=FR_OK)return e;
 j->progress+=n;return FR_OK;
}
/* Stream dense rows into a <=32x32 box-filtered luminance field. Output
 * bins partition the input exactly; retain only one aggregate row/job. */
static enum fr_status observe_quantum(cm_service *s,cm_job *j){
 cm_submission *q=&j->request;
 uint32_t w=q->param0,h=q->param1,unit=q->flags?2u:1u,row=j->progress/w;
 uint32_t ow=w>CM_OBSERVE_EDGE?CM_OBSERVE_EDGE:w,oh=h>CM_OBSERVE_EDGE?CM_OBSERVE_EDGE:h;
 uint32_t y=row*oh/h;
 enum fr_status e=load_bytes(s,j,q->source,q->source_offset+row*w*unit,s->bytes,w*unit);if(e!=FR_OK)return e;
 for(uint32_t x=0;x<w;x++){
  uint32_t value=unit==1?(uint32_t)(s->bytes[x]!=0):fr_get16(s->bytes+2*x);
  uint32_t bin=x*ow/w;j->observe_sum[bin]+=value;j->observe_count[bin]++;j->result+=value;
 }
 j->metrics.scalar_ops+=(uint64_t)w*4u;
 if(row+1==h||(row+1)*oh/h!=y){
  for(uint32_t x=0;x<ow;x++){
   uint64_t denominator=(uint64_t)j->observe_count[x]*(unit==1?1u:65535u);
   if(!denominator)return FR_BAD_REQUEST;
   s->bytes[x]=(uint8_t)(((uint64_t)j->observe_sum[x]*255u+denominator/2u)/denominator);
  }
  e=save_bytes(s,j,q->destination,q->destination_offset+y*ow,s->bytes,ow);if(e!=FR_OK)return e;
  memset(j->observe_sum,0,sizeof j->observe_sum);memset(j->observe_count,0,sizeof j->observe_count);
  j->metrics.scalar_ops+=(uint64_t)ow*4u;
 }
 j->progress+=w;return FR_OK;
}
static void graphics_crc(cm_job *j,const uint8_t *p,uint32_t n){
 for(uint32_t i=0;i<n;i++){
  j->result^=p[i];for(unsigned b=0;b<8;b++)j->result=(j->result>>1)^(UINT32_C(0xedb88320)&(0u-(j->result&1u)));
 }
 j->metrics.scalar_ops+=(uint64_t)n*8u;
}
/* Serialized near-memory graphics. All byte buffers use explicit wire order.
 * At most 240 pixels / 512 bytes per quantum. Source and palette stay resident;
 * no encoded command or temporary buffer pointer is retained after the call. */
static enum fr_status graphics_quantum(cm_service *s,cm_job *j){
 cm_submission *q=&j->request;uint32_t n=q->count-j->progress,output_bytes=0;
 uint32_t unit=(q->kernel==CM_GFX_XOR||q->kernel==CM_GFX_COMPARE||q->kernel==CM_GFX_PUBLISH)?1u:2u;
 uint32_t limit=unit==1?512u:CM_GRAPHICS_QUANTUM_PIXELS;
 if(n>limit)n=limit;
 uint8_t *out=s->bytes+1024;enum fr_status e;gxk_status k=GXK_OK;
 switch(q->kernel){
 case CM_GFX_PALETTE_EXPAND:
  e=load_bytes(s,j,q->auxiliary,0,s->bytes,512);if(e!=FR_OK)return e;
  e=load_bytes(s,j,q->source,q->source_offset+j->progress,s->bytes+512,n);if(e!=FR_OK)return e;
  k=gxk_palette_expand(s->bytes+512,s->bytes,out,n);output_bytes=n*2u;break;
 case CM_GFX_BYTESWAP:
  e=load_bytes(s,j,q->source,q->source_offset+j->progress*2u,s->bytes,n*2u);if(e!=FR_OK)return e;
  k=gxk_byteswap16(s->bytes,out,n);output_bytes=n*2u;break;
 case CM_GFX_XOR:
  e=load_bytes(s,j,q->source,q->source_offset+j->progress,s->bytes,n);if(e!=FR_OK)return e;
  e=load_bytes(s,j,q->auxiliary,j->progress,s->bytes+512,n);if(e!=FR_OK)return e;
  k=gxk_xor(s->bytes,s->bytes+512,out,n);output_bytes=n;break;
 case CM_GFX_BLEND:
  e=load_bytes(s,j,q->source,q->source_offset+j->progress*2u,s->bytes,n*2u);if(e!=FR_OK)return e;
  e=load_bytes(s,j,q->auxiliary,j->progress*2u,s->bytes+512,n*2u);if(e!=FR_OK)return e;
  k=gxk_blend565(s->bytes,s->bytes+512,out,n,(uint8_t)q->param0);output_bytes=n*2u;break;
 case CM_GFX_SCALE_NEAREST:{
  uint32_t sw=q->param0&65535u,sh=q->param0>>16,w=q->param1&65535u,h=q->param1>>16;
  uint32_t row=j->progress/w,x=j->progress%w;
  if(n>w-x)n=w-x;
  e=load_bytes(s,j,q->source,q->source_offset+(row*sh/h)*sw*2u,s->bytes,sw*2u);if(e!=FR_OK)return e;
  for(uint32_t i=0;i<n;i++){uint32_t at=(x+i)*sw/w;out[2*i]=s->bytes[2*at];out[2*i+1]=s->bytes[2*at+1];}
  output_bytes=n*2u;break;
 }
 case CM_GFX_COMPARE:{
  uint32_t differences=0;
  e=load_bytes(s,j,q->source,q->source_offset+j->progress,s->bytes,n);if(e!=FR_OK)return e;
  e=load_bytes(s,j,q->auxiliary,j->progress,s->bytes+512,n);if(e!=FR_OK)return e;
  k=gxk_compare(s->bytes,s->bytes+512,n,&differences);j->result+=differences;break;
 }
 case CM_GFX_PUBLISH:
  e=load_bytes(s,j,q->source,j->progress,s->bytes,n);if(e!=FR_OK)return e;
  graphics_crc(j,s->bytes,n);
  if(j->progress+n==q->count){
   if((~j->result)!=q->param0)return FR_BAD_REQUEST;
   e=fr_bank_local_seal(s->bank,j->owner,j->bank_epoch,q->source);if(e!=FR_OK)return e;
  }
  break;
 default:return FR_UNSUPPORTED;
 }
 if(k!=GXK_OK)return FR_BAD_REQUEST;
 if(output_bytes){
  e=save_bytes(s,j,q->destination,q->destination_offset+j->progress*unit,out,output_bytes);if(e!=FR_OK)return e;
  graphics_crc(j,out,output_bytes);
 }
 j->progress+=n;return FR_OK;
}
static enum fr_status quantum(cm_service *s,cm_job *j){
 cm_submission *q=&j->request;uint32_t left=q->count-j->progress;
 uint32_t n=left>FR_BLOCK?FR_BLOCK:left;enum fr_status e;ec_status k;
 if(!j->prepared){e=prepare(s,j);if(e!=FR_OK)return e;}
 switch(q->kernel){
 case CM_GFX_PALETTE_EXPAND:case CM_GFX_BYTESWAP:case CM_GFX_XOR:
 case CM_GFX_BLEND:case CM_GFX_SCALE_NEAREST:case CM_GFX_COMPARE:case CM_GFX_PUBLISH:
  return graphics_quantum(s,j);
 case CM_CA_WORLD:case CM_DIFFUSION_WORLD:return world_quantum(s,j);
 case CM_SPECTRUM256:return spectrum_quantum(s,j);
 case CM_FIR_DECIMATE:return decimate_quantum(s,j);
 case CM_SYNTH_DELAY_Q15:return synth_quantum(s,j);
 case CM_FIELD_OBSERVE:return observe_quantum(s,j);
 case CM_FILL:case CM_COPY:case CM_CRC:
  if(q->kernel==CM_FILL)memset(s->bytes,(int)q->param0,n);
  else {e=load_bytes(s,j,q->source,q->source_offset+j->progress,s->bytes,n);if(e!=FR_OK)return e;}
  if(q->kernel==CM_CRC){
   for(uint32_t i=0;i<n;i++){j->result^=s->bytes[i];
    for(unsigned bit=0;bit<8;bit++)j->result=(j->result>>1)^(UINT32_C(0xedb88320)&(0u-(j->result&1u)));
   }j->metrics.scalar_ops+=(uint64_t)n*8;
  }else {e=save_bytes(s,j,q->destination,q->destination_offset+j->progress,s->bytes,n);if(e!=FR_OK)return e;}
  j->progress+=n;return FR_OK;
 case CM_FIR_Q15:case CM_DELAY_Q15:
  n=left>CM_CHUNK_SAMPLES?CM_CHUNK_SAMPLES:left;
  if(q->kernel==CM_DELAY_Q15&&n>q->param0-j->delay_cursor)n=q->param0-j->delay_cursor;
  e=load_bytes(s,j,q->source,q->source_offset+j->progress*2,s->bytes,n*2);if(e!=FR_OK)return e;
  unpack16(s->input,s->bytes,n);
  if(q->kernel==CM_FIR_Q15)k=ec_fir_q15_process(&j->fir,j->coefficients,s->input,s->output,n,&j->metrics);
  else{
   e=load_bytes(s,j,q->state,CM_DELAY_HEADER_BYTES+j->delay_cursor*2,s->bytes,n*2);if(e!=FR_OK)return e;
   unpack16(s->old,s->bytes,n);
   k=ec_delay_q15_chunk(s->input,s->old,s->update,s->output,n,signed16((uint16_t)(q->param1>>16)),(uint16_t)q->param1,&j->metrics);
  }
  if(k!=EC_OK)return FR_BAD_REQUEST;
  pack16(s->bytes,s->output,n);e=save_bytes(s,j,q->destination,q->destination_offset+j->progress*2,s->bytes,n*2);if(e!=FR_OK)return e;
  if(present(q->state)){
   j->touched_state=true;
   if(q->kernel==CM_FIR_Q15){
    fr_put32(s->bytes,FIR_MAGIC);fr_put16(s->bytes+4,j->fir.taps);fr_put16(s->bytes+6,j->fir.cursor);
    pack16(s->bytes+8,j->fir.history,EC_MAX_FIR_TAPS);e=save_bytes(s,j,q->state,0,s->bytes,CM_FIR_STATE_BYTES);if(e!=FR_OK)return e;
   }else{
    pack16(s->bytes,s->update,n);e=save_bytes(s,j,q->state,CM_DELAY_HEADER_BYTES+j->delay_cursor*2,s->bytes,n*2);if(e!=FR_OK)return e;
    j->delay_cursor=(j->delay_cursor+n)%q->param0;fr_put32(s->bytes,DELAY_MAGIC);fr_put32(s->bytes+4,q->param0);
    fr_put32(s->bytes+8,j->delay_cursor);fr_put32(s->bytes+12,0);e=save_bytes(s,j,q->state,0,s->bytes,CM_DELAY_HEADER_BYTES);if(e!=FR_OK)return e;
   }
  }
  j->progress+=n;return FR_OK;
 case CM_CA_STEP:case CM_DIFFUSION:{
  uint32_t width=q->param0,row=j->progress/width,stride=width+2,unit=q->kernel==CM_CA_STEP?1u:2u;
  e=load_bytes(s,j,q->source,q->source_offset+row*stride*unit,s->bytes,3*stride*unit);if(e!=FR_OK)return e;
  if(unit==1){
   k=ec_ca_step_halo(s->bytes,stride,(uint8_t *)s->field_out,width,width,1,&j->metrics);if(k!=EC_OK)return FR_BAD_REQUEST;
   e=save_bytes(s,j,q->destination,q->destination_offset+j->progress,(uint8_t *)s->field_out,width);
  }else{
   for(uint32_t i=0;i<3*stride;i++)s->field[i]=fr_get16(s->bytes+2*i);
   k=ec_diffusion_u16_halo(s->field,stride,s->field_out,width,width,1,&j->metrics);if(k!=EC_OK)return FR_BAD_REQUEST;
   for(uint32_t i=0;i<width;i++)fr_put16(s->bytes+2*i,s->field_out[i]);
   e=save_bytes(s,j,q->destination,q->destination_offset+j->progress*2,s->bytes,width*2);
  }
  if(e!=FR_OK)return e;
  j->progress+=width;return FR_OK;
 }
 case CM_FFT:
  e=load_bytes(s,j,q->source,q->source_offset,s->bytes,q->count*8);if(e!=FR_OK)return e;
  for(uint32_t i=0;i<q->count;i++){
   uint32_t re=fr_get32(s->bytes+i*8),im=fr_get32(s->bytes+i*8+4);
   memcpy(&s->fft[i].real,&re,4);memcpy(&s->fft[i].imag,&im,4);
  }
  if(ec_fft_f32(s->fft,q->count,(int)q->param1,&j->metrics)!=EC_OK)return FR_BAD_REQUEST;
  for(uint32_t i=0;i<q->count;i++){
   uint32_t re,im;memcpy(&re,&s->fft[i].real,4);memcpy(&im,&s->fft[i].imag,4);
   fr_put32(s->bytes+i*8,re);fr_put32(s->bytes+i*8+4,im);
  }
  e=save_bytes(s,j,q->destination,q->destination_offset,s->bytes,q->count*8);if(e!=FR_OK)return e;
  j->progress=q->count;return FR_OK;
 default:return FR_UNSUPPORTED;
 }
}
bool cm_service_step(cm_service *s,uint64_t now){
 if(!cm_service_time(s,now))return false;
 sync_epoch(s);
 for(unsigned k=0;k<CM_JOBS;k++){
  unsigned index=(s->cursor+k)%CM_JOBS;cm_job *j=&s->jobs[index];if(!active(j))continue;
  s->cursor=(uint8_t)((index+1)%CM_JOBS);s->stats.steps++;
  if(j->client_epoch!=peer_epoch(s->bank,j->owner)){fail_job(s,j,CM_FAILURE_CLIENT_RESET);return true;}
  if(s->bank->io_failed){fail_job(s,j,CM_FAILURE_STORAGE);return true;}
  if(now>=j->deadline){fail_job(s,j,CM_FAILURE_DEADLINE);return true;}
  if(!s->armed){fail_job(s,j,CM_FAILURE_CANCEL);return true;}
  j->state=CM_RUNNING;enum fr_status e=quantum(s,j);
  if(e!=FR_OK){fail_job(s,j,e==FR_IO_ERROR?CM_FAILURE_STORAGE:CM_FAILURE_KERNEL);return true;}
  if(j->progress==j->request.count){
   if(j->request.kernel==CM_CRC||j->request.kernel==CM_CA_WORLD||j->request.kernel==CM_DIFFUSION_WORLD||
      (j->request.kernel>=CM_GFX_PALETTE_EXPAND&&j->request.kernel<=CM_GFX_SCALE_NEAREST)||j->request.kernel==CM_GFX_PUBLISH)j->result=~j->result;
   else if(j->request.kernel!=CM_SPECTRUM256&&j->request.kernel!=CM_FIR_DECIMATE&&j->request.kernel!=CM_FIELD_OBSERVE&&j->request.kernel!=CM_GFX_COMPARE)j->result=0;
   j->state=CM_DONE;j->flags=CM_OUTPUT_VALID;s->stats.completed++;
  }
  return true;
 }return false;
}
bool cm_client_accept(fr_client *c,const uint8_t *r,size_t n,fr_frame *f){
 fr_frame q;if(!c||!c->pending||!fr_decode(c->request,FR_SLOT,&q))return false;
 if(q.type<CM_CAPS||q.type>CM_RELEASE)return fr_client_accept(c,r,n,f);
 if(!fr_decode(r,n,f)||f->type!=FR_REPLY||f->src!=c->bank||f->dst!=c->id||
    f->epoch!=c->bank_epoch||f->seq!=c->next||f->ack!=c->next||f->job!=q.job||f->credit!=1||
    f->len<4||fr_get16(f->payload+2)||fr_get16(f->payload)>FR_IO_ERROR)return false;
 uint16_t expected=4;
 if(fr_get16(f->payload)==FR_OK){
  switch(q.type){
  case CM_CAPS:expected=4+CM_CAPS_BYTES;break;
  case CM_SUBMIT:expected=12;break;
  case CM_POLL:case CM_CANCEL:expected=4+CM_POLL_BYTES;break;
  case CM_RELEASE:break;
  default:return false;
  }
 }
 if(f->len!=expected)return false;
 if(expected==4+CM_CAPS_BYTES){
  bool graphics=q.len==8&&fr_get32(q.payload+4)==CM_GRAPHICS_SELECTOR;
  bool resident=graphics||(q.len==8&&fr_get32(q.payload+4)==CM_RESIDENT_SELECTOR);
  if(fr_get16(f->payload+4)!=(graphics?CM_GRAPHICS_VERSION:resident?CM_RESIDENT_VERSION:CM_VERSION)||fr_get16(f->payload+6)>3||
     fr_get32(f->payload+8)!=((1u<<(graphics?CM_GRAPHICS_KERNEL_COUNT:resident?CM_RESIDENT_KERNEL_COUNT:CM_KERNEL_COUNT))-1)||fr_get16(f->payload+12)!=CM_JOBS||
     fr_get16(f->payload+14)!=CM_CHUNK_SAMPLES||fr_get32(f->payload+16)!=CM_MAX_UNITS||
     fr_get32(f->payload+20)!=c->bank_epoch||fr_get16(f->payload+24)!=c->bank||
     fr_get16(f->payload+26)!=CM_SUBMIT_BYTES||fr_get32(f->payload+32))return false;
 }else if(expected==12){
  if(!fr_get32(f->payload+4)||fr_get32(f->payload+4)>CM_JOBS||!fr_get32(f->payload+8))return false;
 }else if(expected==4+CM_POLL_BYTES){
  if(q.len!=12||memcmp(f->payload+4,q.payload+4,8)||fr_get16(f->payload+12)<CM_QUEUED||
     fr_get16(f->payload+12)>CM_FAILED||fr_get16(f->payload+14)>CM_FAILURE_KERNEL||
     fr_get32(f->payload+16)>fr_get32(f->payload+20)||fr_get32(f->payload+28)>7||fr_get32(f->payload+32))return false;
 }
 c->pending=false;if(c->next==UINT32_MAX)c->exhausted=true;else c->next++;
 return true;
}
