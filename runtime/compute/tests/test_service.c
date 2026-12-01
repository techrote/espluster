#include "cm_service.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
#define CAP (256u*1024u)
static fr_bank banks[2];static cm_service machines[2];static fr_client clients[4];
static uint8_t memory[2][CAP],reply[FR_SLOT];static uint64_t now=1,wire_slots;
static uint32_t app_job=1;static fr_frame response;
static unsigned bank_for(unsigned c){return c/2;}
static uint16_t rpc(unsigned c,uint8_t kind,const uint8_t *body,size_t n){
 fr_client *cl=&clients[c];CHECK(fr_client_begin(cl,kind,body,n,app_job++));
 CHECK(cm_service_exchange(&machines[bank_for(c)],cl->id,cl->request,reply,++now));wire_slots+=2;
 CHECK(cm_client_accept(cl,reply,FR_SLOT,&response));return fr_get16(response.payload);
}
static fr_handle alloc(unsigned c,uint32_t bytes){
 uint8_t p[8];fr_put32(p,bytes);fr_put32(p+4,256);CHECK(rpc(c,FR_ALLOC,p,8)==FR_OK);
 fr_handle h={fr_get32(response.payload+4),fr_get32(response.payload+8)};return h;
}
static void range_body(uint8_t p[16],fr_handle h,uint32_t off,uint32_t n){
 fr_put32(p,h.id);fr_put32(p+4,h.generation);fr_put32(p+8,off);fr_put32(p+12,n);
}
static void write_object(unsigned c,fr_handle h,uint32_t off,const uint8_t *data,uint32_t n){
 while(n){uint8_t p[16+FR_BLOCK];uint32_t k=n>FR_BLOCK?FR_BLOCK:n;
  range_body(p,h,off,k);memcpy(p+16,data,k);CHECK(rpc(c,FR_WRITE,p,16+k)==FR_OK);off+=k;data+=k;n-=k;
 }
}
static void read_object(unsigned c,fr_handle h,uint32_t off,uint8_t *data,uint32_t n){
 while(n){uint8_t p[16];uint32_t k=n>FR_BLOCK?FR_BLOCK:n;range_body(p,h,off,k);
  CHECK(rpc(c,FR_READ,p,16)==FR_OK);memcpy(data,response.payload+4,k);off+=k;data+=k;n-=k;
 }
}
static cm_ticket submit(unsigned c,cm_submission q){
 uint8_t p[CM_SUBMIT_BYTES];if(!q.deadline_us)q.deadline_us=CM_MAX_DEADLINE_US;
 cm_submission_encode(p,&q);CHECK(rpc(c,CM_SUBMIT,p,sizeof p)==FR_OK);
 cm_ticket t={fr_get32(response.payload+4),fr_get32(response.payload+8)};return t;
}
static void ticket_bytes(uint8_t p[8],cm_ticket t){fr_put32(p,t.id);fr_put32(p+4,t.generation);}
static uint16_t job_rpc(unsigned c,uint8_t kind,cm_ticket t){uint8_t p[8];ticket_bytes(p,t);return rpc(c,kind,p,8);}
static void finish(unsigned c,cm_ticket t){
 cm_service *s=&machines[bank_for(c)];unsigned guard=0;
 while(s->jobs[t.id-1].state==CM_QUEUED||s->jobs[t.id-1].state==CM_RUNNING){CHECK(++guard<100000);CHECK(cm_service_step(s,++now));}
 CHECK(job_rpc(c,CM_POLL,t)==FR_OK);CHECK(fr_get16(response.payload+12)==CM_DONE);
 CHECK(fr_get32(response.payload+28)==CM_OUTPUT_VALID);
}
static void release_job(unsigned c,cm_ticket t){CHECK(job_rpc(c,CM_RELEASE,t)==FR_OK);}
static void initialize(void){
 memset(memory,0xa5,sizeof memory);
 for(unsigned b=0;b<2;b++){CHECK(fr_bank_init(&banks[b],(uint16_t)(101+b),10+b,memory[b],CAP));CHECK(cm_service_init(&machines[b],&banks[b]));}
 for(unsigned c=0;c<4;c++){unsigned b=bank_for(c);CHECK(fr_bank_bind(&banks[b],(uint16_t)(c+1),100+c));
  CHECK(fr_client_init(&clients[c],(uint16_t)(c+1),banks[b].id,100+c,banks[b].epoch));
 }
 for(unsigned c=0;c<4;c++){CHECK(rpc(c,CM_CAPS,NULL,0)==FR_OK);CHECK(fr_get16(response.payload+6)==CM_CAP_STORAGE_HEALTHY);}
 for(unsigned b=0;b<2;b++)CHECK(cm_service_arm(&machines[b],true));
}
static void resident_crc_and_replay(void){
 uint8_t bytes[4096],back[4096];for(unsigned i=0;i<sizeof bytes;i++)bytes[i]=(uint8_t)(i*73u+19u);
 fr_handle source=alloc(0,sizeof bytes);write_object(0,source,0,bytes,sizeof bytes);
 uint32_t expected=fr_crc32(bytes,sizeof bytes);uint64_t slots=wire_slots;
 for(unsigned pass=0;pass<8;pass++){
  cm_submission q={.kernel=CM_CRC,.source=source,.count=sizeof bytes,.deadline_us=100000};
  uint8_t p[CM_SUBMIT_BYTES],duplicate[FR_SLOT],first[FR_SLOT];cm_submission_encode(p,&q);
  CHECK(fr_client_begin(&clients[0],CM_SUBMIT,p,sizeof p,app_job++));memcpy(duplicate,clients[0].request,FR_SLOT);
  CHECK(cm_service_exchange(&machines[0],1,duplicate,reply,++now));memcpy(first,reply,FR_SLOT);wire_slots+=2;
  CHECK(cm_client_accept(&clients[0],reply,FR_SLOT,&response));cm_ticket t={fr_get32(response.payload+4),fr_get32(response.payload+8)};
  uint64_t submitted=machines[0].stats.submitted;CHECK(cm_service_exchange(&machines[0],1,duplicate,reply,++now));wire_slots+=2;
  CHECK(memcmp(reply,first,FR_SLOT)==0);CHECK(machines[0].stats.submitted==submitted);
  duplicate[FR_HEADER+7]^=1;CHECK(!cm_service_exchange(&machines[0],1,duplicate,reply,++now));
  finish(0,t);CHECK(fr_get32(response.payload+24)==expected);release_job(0,t);
 }
 read_object(0,source,0,back,sizeof back);CHECK(memcmp(bytes,back,sizeof bytes)==0);
 printf("resident_crc: repeated=8 dataset_bytes=4096 result=%08x added_rpc_clock_slots=%llu\n",expected,(unsigned long long)(wire_slots-slots));
}
static void kernels(void){
 uint8_t input[2048],output[2048];for(unsigned i=0;i<sizeof input;i++)input[i]=(uint8_t)(i*7u);
 fr_handle a=alloc(1,sizeof input),b=alloc(1,sizeof input);write_object(1,a,0,input,sizeof input);
 cm_ticket t=submit(1,(cm_submission){.kernel=CM_COPY,.source=a,.destination=b,.count=sizeof input});finish(1,t);release_job(1,t);
 read_object(1,b,0,output,sizeof output);CHECK(memcmp(input,output,sizeof input)==0);
 t=submit(1,(cm_submission){.kernel=CM_FILL,.destination=b,.count=sizeof input,.param0=23});finish(1,t);release_job(1,t);
 read_object(1,b,0,output,sizeof output);for(unsigned i=0;i<sizeof output;i++)CHECK(output[i]==23);
 fr_handle coeff=alloc(1,4),state=alloc(1,CM_FIR_STATE_BYTES);uint8_t co[4]={0,64,0,64};write_object(1,coeff,0,co,4);
 for(unsigned i=0;i<1024;i++)fr_put16(input+2*i,(uint16_t)(i*4));
 write_object(1,a,0,input,sizeof input);
 for(unsigned part=0;part<2;part++){
  t=submit(1,(cm_submission){.kernel=CM_FIR_Q15,.source=a,.destination=b,.state=state,.auxiliary=coeff,
   .source_offset=part*1024,.destination_offset=part*1024,.count=512,.param0=2});finish(1,t);release_job(1,t);
 }
 read_object(1,b,0,output,sizeof output);
 for(unsigned i=0;i<1024;i++)CHECK(fr_get16(output+2*i)==(i?i*4-2:0));
 fr_handle delay=alloc(1,CM_DELAY_HEADER_BYTES+514);
 for(unsigned part=0;part<2;part++){
  t=submit(1,(cm_submission){.kernel=CM_DELAY_Q15,.source=a,.destination=b,.state=delay,
   .source_offset=part*1024,.destination_offset=part*1024,.count=512,.param0=257,.param1=32768});finish(1,t);release_job(1,t);
 }
 read_object(1,b,0,output,sizeof output);
 for(unsigned i=0;i<1024;i++)CHECK(fr_get16(output+2*i)==(i<257?0:(i-257)*4));
 cm_submission bad={.kernel=CM_COPY,.source=a,.destination=a,.count=16,.deadline_us=1000};uint8_t p[64];cm_submission_encode(p,&bad);
 CHECK(rpc(1,CM_SUBMIT,p,64)==FR_BAD_REQUEST);
}
static void fields_fft(void){
 enum{W=16,H=12,S=W+2};uint8_t source[S*(H+2)],result[W*H],expected[W*H];
 memset(source,0,sizeof source);source[5*S+5]=source[5*S+6]=source[5*S+7]=1;
 CHECK(ec_ca_step_halo(source,S,expected,W,W,H,NULL)==EC_OK);
 fr_handle a=alloc(2,sizeof source),b=alloc(2,sizeof result);write_object(2,a,0,source,sizeof source);
 cm_ticket t=submit(2,(cm_submission){.kernel=CM_CA_STEP,.source=a,.destination=b,.count=W*H,.param0=W,.param1=H});
 finish(2,t);release_job(2,t);read_object(2,b,0,result,sizeof result);CHECK(memcmp(result,expected,sizeof result)==0);
 uint16_t field[S*(H+2)],diff[W*H];uint8_t encoded[sizeof field],got[sizeof diff];
 for(unsigned i=0;i<S*(H+2);i++){field[i]=(uint16_t)(i*137u);fr_put16(encoded+2*i,field[i]);}
 CHECK(ec_diffusion_u16_halo(field,S,diff,W,W,H,NULL)==EC_OK);
 a=alloc(2,sizeof encoded);b=alloc(2,sizeof got);write_object(2,a,0,encoded,sizeof encoded);
 t=submit(2,(cm_submission){.kernel=CM_DIFFUSION,.source=a,.destination=b,.count=W*H,.param0=W,.param1=H});
 finish(2,t);release_job(2,t);read_object(2,b,0,got,sizeof got);
 for(unsigned i=0;i<W*H;i++)CHECK(fr_get16(got+2*i)==diff[i]);
 uint8_t fft_in[128*8]={0},fft_out[128*8];float one=1;uint32_t bits;memcpy(&bits,&one,4);fr_put32(fft_in,bits);
 a=alloc(3,sizeof fft_in);b=alloc(3,sizeof fft_out);write_object(3,a,0,fft_in,sizeof fft_in);
 t=submit(3,(cm_submission){.kernel=CM_FFT,.source=a,.destination=b,.count=128});finish(3,t);release_job(3,t);
 read_object(3,b,0,fft_out,sizeof fft_out);
 for(unsigned i=0;i<128;i++){uint32_t rb=fr_get32(fft_out+8*i),ib=fr_get32(fft_out+8*i+4);float re,im;
  memcpy(&re,&rb,4);memcpy(&im,&ib,4);CHECK(fabsf(re-1)<1e-6f);CHECK(fabsf(im)<1e-6f);
 }
}
static void schedules_and_faults(void){
 fr_handle outputs[4];cm_ticket jobs[4];uint8_t p[16],bytes[64];
 for(unsigned c=0;c<4;c++){outputs[c]=alloc(c,16384);jobs[c]=submit(c,(cm_submission){.kernel=CM_FILL,.destination=outputs[c],.count=16384,.param0=c+40});}
 fr_put32(p,outputs[0].id);fr_put32(p+4,outputs[0].generation);CHECK(rpc(0,FR_FREE,p,8)==FR_DENIED);
 for(unsigned b=0;b<2;b++){CHECK(cm_service_step(&machines[b],++now));CHECK(cm_service_step(&machines[b],++now));}
 for(unsigned c=0;c<4;c++)CHECK(machines[bank_for(c)].jobs[jobs[c].id-1].progress==FR_BLOCK);
 CHECK(job_rpc(0,CM_CANCEL,jobs[0])==FR_OK);CHECK(fr_get16(response.payload+12)==CM_CANCELLED);
 CHECK(fr_get32(response.payload+28)&CM_OUTPUT_DROPPED);release_job(0,jobs[0]);
 range_body(p,outputs[0],0,64);CHECK(rpc(0,FR_READ,p,16)==FR_BAD_HANDLE);
 for(unsigned c=1;c<4;c++){finish(c,jobs[c]);release_job(c,jobs[c]);read_object(c,outputs[c],0,bytes,sizeof bytes);
  for(unsigned i=0;i<sizeof bytes;i++)CHECK(bytes[i]==c+40);
 }
 CHECK(!cm_service_step(&machines[0],machines[0].now-1));CHECK(machines[0].stats.bad_clock==1);
 fr_handle dest=alloc(0,512);cm_ticket t=submit(0,(cm_submission){.kernel=CM_FILL,.destination=dest,.count=512,.deadline_us=1});
 CHECK(cm_service_step(&machines[0],now+2));now+=2;CHECK(job_rpc(0,CM_POLL,t)==FR_OK);
 CHECK(fr_get16(response.payload+14)==CM_FAILURE_DEADLINE);release_job(0,t);
 dest=alloc(0,4096);t=submit(0,(cm_submission){.kernel=CM_FILL,.destination=dest,.count=4096});
 fr_handle other=alloc(2,4096);cm_ticket u=submit(2,(cm_submission){.kernel=CM_FILL,.destination=other,.count=4096,.param0=91});
 CHECK(fr_bank_reset(&banks[0],banks[0].epoch+1));CHECK(!cm_service_step(&machines[0],++now));CHECK(!machines[0].armed);
 for(unsigned c=0;c<2;c++)CHECK(fr_client_init(&clients[c],(uint16_t)(c+1),banks[0].id,100+c,banks[0].epoch));
 CHECK(job_rpc(0,CM_POLL,t)==FR_BAD_HANDLE);CHECK(cm_service_arm(&machines[0],true));finish(2,u);release_job(2,u);
 read_object(2,other,0,bytes,64);for(unsigned i=0;i<64;i++)CHECK(bytes[i]==91);
 dest=alloc(0,2048);t=submit(0,(cm_submission){.kernel=CM_FILL,.destination=dest,.count=2048});
 CHECK(fr_bank_bind(&banks[0],1,200));CHECK(fr_client_init(&clients[0],1,banks[0].id,200,banks[0].epoch));
 CHECK(rpc(0,CM_CAPS,NULL,0)==FR_OK);dest=alloc(0,2048);
 t=submit(0,(cm_submission){.kernel=CM_FILL,.destination=dest,.count=2048,.param0=7});finish(0,t);release_job(0,t);
}
static void owner_fault_containment(void){
 initialize();
 fr_handle source=alloc(0,2048),destination=alloc(0,2048),state=alloc(0,CM_DELAY_HEADER_BYTES+514);
 fr_handle same_bank=alloc(1,2048),other_bank=alloc(2,2048);
 cm_ticket a=submit(0,(cm_submission){.kernel=CM_DELAY_Q15,.source=source,
  .destination=destination,.state=state,.count=1024,.param0=257,.param1=32768});
 cm_ticket b=submit(1,(cm_submission){.kernel=CM_FILL,.destination=same_bank,.count=2048,.param0=37});
 cm_ticket c=submit(2,(cm_submission){.kernel=CM_FILL,.destination=other_bank,.count=2048,.param0=53});
 CHECK(cm_service_step(&machines[0],++now));CHECK(machines[0].jobs[a.id-1].touched_state);
 CHECK(cm_service_cancel_owner(&machines[0],clients[0].id)==1);
 CHECK(cm_service_cancel_owner(&machines[0],clients[0].id)==0);
 CHECK(machines[0].armed);CHECK(machines[0].stats.cancelled==1);
 uint32_t size=0;
 CHECK(fr_bank_local_info(&banks[0],clients[0].id,banks[0].epoch,source,&size)==FR_OK);
 CHECK(fr_bank_local_info(&banks[0],clients[0].id,banks[0].epoch,destination,&size)==FR_BAD_HANDLE);
 CHECK(fr_bank_local_info(&banks[0],clients[0].id,banks[0].epoch,state,&size)==FR_BAD_HANDLE);
 CHECK(job_rpc(0,CM_POLL,a)==FR_OK);CHECK(fr_get16(response.payload+12)==CM_CANCELLED);
 release_job(0,a);finish(1,b);release_job(1,b);finish(2,c);release_job(2,c);
 uint8_t bytes[16];read_object(1,same_bank,0,bytes,sizeof bytes);
 for(unsigned i=0;i<sizeof bytes;i++)CHECK(bytes[i]==37);
 read_object(2,other_bank,0,bytes,sizeof bytes);
 for(unsigned i=0;i<sizeof bytes;i++)CHECK(bytes[i]==53);
}
int main(void){
 initialize();resident_crc_and_replay();kernels();fields_fft();schedules_and_faults();
 owner_fault_containment();
 printf("compute service PASS: %u checks; two banks/four clients; modeled_rpc_clock_slots=%llu\n",checks,(unsigned long long)wire_slots);
 return 0;
}
