#include "fir_client.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
static fr_bank bank;static cm_service service;static ff_client client;
static uint8_t arena[32768],previous[FR_SLOT],next[FR_SLOT],delivered[FR_SLOT];
static void idle(uint8_t *out,uint32_t epoch){
 fr_frame f={.type=FR_IDLE,.src=20,.dst=10,.epoch=epoch};CHECK(fr_encode(out,&f));
}
static void setup(uint32_t capacity,bool armed){
 CHECK(fr_bank_init(&bank,20,200,arena,capacity));CHECK(fr_bank_bind(&bank,10,100));
 CHECK(cm_service_init(&service,&bank));CHECK(cm_service_arm(&service,armed));
 CHECK(ff_init(&client,10,20,100,200,0));idle(previous,200);
}
static void fixtures(void){
 uint8_t bytes[FF_SAMPLE_BYTES],state[FF_STATE_BYTES],coeff[FF_COEFFICIENT_BYTES];
 for(unsigned i=0;i<sizeof bytes;i++)bytes[i]=ff_input_byte(i);
 for(unsigned i=0;i<sizeof state;i++)state[i]=ff_expected_state_byte(i);
 for(unsigned i=0;i<FF_TAPS;i++)fr_put16(coeff+2*i,512);
 CHECK(fr_crc32(bytes,sizeof bytes)==UINT32_C(0xa899490d));
 CHECK(fr_crc32(coeff,sizeof coeff)==UINT32_C(0x61e47496));
 CHECK(fr_crc32(state,sizeof state)==UINT32_C(0x5f23ec37));
 CHECK(ff_expected_output_crc[0]==UINT32_C(0x51e766e9));
 for(unsigned i=1;i<FF_JOBS;i++)CHECK(ff_expected_output_crc[i]==UINT32_C(0xe134fe8a));
 CHECK(fr_get32(state)==UINT32_C(0x31524946)&&fr_get16(state+4)==64&&fr_get16(state+6)==0);
 CHECK(ff_input_byte(FF_SAMPLE_BYTES)==0&&ff_expected_state_byte(FF_STATE_BYTES)==0);
 CHECK(sizeof(ff_client)<=6144);
}
static void run(bool loss,bool cache,bool forget){
 setup(sizeof arena,true);bool dropped=false,forgot=false;uint64_t tick=0;
 unsigned input_writes=0,coefficient_writes=0,state_zeroes=0;
 for(unsigned slot=0;!ff_finished(&client)&&slot<4096;slot++){
  if(forget&&!forgot&&client.phase==FF_SUBMIT&&client.repetitions==1){
   uint8_t zero[FF_STATE_BYTES]={0};
   CHECK(fr_bank_local_write(&bank,10,200,client.objects[FF_STATE],0,zero,sizeof zero)==FR_OK);
   forgot=true;
  }
  tick+=100;const uint8_t *tx,*other;CHECK(ff_prepare(&client,tick,&tx));
  CHECK(!ff_prepare(&client,tick,&other));memcpy(delivered,previous,FR_SLOT);
  fr_frame request,reply;CHECK(fr_decode(tx,FR_SLOT,&request));CHECK(fr_decode(delivered,FR_SLOT,&reply));
  if(request.type==FR_WRITE){
   if(client.phase==FF_WRITE_INPUT)input_writes++;
   else if(client.phase==FF_WRITE_COEFFICIENTS)coefficient_writes++;
   else CHECK(false);
  }
  if(request.type==FR_FILL)state_zeroes++;
  if(loss&&!dropped&&client.phase==FF_SUBMIT&&reply.type==FR_REPLY&&reply.seq==client.client.next){
   idle(delivered,200);dropped=true;
  }
  if(request.type==FR_IDLE){if(cache)memcpy(next,previous,FR_SLOT);else idle(next,200);}
  else CHECK(cm_service_exchange(&service,10,tx,next,tick));
  (void)cm_service_step(&service,++tick);
  bool ok=ff_complete(&client,delivered,FR_SLOT,++tick);memcpy(previous,next,FR_SLOT);
  if(!ok){CHECK(forget&&forgot);break;}
 }
 CHECK(input_writes==8&&coefficient_writes==1&&state_zeroes==1);
 if(forget){
  CHECK(!ff_success(&client)&&client.phase==FF_FAILED&&forgot);
  CHECK(!strcmp(client.failure,"fir_output_crc_mismatch"));
  CHECK(client.outputs_verified==1&&client.repetitions==1&&client.jobs_completed==2);
  CHECK(client.output_crc[1]==UINT32_C(0x51e766e9));
  CHECK(bank.stats.live_objects==4);
  CHECK(service.stats.submitted==2&&service.stats.completed==2);
  CHECK(fr_bank_bind(&bank,10,101));
  (void)cm_service_step(&service,++tick);
  CHECK(bank.stats.live_objects==0&&bank.stats.used_pages==0);
 }else{
  CHECK(ff_success(&client));CHECK(client.allocations==4&&client.frees==4);
  CHECK(service.stats.submitted==8&&service.stats.completed==8&&service.stats.steps==128);
  CHECK(client.kernel_macs==UINT64_C(1966080)&&client.kernel_reads==63552&&client.kernel_writes==78848);
  CHECK(bank.stats.live_objects==0&&bank.stats.used_pages==0);
  for(unsigned i=0;i<FF_JOBS;i++)CHECK(client.output_crc[i]==ff_expected_output_crc[i]);
  CHECK(client.final_state_crc==FF_EXPECTED_STATE_CRC&&client.state_verified);
  CHECK(client.retries==(loss&&!cache?1u:0u));CHECK(bank.stats.replayed==(loss&&!cache?1u:0u));
 }
 if(loss)CHECK(dropped);
 printf("FIR service cache=%u loss=%u reset_history=%u slots=%u jobs=%u verified=%u state=%08x\n",
  cache?1u:0u,loss?1u:0u,forget?1u:0u,client.slots,client.jobs_completed,client.outputs_verified,client.final_state_crc);
}
static void rejected(void){
 const uint8_t *tx;
 setup(sizeof arena,true);CHECK(ff_prepare(&client,1,&tx));previous[3]^=1;
 CHECK(!ff_complete(&client,previous,FR_SLOT,2));CHECK(!strcmp(client.failure,"malformed_frame"));
 setup(sizeof arena,true);CHECK(ff_prepare(&client,1,&tx));idle(previous,201);
 CHECK(!ff_complete(&client,previous,FR_SLOT,2));CHECK(!strcmp(client.failure,"wrong_idle_identity"));
 setup(sizeof arena,true);CHECK(ff_prepare(&client,1,&tx));
 CHECK(!ff_complete(&client,previous,FR_SLOT,5000000));CHECK(!strcmp(client.failure,"reply_deadline"));
 setup(sizeof arena,true);CHECK(!ff_prepare(&client,5000000,&tx));
 CHECK(!strcmp(client.failure,"reply_deadline"));
 for(unsigned which=0;which<2;which++){
  setup(which?4096:sizeof arena,which!=0);
  for(unsigned i=0;i<12&&!ff_finished(&client);i++){
   CHECK(ff_prepare(&client,i*10+1,&tx));memcpy(delivered,previous,FR_SLOT);
   fr_frame f;CHECK(fr_decode(tx,FR_SLOT,&f));
   if(f.type==FR_IDLE)memcpy(next,previous,FR_SLOT);
   else CHECK(cm_service_exchange(&service,10,tx,next,i*10+1));
   (void)ff_complete(&client,delivered,FR_SLOT,i*10+2);memcpy(previous,next,FR_SLOT);
  }
  CHECK(client.phase==FF_FAILED);
  CHECK(!strcmp(client.failure,which?"bank_too_small":"caps_admission"));
  CHECK(bank.stats.live_objects==0&&service.stats.submitted==0);
 }
}
int main(void){
 fixtures();run(false,false,false);run(true,false,false);
 run(false,true,false);run(true,true,false);run(false,true,true);rejected();
 printf("shared FIR client PASS: %u assertions; client=%zu bytes; software only\n",checks,sizeof(ff_client));
 return 0;
}
