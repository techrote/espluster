#include "client_demo.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
static fr_bank bank;static cm_service service;static cd_client client;
static uint8_t arena[65536],previous[FR_SLOT],next[FR_SLOT],delivered[FR_SLOT];
static void idle(uint8_t *out,uint32_t epoch){
 fr_frame f={.type=FR_IDLE,.src=20,.dst=10,.epoch=epoch};CHECK(fr_encode(out,&f));
}
static void setup(bool armed){
 CHECK(fr_bank_init(&bank,20,200,arena,sizeof arena));CHECK(fr_bank_bind(&bank,10,100));
 CHECK(cm_service_init(&service,&bank));CHECK(cm_service_arm(&service,armed));
 CHECK(cd_init(&client,10,20,100,200,0));idle(previous,200);
}
static void run(bool loss,bool cache,uint32_t repeats){
 setup(true);CHECK(cd_init_repeats(&client,10,20,100,200,repeats,0));bool dropped=false;uint64_t tick=0;
 for(unsigned slot=0;!cd_finished(&client)&&slot<64u+32u*CD_MAX_REPEATS;slot++){
  tick+=100;const uint8_t *tx;CHECK(cd_prepare(&client,tick,&tx));memcpy(delivered,previous,FR_SLOT);
  fr_frame request,reply;CHECK(fr_decode(tx,FR_SLOT,&request));CHECK(fr_decode(delivered,FR_SLOT,&reply));
  if(loss&&!dropped&&client.phase==CD_SUBMIT&&reply.type==FR_REPLY&&reply.seq==client.client.next){
   idle(delivered,200);dropped=true;
  }
  if(request.type==FR_IDLE){if(cache)memcpy(next,previous,FR_SLOT);else idle(next,200);}
  else CHECK(cm_service_exchange(&service,10,tx,next,tick));
  (void)cm_service_step(&service,++tick);
  CHECK(cd_complete(&client,delivered,FR_SLOT,++tick));memcpy(previous,next,FR_SLOT);
 }
 CHECK(cd_success(&client));CHECK(service.stats.submitted==repeats&&service.stats.completed==repeats);
 CHECK(bank.stats.live_objects==0&&bank.stats.used_pages==0);
 CHECK(client.observed_crc==0x7a55dd55u); /* independent Python zlib oracle */
 if(loss)CHECK(dropped);
 CHECK(client.retries==(loss&&!cache?1u:0u));CHECK(bank.stats.replayed==(loss&&!cache?1u:0u));
 printf("S3 model cache=%u reply_loss=%u requested=%u slots=%u ops=%u crc=%08x\n",cache?1u:0u,loss?1u:0u,repeats,client.slots,client.operations,client.observed_crc);
}
static void refused(void){
 const uint8_t *tx;setup(true);CHECK(cd_prepare(&client,1,&tx));previous[3]^=1;
 CHECK(!cd_complete(&client,previous,FR_SLOT,2));CHECK(client.phase==CD_FAILED);
 setup(true);CHECK(cd_prepare(&client,1,&tx));idle(previous,201);
 CHECK(!cd_complete(&client,previous,FR_SLOT,2));CHECK(!strcmp(client.failure,"wrong_idle_identity"));
 setup(true);CHECK(!cd_prepare(&client,5000000,&tx));CHECK(!strcmp(client.failure,"reply_deadline"));
 setup(false);
 for(unsigned i=0;i<8&&!cd_finished(&client);i++){
  CHECK(cd_prepare(&client,i*10+1,&tx));memcpy(delivered,previous,FR_SLOT);fr_frame f;CHECK(fr_decode(tx,FR_SLOT,&f));
  if(f.type==FR_IDLE)idle(next,200);else CHECK(cm_service_exchange(&service,10,tx,next,i*10+1));
  (void)cd_complete(&client,delivered,FR_SLOT,i*10+2);memcpy(previous,next,FR_SLOT);
 }
 CHECK(client.phase==CD_FAILED&&!strcmp(client.failure,"caps_admission"));
}
int main(void){
 run(false,false,CD_REPEATS);run(true,false,CD_REPEATS);run(false,true,CD_REPEATS);run(true,true,CD_REPEATS);
 run(false,true,128);run(true,true,CD_MAX_REPEATS);refused();
 CHECK(!cd_init_repeats(&client,10,20,100,200,0,0));
 CHECK(!cd_init_repeats(&client,10,20,100,200,CD_MAX_REPEATS+1u,0));
 printf("shared S3 client PASS: %u assertions; software only\n",checks);return 0;
}
