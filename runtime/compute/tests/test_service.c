#include "cm_service.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
#define CAP (512u*1024u)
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
static void free_object(unsigned c,fr_handle h){
 uint8_t p[8];fr_put32(p,h.id);fr_put32(p+4,h.generation);CHECK(rpc(c,FR_FREE,p,8)==FR_OK);
}
static unsigned world_get(const uint16_t *v,int x,int y,int w,int h,unsigned boundary){
 if(x<0||x>=w||y<0||y>=h){
  if(boundary==CM_WORLD_ZERO)return 0;
  if(boundary==CM_WORLD_PERIODIC){x=(x+w)%w;y=(y+h)%h;}
  else{x=x<0?0:(x>=w?w-1:x);y=y<0?0:(y>=h?h-1:y);}
 }
 return v[y*w+x];
}
static uint16_t reference_a[256*256],reference_b[256*256];
static uint8_t world_in[2*256*256],world_out[2*256*256];
static void world_case(unsigned w,unsigned h,unsigned steps,unsigned boundary,bool diff){
 unsigned area=w*h,unit=diff?2u:1u;
 for(unsigned i=0;i<area;i++){
  unsigned v=(i*73u+i/7u+13u)%65536u;
  reference_a[i]=(uint16_t)(diff?v:(v%5u==0));
  if(diff)fr_put16(world_in+2*i,reference_a[i]);else world_in[i]=(uint8_t)reference_a[i];
 }
 uint16_t *a=reference_a,*b=reference_b;
 for(unsigned step=0;step<steps;step++){
  for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){
   unsigned n=0;int dx=(int)x,dy=(int)y;
   if(diff){
    int center=(int)a[y*w+x];
    int lap=(int)world_get(a,dx-1,dy,(int)w,(int)h,boundary)+(int)world_get(a,dx+1,dy,(int)w,(int)h,boundary)
      +(int)world_get(a,dx,dy-1,(int)w,(int)h,boundary)+(int)world_get(a,dx,dy+1,(int)w,(int)h,boundary)-4*center;
    b[y*w+x]=(uint16_t)(center+lap/8);
   }else{
    for(int j=-1;j<=1;j++)for(int i=-1;i<=1;i++)if(i||j)n+=world_get(a,dx+i,dy+j,(int)w,(int)h,boundary)!=0;
    b[y*w+x]=(uint16_t)(n==3||(n==2&&a[y*w+x]!=0));
   }
  }
  uint16_t *tmp=a;a=b;b=tmp;
 }
 fr_handle src=alloc(0,area*unit),dst=alloc(0,area*unit),scratch=alloc(0,area*unit);
 write_object(0,src,0,world_in,area*unit);
 cm_submission q={.kernel=(uint16_t)(diff?CM_DIFFUSION_WORLD:CM_CA_WORLD),.flags=(uint16_t)boundary,.source=src,.destination=dst,.state=scratch,.count=area*steps,.param0=w,.param1=h};
 cm_ticket ticket=submit(0,q);finish(0,ticket);
 uint32_t crc=fr_get32(response.payload+24);release_job(0,ticket);
 read_object(0,dst,0,world_out,area*unit);
 CHECK(crc==fr_crc32(world_out,area*unit));
 for(unsigned i=0;i<area;i++)CHECK((diff?fr_get16(world_out+2*i):world_out[i])==a[i]);
 read_object(0,src,0,world_out,area*unit);CHECK(memcmp(world_in,world_out,area*unit)==0);
 free_object(0,src);free_object(0,dst);free_object(0,scratch);
}
static void resident_worlds(void){
 initialize();uint8_t selector[4],request[CM_SUBMIT_BYTES];fr_put32(selector,CM_RESIDENT_SELECTOR);
 cm_submission unnegotiated={.kernel=CM_CA_WORLD,.count=1,.param0=1,.param1=1,.deadline_us=1000};
 cm_submission_encode(request,&unnegotiated);
 CHECK(rpc(0,CM_SUBMIT,request,sizeof request)==FR_UNSUPPORTED);
 CHECK(rpc(0,CM_CAPS,selector,4)==FR_OK);CHECK(fr_get16(response.payload+4)==CM_RESIDENT_VERSION);
 CHECK(fr_get32(response.payload+8)==0x3fffu);CHECK(rpc(0,CM_CAPS,NULL,0)==FR_OK);CHECK(fr_get32(response.payload+8)==0xffu);
 for(unsigned boundary=0;boundary<3;boundary++){
  world_case(1,1,3,boundary,false);world_case(1,7,2,boundary,true);
  world_case(17,13,4,boundary,false);world_case(13,19,3,boundary,true);
 }
 world_case(64,64,8,CM_WORLD_PERIODIC,true);world_case(128,128,5,CM_WORLD_CLAMP,true);
 world_case(256,256,3,CM_WORLD_PERIODIC,false);world_case(256,256,2,CM_WORLD_ZERO,true);
 fr_handle a=alloc(0,128),b=alloc(0,128),c=alloc(0,128);
 cm_submission q={.kernel=CM_CA_WORLD,.source=a,.destination=b,.state=c,.count=256,.param0=16,.param1=8};
 cm_ticket job=submit(0,q);CHECK(cm_service_step(&machines[0],++now));
 CHECK(job_rpc(0,CM_CANCEL,job)==FR_OK);CHECK(fr_get32(response.payload+28)==(CM_OUTPUT_DROPPED|CM_STATE_DROPPED));
 release_job(0,job);uint32_t bytes=0;
 CHECK(fr_bank_local_info(&banks[0],clients[0].id,banks[0].epoch,a,&bytes)==FR_OK);
 CHECK(fr_bank_local_info(&banks[0],clients[0].id,banks[0].epoch,b,&bytes)==FR_BAD_HANDLE);
 CHECK(fr_bank_local_info(&banks[0],clients[0].id,banks[0].epoch,c,&bytes)==FR_BAD_HANDLE);
}
static void put_f32(uint8_t *p,float v){uint32_t n;memcpy(&n,&v,4);fr_put32(p,n);}
static float get_f32(const uint8_t *p){uint32_t n=fr_get32(p);float v;memcpy(&v,&n,4);return v;}
static void resident_spectrum(void){
 initialize();uint8_t selector[4];fr_put32(selector,CM_RESIDENT_SELECTOR);CHECK(rpc(0,CM_CAPS,selector,4)==FR_OK);uint8_t input[2048],window[1024],out[CM_SPECTRUM_STATE_BYTES];
 fr_handle a=alloc(0,sizeof input),b=alloc(0,64),c=alloc(0,CM_SPECTRUM_STATE_BYTES),d=alloc(0,sizeof window);
 double expected[256]={0};
 for(unsigned i=0;i<256;i++)put_f32(window+4*i,(float)(0.5-0.5*cos(6.283185307179586*(double)i/256.0)));
 write_object(0,d,0,window,sizeof window);
 for(unsigned frame=0;frame<4;frame++){
  for(unsigned i=0;i<256;i++){
   double angle=6.283185307179586*(double)i*(frame==0?0.0:17.25+frame*32.0)/256.0;
   put_f32(input+8*i,frame==0?(i==0?1.0f:0.0f):(float)(0.5*cos(angle)));
   put_f32(input+8*i+4,frame==0?0.0f:(float)(0.5*sin(angle)));
  }
  for(unsigned bin=0;bin<256;bin++){
   double re=0,im=0;
   for(unsigned i=0;i<256;i++){
    double angle=-6.283185307179586*(double)bin*(double)i/256.0;
    double r=get_f32(input+8*i)*get_f32(window+4*i),q=get_f32(input+8*i+4)*get_f32(window+4*i);
    re+=r*cos(angle)-q*sin(angle);im+=r*sin(angle)+q*cos(angle);
   }
   expected[bin]+=(re*re+im*im)/(256.0*256.0);
  }
  write_object(0,a,0,input,sizeof input);
  cm_ticket ticket=submit(0,(cm_submission){.kernel=CM_SPECTRUM256,.source=a,.destination=b,.state=c,.auxiliary=d,.count=256});
  finish(0,ticket);CHECK(fr_get32(response.payload+24)==frame+1);release_job(0,ticket);
  read_object(0,c,0,out,sizeof out);CHECK(fr_get32(out+4)==frame+1);
  for(unsigned bin=0;bin<256;bin++)CHECK(fabs((double)get_f32(out+8+4*bin)-expected[bin]/(frame+1))<3e-6);
  read_object(0,b,0,out,64);
  for(unsigned band=0;band<16;band++){
   double sum=0;for(unsigned k=0;k<16;k++)sum+=expected[band*16+k]/(frame+1);
   CHECK(fabs((double)get_f32(out+4*band)-sum)<1e-5);
  }
 }
}
static void resident_decimation(void){
 initialize();uint8_t selector[4];fr_put32(selector,CM_RESIDENT_SELECTOR);CHECK(rpc(0,CM_CAPS,selector,4)==FR_OK);enum{N=1009};uint8_t input[N*2],output[N*2],state[CM_DECIMATE_STATE_BYTES],coeff[6];
 int16_t taps[3]={8192,16384,8192};for(unsigned i=0;i<3;i++)fr_put16(coeff+2*i,(uint16_t)taps[i]);
 for(unsigned i=0;i<N;i++)fr_put16(input+2*i,(uint16_t)((i*93u)%20000u));
 fr_handle a=alloc(0,sizeof input),b=alloc(0,sizeof output),c=alloc(0,sizeof state),d=alloc(0,sizeof coeff);
 write_object(0,a,0,input,sizeof input);write_object(0,d,0,coeff,sizeof coeff);
 unsigned sizes[]={1,7,241,3,509,248},pos=0,emitted=0;
 for(unsigned j=0;j<sizeof sizes/sizeof sizes[0];j++){
  cm_ticket ticket=submit(0,(cm_submission){.kernel=CM_FIR_DECIMATE,.source=a,.destination=b,.state=c,.auxiliary=d,
   .source_offset=pos*2,.destination_offset=emitted*2,.count=sizes[j],.param0=3,.param1=5});
  finish(0,ticket);unsigned got=fr_get32(response.payload+24);release_job(0,ticket);
  CHECK(got==(pos+sizes[j])/5-pos/5);pos+=sizes[j];emitted+=got;
 }
 CHECK(pos==N);CHECK(emitted==N/5);read_object(0,b,0,output,emitted*2);
 for(unsigned i=0;i<emitted;i++){
  unsigned n=5*i+4;int32_t sum=0;
  for(unsigned k=0;k<3;k++)sum+=(int32_t)taps[k]*fr_get16(input+2*(n-k));
  CHECK(fr_get16(output+2*i)==(unsigned)((sum+16384)/32768));
 }
 read_object(0,c,0,state,sizeof state);CHECK(fr_get16(state+136)==5);CHECK(fr_get16(state+138)==N%5);
}
static int test_signed16(uint16_t v){return v<32768u?(int)v:(int)v-65536;}
static int test_sat(int64_t v){return v>32767?32767:(v< -32768?-32768:(int)v);}
static int test_round(int64_t v){return (int)(v>=0?(v+16384)/32768:-((-v+16384)/32768));}
static void synth_case(void){
 initialize();uint8_t selector[4];fr_put32(selector,CM_RESIDENT_SELECTOR);CHECK(rpc(0,CM_CAPS,selector,4)==FR_OK);
 enum {N=1001,RING=17,VOICES=2,HEADER=CM_SYNTH_HEADER_BYTES+CM_SYNTH_VOICE_BYTES*VOICES};
 uint8_t initial[HEADER]={0},whole[2*N],split[2*N],state[HEADER+2*RING],state2[HEADER+2*RING];
 fr_put32(initial,UINT32_C(0x32595352));fr_put16(initial+4,VOICES);fr_put32(initial+8,RING);
 fr_put16(initial+16,16384);fr_put16(initial+18,16384);
 fr_put32(initial+28,UINT32_C(0x40000000));fr_put16(initial+32,8192);
 fr_put32(initial+36,UINT32_C(0x40000000));fr_put32(initial+40,UINT32_C(0x80000000));fr_put16(initial+44,4096);
 fr_handle a=alloc(0,sizeof whole),b=alloc(0,sizeof split),c=alloc(0,sizeof state),d=alloc(0,sizeof state2);
 write_object(0,c,0,initial,sizeof initial);write_object(0,d,0,initial,sizeof initial);
 cm_submission q={.kernel=CM_SYNTH_DELAY_Q15,.destination=a,.state=c,.count=N,.param0=VOICES,.param1=RING};
 cm_ticket job=submit(0,q);finish(0,job);release_job(0,job);
 unsigned parts[]={1,239,17,411,333},pos=0;
 for(unsigned i=0;i<sizeof parts/sizeof parts[0];i++){
  q.destination=b;q.state=d;q.destination_offset=pos*2;q.count=parts[i];
  job=submit(0,q);finish(0,job);release_job(0,job);pos+=parts[i];
 }
 CHECK(pos==N);
 read_object(0,a,0,whole,sizeof whole);read_object(0,b,0,split,sizeof split);CHECK(memcmp(whole,split,sizeof whole)==0);
 read_object(0,c,0,state,sizeof state);read_object(0,d,0,state2,sizeof state2);CHECK(memcmp(state,state2,sizeof state)==0);
 int sine[4]={0,32767,0,-32767},ring[RING]={0};
 for(unsigned i=0;i<N;i++){
  int x=test_sat(test_round((int64_t)sine[i%4]*8192+(int64_t)sine[(1+2*i)%4]*4096));
  int old=ring[i%RING];ring[i%RING]=test_sat((int64_t)x+test_round((int64_t)old*16384));
  int expected=test_sat(test_round((int64_t)(x+old)*16384));
  CHECK(test_signed16(fr_get16(whole+2*i))==expected);
 }
 CHECK(fr_get32(state+12)==N%RING);
 CHECK(fr_get32(state+24)==UINT32_C(0x40000000)*(uint32_t)N);
 CHECK(fr_get32(state+36)==UINT32_C(0x40000000)+UINT32_C(0x80000000)*(uint32_t)N);
 for(unsigned i=0;i<RING;i++)CHECK(test_signed16(fr_get16(state+HEADER+2*i))==ring[i]);
 q.destination=b;q.state=d;q.destination_offset=0;q.count=100;
 job=submit(0,q);CHECK(cm_service_step(&machines[0],++now));CHECK(job_rpc(0,CM_CANCEL,job)==FR_OK);
 CHECK(fr_get32(response.payload+28)==(CM_OUTPUT_DROPPED|CM_STATE_DROPPED));release_job(0,job);
}
static void observation_case(unsigned w,unsigned h,bool diff){
 unsigned area=w*h,ow=w<32?w:32,oh=h<32?h:32,unit=diff?2u:1u;
 uint64_t sums[1024]={0};uint32_t counts[1024]={0},total=0;uint8_t output[1024];
 for(unsigned i=0;i<area;i++){
  unsigned value=diff?(i*353u+i/7u)%65536u:(i*37u+i/3u)%7u<2u;
  if(diff)fr_put16(world_in+2*i,(uint16_t)value);else world_in[i]=(uint8_t)value;
  unsigned bin=((i/w)*oh/h)*ow+((i%w)*ow/w);
  sums[bin]+=value;counts[bin]++;total+=value;
 }
 fr_handle src=alloc(0,area*unit),dst=alloc(0,ow*oh);write_object(0,src,0,world_in,area*unit);
 cm_ticket job=submit(0,(cm_submission){.kernel=CM_FIELD_OBSERVE,.flags=(uint16_t)diff,.source=src,.destination=dst,.count=area,.param0=w,.param1=h});
 finish(0,job);CHECK(fr_get32(response.payload+24)==total);release_job(0,job);
 read_object(0,dst,0,output,ow*oh);
 for(unsigned i=0;i<ow*oh;i++){
  uint64_t denominator=(uint64_t)counts[i]*(diff?65535u:1u);
  CHECK(denominator&&output[i]==(sums[i]*255u+denominator/2u)/denominator);
 }
 free_object(0,src);free_object(0,dst);
}
static void resident_observation(void){
 initialize();uint8_t selector[4];fr_put32(selector,CM_RESIDENT_SELECTOR);CHECK(rpc(0,CM_CAPS,selector,4)==FR_OK);
 observation_case(1,1,false);observation_case(65,33,false);observation_case(256,256,true);
}
static void resident_recovery(void){
 initialize();uint8_t selector[4],body[CM_SUBMIT_BYTES];fr_put32(selector,CM_RESIDENT_SELECTOR);
 CHECK(rpc(0,CM_CAPS,selector,4)==FR_OK);
 fr_handle a=alloc(0,128),b=alloc(0,128),c=alloc(0,128);
 cm_submission q={.kernel=CM_CA_WORLD,.source=a,.destination=b,.state=c,.count=128,.param0=16,.param1=8,.deadline_us=100000};
 q.flags=3;cm_submission_encode(body,&q);CHECK(rpc(0,CM_SUBMIT,body,sizeof body)==FR_BAD_REQUEST);
 q.flags=0;q.count=129;cm_submission_encode(body,&q);CHECK(rpc(0,CM_SUBMIT,body,sizeof body)==FR_BAD_REQUEST);
 q.count=128;q.state=a;cm_submission_encode(body,&q);CHECK(rpc(0,CM_SUBMIT,body,sizeof body)==FR_BAD_REQUEST);
 q.state=c;cm_ticket job=submit(0,q);CHECK(cm_service_step(&machines[0],++now));
 CHECK(job_rpc(0,CM_CANCEL,job)==FR_OK);CHECK(fr_get32(response.payload+28)==CM_OUTPUT_DROPPED);
 release_job(0,job);uint32_t size=0;
 CHECK(fr_bank_local_info(&banks[0],clients[0].id,banks[0].epoch,a,&size)==FR_OK);
 CHECK(fr_bank_local_info(&banks[0],clients[0].id,banks[0].epoch,c,&size)==FR_OK);
 CHECK(fr_bank_bind(&banks[0],1,201));CHECK(fr_client_init(&clients[0],1,banks[0].id,201,banks[0].epoch));
 cm_submission_encode(body,&q);CHECK(rpc(0,CM_SUBMIT,body,sizeof body)==FR_UNSUPPORTED);
 CHECK(rpc(0,CM_CAPS,selector,4)==FR_OK);CHECK(rpc(0,CM_SUBMIT,body,sizeof body)==FR_BAD_HANDLE);
 CHECK(fr_bank_reset(&banks[0],banks[0].epoch+1));CHECK(cm_service_arm(&machines[0],true));
 CHECK(fr_client_init(&clients[0],1,banks[0].id,201,banks[0].epoch));
 CHECK(rpc(0,CM_SUBMIT,body,sizeof body)==FR_UNSUPPORTED);
}
int main(void){
 initialize();resident_crc_and_replay();kernels();fields_fft();schedules_and_faults();
 owner_fault_containment();resident_worlds();resident_spectrum();resident_decimation();synth_case();resident_observation();resident_recovery();
 printf("compute service PASS: %u checks; two banks/four clients; modeled_rpc_clock_slots=%llu\n",checks,(unsigned long long)wire_slots);
 return 0;
}
