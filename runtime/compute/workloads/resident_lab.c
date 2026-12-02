/* Native software-only resident compute laboratory. Every workload executes
 * through encoded ESPL requests and the actual service, not a substituted kernel. */
#include "cm_service.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <inttypes.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"LAB FAIL %s:%d: %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
enum { ARENA=1024*1024, MAX_CELLS=256*256, AUDIO_N=48000, FFT_N=256, FFT_FRAMES=4 };
typedef struct {
 fr_bank bank;cm_service service;fr_client client;
 uint8_t arena[ARENA],reply[FR_SLOT];fr_frame response;
 uint64_t now,slots,uploaded,downloaded,read,written,macs,scalar;
 unsigned jobs,polls;clock_t started;
} machine;
static machine tiles[2];
static uint8_t dense[2*MAX_CELLS],padded[2*258*258],back[2*MAX_CELLS],reference[2*MAX_CELLS];
static uint8_t pcm_in[2*AUDIO_N],pcm_out[AUDIO_N],coeff[16];
static uint8_t iq[FFT_N*FFT_FRAMES*8],window[FFT_N*4],spectral[CM_SPECTRUM_STATE_BYTES],bands[64];
static uint64_t get64(const uint8_t *p){return (uint64_t)fr_get32(p)|(uint64_t)fr_get32(p+4)<<32;}
static uint32_t rpc(machine *m,uint8_t kind,const uint8_t *body,size_t len){
 CHECK(fr_client_begin(&m->client,kind,body,len,m->client.next));
 CHECK(cm_service_exchange(&m->service,m->client.id,m->client.request,m->reply,++m->now));
 CHECK(cm_client_accept(&m->client,m->reply,FR_SLOT,&m->response));m->slots+=2;
 return fr_get16(m->response.payload);
}
static void init(machine *m,uint16_t bank){
 memset(m,0,sizeof *m);m->started=clock();
 CHECK(fr_bank_init(&m->bank,bank,1,m->arena,ARENA));CHECK(fr_bank_bind(&m->bank,1,1));
 CHECK(cm_service_init(&m->service,&m->bank));CHECK(cm_service_arm(&m->service,true));
 CHECK(fr_client_init(&m->client,1,bank,1,1));
 uint8_t hello[FR_SLOT];CHECK(fr_client_hello(&m->client,hello));
 CHECK(cm_service_exchange(&m->service,1,hello,m->reply,++m->now));
 CHECK(fr_client_caps(&m->client,m->reply,FR_SLOT,&m->response));m->slots+=2;
 uint8_t selector[4];fr_put32(selector,CM_RESIDENT_SELECTOR);CHECK(rpc(m,CM_CAPS,selector,4)==FR_OK);
 CHECK(fr_get16(m->response.payload+4)==CM_RESIDENT_VERSION);
}
static fr_handle alloc(machine *m,uint32_t size){
 uint8_t p[8];fr_put32(p,size);fr_put32(p+4,FR_PAGE);CHECK(rpc(m,FR_ALLOC,p,8)==FR_OK);
 return (fr_handle){fr_get32(m->response.payload+4),fr_get32(m->response.payload+8)};
}
static void free_object(machine *m,fr_handle h){
 uint8_t p[8];fr_put32(p,h.id);fr_put32(p+4,h.generation);CHECK(rpc(m,FR_FREE,p,8)==FR_OK);
}
static void span(uint8_t *p,fr_handle h,uint32_t off,uint32_t n){
 fr_put32(p,h.id);fr_put32(p+4,h.generation);fr_put32(p+8,off);fr_put32(p+12,n);
}
static void upload(machine *m,fr_handle h,uint32_t off,const uint8_t *data,uint32_t n){
 while(n){
  uint8_t p[16+FR_BLOCK];uint32_t k=n>FR_BLOCK?FR_BLOCK:n;span(p,h,off,k);memcpy(p+16,data,k);
  CHECK(rpc(m,FR_WRITE,p,16+k)==FR_OK);m->uploaded+=k;n-=k;off+=k;data+=k;
 }
}
static void download(machine *m,fr_handle h,uint32_t off,uint8_t *data,uint32_t n){
 while(n){
  uint8_t p[16];uint32_t k=n>FR_BLOCK?FR_BLOCK:n;span(p,h,off,k);
  CHECK(rpc(m,FR_READ,p,sizeof p)==FR_OK);memcpy(data,m->response.payload+4,k);
  m->downloaded+=k;n-=k;off+=k;data+=k;
 }
}
static cm_ticket submit(machine *m,cm_submission q){
 uint8_t p[CM_SUBMIT_BYTES];q.deadline_us=CM_MAX_DEADLINE_US;cm_submission_encode(p,&q);
 CHECK(rpc(m,CM_SUBMIT,p,sizeof p)==FR_OK);m->jobs++;
 return (cm_ticket){fr_get32(m->response.payload+4),fr_get32(m->response.payload+8)};
}
static uint32_t finish(machine *m,cm_ticket ticket,uint32_t count){
 uint8_t p[8];fr_put32(p,ticket.id);fr_put32(p+4,ticket.generation);
 for(unsigned guard=0;guard<=CM_MAX_UNITS;guard++){
  for(unsigned i=0;i<16;i++)if(!cm_service_step(&m->service,++m->now))break;
  CHECK(rpc(m,CM_POLL,p,sizeof p)==FR_OK);m->polls++;
  uint16_t state=fr_get16(m->response.payload+12);
  if(state==CM_DONE){
   CHECK(fr_get32(m->response.payload+16)==count&&fr_get32(m->response.payload+20)==count);
   CHECK(fr_get32(m->response.payload+28)==CM_OUTPUT_VALID);
   uint32_t result=fr_get32(m->response.payload+24);
   m->read+=get64(m->response.payload+36);m->written+=get64(m->response.payload+44);
   m->macs+=get64(m->response.payload+52);m->scalar+=get64(m->response.payload+60);
   CHECK(rpc(m,CM_RELEASE,p,sizeof p)==FR_OK);return result;
  }
  CHECK(state==CM_QUEUED||state==CM_RUNNING);
 }
 CHECK(false);return 0;
}
static uint32_t run(machine *m,cm_submission q){return finish(m,submit(m,q),q.count);}
static FILE *output(const char *dir,const char *name,const char *mode){
 char p[1024];int n=snprintf(p,sizeof p,"%s/%s",dir,name);CHECK(n>0&&(size_t)n<sizeof p);
 FILE *f=fopen(p,mode);CHECK(f!=NULL);return f;
}
static void save(const char *dir,const char *name,const void *data,size_t n){
 FILE *f=output(dir,name,"wb");CHECK(fwrite(data,1,n,f)==n);CHECK(fclose(f)==0);
}
static void metrics(FILE *f,const machine *m){
 fprintf(f,"{\"jobs\":%u,\"polls\":%u,\"quanta\":%"PRIu64",\"rpc_slots\":%"PRIu64
  ",\"synthetic_slot_bytes\":%"PRIu64",\"host_upload_payload_bytes\":%"PRIu64",\"host_download_payload_bytes\":%"PRIu64
  ",\"bank_read_bytes\":%"PRIu64",\"bank_write_bytes\":%"PRIu64",\"macs\":%"PRIu64",\"scalar_ops\":%"PRIu64
  ",\"host_clock_seconds\":%.9f}",m->jobs,m->polls,m->service.stats.steps,m->slots,m->slots*FR_SLOT,m->uploaded,m->downloaded,m->read,m->written,m->macs,m->scalar,(double)(clock()-m->started)/CLOCKS_PER_SEC);
}
static uint32_t seed(uint32_t i){uint32_t v=i+1u;v^=v<<13;v^=v>>17;v^=v<<5;return v;}
static unsigned cell(const uint8_t *p,unsigned i,bool diff){return diff?fr_get16(p+2*i):p[i];}
static void setcell(uint8_t *p,unsigned i,bool diff,unsigned v){if(diff)fr_put16(p+2*i,(uint16_t)v);else p[i]=(uint8_t)v;}
static unsigned at(const uint8_t *p,int x,int y,int w,int h,unsigned boundary,bool diff){
 if(x<0||x>=w||y<0||y>=h){
  if(boundary==CM_WORLD_ZERO)return 0;
  if(boundary==CM_WORLD_PERIODIC){x=(x+w)%w;y=(y+h)%h;}
  else{x=x<0?0:(x>=w?w-1:x);y=y<0?0:(y>=h?h-1:y);}
 }
 return cell(p,(unsigned)(y*w+x),diff);
}
static void pad(const uint8_t *p,unsigned w,unsigned h,unsigned boundary,bool diff){
 for(unsigned y=0;y<h+2;y++)for(unsigned x=0;x<w+2;x++)
  setcell(padded,y*(w+2)+x,diff,at(p,(int)x-1,(int)y-1,(int)w,(int)h,boundary,diff));
}
static void world(FILE *f,const char *dir,unsigned w,unsigned h,unsigned steps,unsigned boundary,bool diff){
 machine *m=&tiles[0];unsigned area=w*h,unit=diff?2u:1u,bytes=area*unit,pbytes=(w+2)*(h+2)*unit;
 for(unsigned i=0;i<area;i++)setcell(dense,i,diff,diff?seed(i)%65536u:seed(i)%7u<2u);
 save(dir,"world-in.raw",dense,bytes);
 fprintf(f,"{\"width\":%u,\"height\":%u,\"steps\":%u,\"boundary\":%u,\"element_bytes\":%u,\"modes\":[",w,h,steps,boundary,unit);
 /* Legacy host-mediated mode includes every dense read, host pad and padded write. */
 init(m,10);fr_handle src=alloc(m,pbytes),dst=alloc(m,bytes);memcpy(back,dense,bytes);
 for(unsigned g=0;g<steps;g++){
  pad(back,w,h,boundary,diff);upload(m,src,0,padded,pbytes);
  (void)run(m,(cm_submission){.kernel=(uint16_t)(diff?CM_DIFFUSION:CM_CA_STEP),.source=src,.destination=dst,.count=area,.param0=w,.param1=h});
  download(m,dst,0,back,bytes);
 }
 memcpy(reference,back,bytes);free_object(m,src);free_object(m,dst);CHECK(m->bank.stats.live_objects==0);
 fprintf(f,"{\"name\":\"legacy_host_repad\",\"metrics\":");metrics(f,m);fprintf(f,"}");
 /* Single-step resident jobs rotate buffers; only final state leaves tile. */
 for(unsigned batch=0;batch<2;batch++){
  init(m,10);fr_handle a=alloc(m,bytes),b=alloc(m,bytes),scratch=alloc(m,bytes);upload(m,a,0,dense,bytes);
  unsigned jobs=batch?1:steps,updates=batch?area*steps:area;uint32_t crc=0;
  for(unsigned g=0;g<jobs;g++){
   crc=run(m,(cm_submission){.kernel=(uint16_t)(diff?CM_DIFFUSION_WORLD:CM_CA_WORLD),.flags=(uint16_t)boundary,
    .source=a,.destination=b,.state=scratch,.count=updates,.param0=w,.param1=h});
   fr_handle tmp=a;a=b;b=tmp;
  }
  CHECK(crc==fr_crc32(reference,bytes));
  uint64_t compact_slots=m->slots,compact_download=m->downloaded;
  download(m,a,0,back,bytes);CHECK(memcmp(back,reference,bytes)==0);
  if(batch){
   unsigned ow=w<32?w:32,oh=h<32?h:32;uint8_t preview[1024];
   uint64_t pre_slots=m->slots,pre_upload=m->uploaded,pre_download=m->downloaded,pre_read=m->read,pre_written=m->written,pre_steps=m->service.stats.steps,pre_scalar=m->scalar;
   unsigned pre_jobs=m->jobs,pre_polls=m->polls;clock_t observation_start=clock();
   fr_handle compact=alloc(m,ow*oh);
   uint32_t sum=run(m,(cm_submission){.kernel=CM_FIELD_OBSERVE,.flags=(uint16_t)diff,.source=a,.destination=compact,.count=area,.param0=w,.param1=h});
   download(m,compact,0,preview,ow*oh);free_object(m,compact);
   uint64_t sums[1024]={0};uint32_t counts[1024]={0},total=0;
   for(unsigned i=0;i<area;i++){
    unsigned val=cell(back,i,diff),bin=((i/w)*oh/h)*ow+(i%w)*ow/w;
    if(!diff)val=val!=0;
    total+=val;sums[bin]+=val;counts[bin]++;
   }
   CHECK(sum==total);
   for(unsigned i=0;i<ow*oh;i++){
    uint64_t denom=(uint64_t)counts[i]*(diff?65535u:1u);CHECK(denom);
    CHECK(preview[i]==(sums[i]*255u+denom/2u)/denom);
   }
   save(dir,"world-preview.raw",preview,ow*oh);
   FILE *ob=output(dir,"observation.json","w");
   fprintf(ob,"{\"width\":%u,\"height\":%u,\"aggregate\":%"PRIu32",\"bytes\":%u,\"rpc_slots\":%"PRIu64",\"bank_read_bytes\":%"PRIu64",\"bank_write_bytes\":%"PRIu64",\"exact_parity\":true}\n",ow,oh,sum,ow*oh,m->slots-pre_slots,m->read-pre_read,m->written-pre_written);
   CHECK(fclose(ob)==0);
   /* Exclude the separately reported observation job from baseline comparison. */
   m->slots=pre_slots;m->uploaded=pre_upload;m->downloaded=pre_download;m->read=pre_read;m->written=pre_written;
   /* Reconstruct job/row/poll/scalar counts from known bounded observation. */
   m->jobs=pre_jobs;m->service.stats.steps=pre_steps;m->polls=pre_polls;m->scalar=pre_scalar;m->started+=clock()-observation_start;
  }
  free_object(m,a);free_object(m,b);free_object(m,scratch);CHECK(m->bank.stats.live_objects==0);
  fprintf(f,",{\"name\":\"%s\",\"crc_only_slots_before_cleanup\":%"PRIu64",\"crc_only_download_payload_bytes\":%"PRIu64",\"metrics\":",
   batch?"resident_batch":"resident_single_step",compact_slots,compact_download);metrics(f,m);fprintf(f,"}");
 }
 save(dir,"world-out.raw",reference,bytes);
 fprintf(f,"],\"final_crc32\":\"%08"PRIx32"\",\"exact_parity\":true}",fr_crc32(reference,bytes));
}
static void putf(uint8_t *p,float x){uint32_t bits;memcpy(&bits,&x,4);fr_put32(p,bits);}
static float getf(const uint8_t *p){uint32_t bits=fr_get32(p);float x;memcpy(&x,&bits,4);return x;}
static void spectrum(FILE *f,const char *dir){
 machine *m=&tiles[0];init(m,10);
 for(unsigned i=0;i<FFT_N;i++)putf(window+4*i,(float)(0.5-0.5*cos(6.283185307179586*(double)i/FFT_N)));
 const double freqs[FFT_FRAMES]={7.25,-25.5,61.0,111.75};
 for(unsigned k=0;k<FFT_FRAMES;k++)for(unsigned i=0;i<FFT_N;i++){
  double angle=6.283185307179586*(double)i*freqs[k]/FFT_N;
  putf(iq+8*(k*FFT_N+i),(float)(0.5*cos(angle)));
  putf(iq+8*(k*FFT_N+i)+4,(float)(0.5*sin(angle)));
 }
 fr_handle a=alloc(m,sizeof iq),b=alloc(m,sizeof bands),c=alloc(m,sizeof spectral),d=alloc(m,sizeof window);
 upload(m,a,0,iq,sizeof iq);upload(m,d,0,window,sizeof window);
 CHECK(run(m,(cm_submission){.kernel=CM_SPECTRUM256,.source=a,.destination=b,.state=c,.auxiliary=d,.count=FFT_FRAMES*FFT_N})==FFT_FRAMES);
 download(m,c,0,spectral,sizeof spectral);download(m,b,0,bands,sizeof bands);
 CHECK(fr_get32(spectral+4)==FFT_FRAMES);double max_error=0,expected_band[16]={0};
 for(unsigned bin=0;bin<FFT_N;bin++){
  double power=0;
  for(unsigned k=0;k<FFT_FRAMES;k++){
   double re=0,im=0;
   for(unsigned i=0;i<FFT_N;i++){
    double angle=-6.283185307179586*(double)bin*(double)i/FFT_N,w=getf(window+4*i);
    double r=getf(iq+8*(k*FFT_N+i))*w,q=getf(iq+8*(k*FFT_N+i)+4)*w;
    re+=r*cos(angle)-q*sin(angle);im+=r*sin(angle)+q*cos(angle);
   }
   power+=(re*re+im*im)/(FFT_N*FFT_N*FFT_FRAMES);
  }
  double err=fabs(getf(spectral+8+4*bin)-power);if(err>max_error)max_error=err;
  expected_band[bin/16]+=power;CHECK(err<3e-6);
 }
 for(unsigned i=0;i<16;i++)CHECK(fabs(getf(bands+4*i)-expected_band[i])<1e-5);
 save(dir,"iq.f32",iq,sizeof iq);save(dir,"window.f32",window,sizeof window);save(dir,"spectrum.f32",spectral+8,1024);save(dir,"bands.f32",bands,sizeof bands);
 free_object(m,a);free_object(m,b);free_object(m,c);free_object(m,d);CHECK(m->bank.stats.live_objects==0);
 fprintf(f,"{\"frames\":%u,\"bins\":256,\"max_dft_error\":%.12g,\"metrics\":",FFT_FRAMES,max_error);metrics(f,m);fprintf(f,"}");
}
static int signed16(uint16_t u){return u<32768u?(int)u:(int)u-65536;}
static int sat(int64_t v){return v>32767?32767:(v<-32768?-32768:(int)v);}
static int roundq(int64_t v){return (int)(v>=0?(v+16384)/32768:-((-v+16384)/32768));}
static void audio(FILE *f,const char *dir){
 machine *m=&tiles[0];init(m,10);enum { RING=1200, FACTOR=2, TAPS=8,WET=11469,FEEDBACK=16384 };
 for(unsigned i=0;i<AUDIO_N;i++){
  double t=(double)i/48000.0;
  double env=exp(-2.5*t)*(0.7+0.3*cos(6.283185307179586*2*t));
  int v=(int)(12000.0*env*(0.65*sin(6.283185307179586*220*t)+0.25*sin(6.283185307179586*330*t)+0.1*sin(6.283185307179586*660*t)));
  fr_put16(pcm_in+2*i,(uint16_t)v);
 }
 for(unsigned i=0;i<TAPS;i++)fr_put16(coeff+2*i,4096);
 fr_handle source=alloc(m,sizeof pcm_in),intermediate=alloc(m,sizeof pcm_out+2),out=alloc(m,sizeof pcm_out),
  fir=alloc(m,CM_DECIMATE_STATE_BYTES),co=alloc(m,sizeof coeff),delay=alloc(m,CM_DELAY_HEADER_BYTES+2*RING);
 upload(m,source,0,pcm_in,sizeof pcm_in);upload(m,co,0,coeff,sizeof coeff);
 const unsigned block[]={503,1024,129,4093,721};unsigned pos=0,emitted=0,j=0;
 while(pos<AUDIO_N){
  unsigned n=block[j++%5];if(n>AUDIO_N-pos)n=AUDIO_N-pos;
  unsigned count=run(m,(cm_submission){.kernel=CM_FIR_DECIMATE,.source=source,.destination=intermediate,.state=fir,.auxiliary=co,
   .source_offset=pos*2,.destination_offset=emitted*2,.count=n,.param0=TAPS,.param1=FACTOR});
  CHECK(count==(pos+n)/FACTOR-pos/FACTOR);
  if(count)(void)run(m,(cm_submission){.kernel=CM_DELAY_Q15,.source=intermediate,.destination=out,.state=delay,
   .source_offset=emitted*2,.destination_offset=emitted*2,.count=count,.param0=RING,.param1=(FEEDBACK<<16)|WET});
  pos+=n;emitted+=count;
 }
 CHECK(emitted==AUDIO_N/FACTOR);download(m,out,0,pcm_out,sizeof pcm_out);
 int ring[RING]={0};unsigned cursor=0;
 for(unsigned i=0;i<emitted;i++){
  unsigned index=i*FACTOR+FACTOR-1;int64_t sum=0;
  for(unsigned k=0;k<TAPS&&k<=index;k++)sum+=(int64_t)signed16(fr_get16(pcm_in+2*(index-k)))*4096;
  int x=sat(roundq(sum)),old=ring[cursor];
  ring[cursor]=sat((int64_t)x+roundq((int64_t)old*FEEDBACK));cursor=(cursor+1)%RING;
  int expected=sat(roundq((int64_t)x*(32768-WET)+(int64_t)old*WET));
  CHECK(signed16(fr_get16(pcm_out+2*i))==expected);
 }
 save(dir,"audio-in.pcm",pcm_in,sizeof pcm_in);save(dir,"audio-out.pcm",pcm_out,sizeof pcm_out);
 free_object(m,source);free_object(m,intermediate);free_object(m,out);free_object(m,fir);free_object(m,co);free_object(m,delay);
 CHECK(m->bank.stats.live_objects==0);
 fprintf(f,"{\"input_rate\":48000,\"output_rate\":24000,\"samples\":%u,\"exact_parity\":true,\"no_intermediate_readback\":true,\"output_crc32\":\"%08"PRIx32"\",\"metrics\":",
  emitted,fr_crc32(pcm_out,sizeof pcm_out));metrics(f,m);fprintf(f,"}");
}
static void synthesis(FILE *f,const char *dir){
 machine *m=&tiles[0];init(m,10);
 enum{N=24000,VOICES=3,RING=1733,HEADER=CM_SYNTH_HEADER_BYTES+CM_SYNTH_VOICE_BYTES*VOICES};
 uint8_t initial[HEADER]={0},final_state[HEADER+2*RING];static uint8_t generated[2*N];
 uint32_t inc[VOICES];const unsigned hz[VOICES]={110,165,277};const int amp[VOICES]={5000,3300,1500};
 fr_put32(initial,UINT32_C(0x32595352));fr_put16(initial+4,VOICES);fr_put32(initial+8,RING);
 fr_put16(initial+16,16384);fr_put16(initial+18,14746);
 for(unsigned i=0;i<VOICES;i++){
  inc[i]=(uint32_t)(((uint64_t)hz[i]<<32)/24000u);
  fr_put32(initial+CM_SYNTH_HEADER_BYTES+i*CM_SYNTH_VOICE_BYTES+4,inc[i]);
  fr_put16(initial+CM_SYNTH_HEADER_BYTES+i*CM_SYNTH_VOICE_BYTES+8,(uint16_t)amp[i]);
 }
 fr_handle state=alloc(m,sizeof final_state),out=alloc(m,sizeof generated);upload(m,state,0,initial,sizeof initial);
 const unsigned blocks[]={311,2048,73,3911,613};unsigned pos=0,j=0;
 while(pos<N){
  unsigned count=blocks[j++%5];if(count>N-pos)count=N-pos;
  (void)run(m,(cm_submission){.kernel=CM_SYNTH_DELAY_Q15,.destination=out,.state=state,.destination_offset=pos*2,.count=count,.param0=VOICES,.param1=RING});
  pos+=count;
 }
 download(m,out,0,generated,sizeof generated);download(m,state,0,final_state,sizeof final_state);
 CHECK(fr_get32(final_state+12)==N%RING);
 for(unsigned i=0;i<VOICES;i++)CHECK(fr_get32(final_state+CM_SYNTH_HEADER_BYTES+i*CM_SYNTH_VOICE_BYTES)==inc[i]*(uint32_t)N);
 int ring[RING]={0};int max_error=0;
 for(unsigned i=0;i<N;i++){
  double value=0;
  for(unsigned v=0;v<VOICES;v++)value+=amp[v]*sin(6.283185307179586*(double)(inc[v]*(uint32_t)i)/4294967296.0);
  int x=(int)(value>=0?value+0.5:value-0.5),old=ring[i%RING];
  ring[i%RING]=sat((int64_t)x+roundq((int64_t)old*16384));
  int expected=sat(roundq((int64_t)x*(32768-14746)+(int64_t)old*14746));
  int error=abs(expected-signed16(fr_get16(generated+2*i)));if(error>max_error)max_error=error;
 }
 CHECK(max_error<=8);
 save(dir,"synth.pcm",generated,sizeof generated);save(dir,"synth-config.bin",initial,sizeof initial);save(dir,"synth-state.bin",final_state,sizeof final_state);
 free_object(m,state);free_object(m,out);CHECK(m->bank.stats.live_objects==0);
 fprintf(f,"{\"sample_rate\":24000,\"samples\":%u,\"voices\":%u,\"max_ideal_sine_error_samples\":%d,\"input_audio_upload_bytes\":0,\"crc32\":\"%08"PRIx32"\",\"metrics\":",N,VOICES,max_error,fr_crc32(generated,sizeof generated));
 metrics(f,m);fprintf(f,"}");
}
static void pair(FILE *f){
 machine *a=&tiles[0],*b=&tiles[1];init(a,10);init(b,20);
 fr_handle sa=alloc(a,4096),da=alloc(a,4096),ta=alloc(a,4096);
 fr_handle sb=alloc(b,4096),db=alloc(b,4096),tb=alloc(b,4096);
 for(unsigned i=0;i<4096;i++){dense[i]=(uint8_t)(seed(i)%7u<2u);back[i]=(uint8_t)(seed(i+4096u)%7u<2u);}
 upload(a,sa,0,dense,4096);upload(b,sb,0,back,4096);
 cm_ticket x=submit(a,(cm_submission){.kernel=CM_CA_WORLD,.flags=CM_WORLD_PERIODIC,.source=sa,.destination=da,.state=ta,.count=4096*8,.param0=64,.param1=64});
 cm_ticket y=submit(b,(cm_submission){.kernel=CM_CA_WORLD,.flags=CM_WORLD_PERIODIC,.source=sb,.destination=db,.state=tb,.count=4096*8,.param0=64,.param1=64});
 for(unsigned row=0;row<64*8;row++){CHECK(cm_service_step(&a->service,++a->now));CHECK(cm_service_step(&b->service,++b->now));}
 uint32_t crc_a=finish(a,x,4096*8),crc_b=finish(b,y,4096*8);CHECK(crc_a!=crc_b);
 download(a,da,0,dense,4096);download(b,db,0,back,4096);
 CHECK(fr_crc32(dense,4096)==crc_a&&fr_crc32(back,4096)==crc_b);
 free_object(a,sa);free_object(a,da);free_object(a,ta);free_object(b,sb);free_object(b,db);free_object(b,tb);
 CHECK(a->bank.stats.live_objects==0&&b->bank.stats.live_objects==0);
 fprintf(f,"{\"execution\":\"interleaved_native_not_parallel\",\"tile0_crc32\":\"%08"PRIx32"\",\"tile1_crc32\":\"%08"PRIx32"\",\"tile0\":",crc_a,crc_b);
 metrics(f,a);fprintf(f,",\"tile1\":");metrics(f,b);fprintf(f,"}");
}
static unsigned number(const char *s,unsigned max){
 char *end=NULL;unsigned long n=strtoul(s,&end,10);CHECK(s[0]>='0'&&s[0]<='9'&&end&&!*end&&n<=max);return (unsigned)n;
}
int main(int argc,char **argv){
 if(argc!=3&&argc!=8){fprintf(stderr,"Usage: resident_lab demo OUTPUT_DIR\n       resident_lab world WIDTH HEIGHT STEPS BOUNDARY ca|diff OUTPUT_DIR\nBoundary: 0 zero, 1 periodic, 2 clamp. Output directory must exist.\n");return 2;}
 bool demo=argc==3&&!strcmp(argv[1],"demo");
 CHECK(demo||(argc==8&&!strcmp(argv[1],"world")));
 unsigned w=demo?128:number(argv[2],256),h=demo?128:number(argv[3],256),steps=demo?16:number(argv[4],CM_MAX_UNITS),boundary=demo?1:number(argv[5],2);
 bool diff=!demo&&!strcmp(argv[6],"diff");CHECK(demo||diff||!strcmp(argv[6],"ca"));
 CHECK(w&&h&&steps&&steps<=CM_MAX_UNITS/(w*h));const char *dir=argv[argc-1];
 FILE *f=output(dir,"report.json","w");fprintf(f,"{\"scope\":\"native encoded RPC; no physical timing\",\"world\":");
 world(f,dir,w,h,steps,boundary,diff);
 if(demo){fprintf(f,",\"spectrum\":");spectrum(f,dir);fprintf(f,",\"audio\":");audio(f,dir);fprintf(f,",\"synthesis\":");synthesis(f,dir);fprintf(f,",\"independent_tiles\":");pair(f);}
 fprintf(f,"}\n");CHECK(fclose(f)==0);puts("resident laboratory PASS (native software only)");return 0;
}
