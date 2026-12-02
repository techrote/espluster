#include "resident_client.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
static fr_bank bank;static cm_service service;static rw_client client;
static uint8_t arena[32768],previous[FR_SLOT],next[FR_SLOT],delivered[FR_SLOT];
static uint8_t a[RW_BYTES],b[RW_BYTES];
static void independent_oracle(void){
 for(unsigned i=0;i<RW_BYTES;i++)a[i]=rw_input_byte(i);
 for(unsigned gen=1;gen<=RW_STEPS*RW_JOBS;gen++){
  for(int y=0;y<RW_HEIGHT;y++)for(int x=0;x<RW_WIDTH;x++){
   unsigned n=0;
   for(int dy=-1;dy<=1;dy++)for(int dx=-1;dx<=1;dx++)if(dx||dy)
    n+=a[((y+dy+RW_HEIGHT)%RW_HEIGHT)*RW_WIDTH+(x+dx+RW_WIDTH)%RW_WIDTH];
   b[y*RW_WIDTH+x]=(uint8_t)(n==3||(n==2&&a[y*RW_WIDTH+x]));
  }
  memcpy(a,b,sizeof a);
  if(gen%RW_STEPS==0)CHECK(fr_crc32(a,sizeof a)==rw_expected_crc[gen/RW_STEPS-1]);
 }
}
static void idle(uint8_t *out){
 fr_frame f={.type=FR_IDLE,.src=20,.dst=10,.epoch=200};CHECK(fr_encode(out,&f));
}
static void run(bool loss,bool cache){
 CHECK(fr_bank_init(&bank,20,200,arena,sizeof arena));CHECK(fr_bank_bind(&bank,10,100));
 CHECK(cm_service_init(&service,&bank));CHECK(cm_service_arm(&service,true));
 CHECK(rw_init(&client,10,20,100,200,0));idle(previous);
 bool dropped=false;uint64_t tick=0;unsigned uploads=0;
 for(unsigned slot=0;!rw_finished(&client)&&slot<10000;slot++){
  const uint8_t *tx;tick+=100;CHECK(rw_prepare(&client,tick,&tx));
  memcpy(delivered,previous,FR_SLOT);fr_frame req,reply;CHECK(fr_decode(tx,FR_SLOT,&req));CHECK(fr_decode(delivered,FR_SLOT,&reply));
  if(req.type==FR_WRITE)uploads++;
  if(loss&&!dropped&&client.phase==RW_SUBMIT&&reply.type==FR_REPLY&&reply.seq==client.client.next){
   idle(delivered);dropped=true;
  }
  if(req.type==FR_IDLE){if(cache)memcpy(next,previous,FR_SLOT);else idle(next);}
  else CHECK(cm_service_exchange(&service,10,tx,next,tick));
  (void)cm_service_step(&service,++tick);
  CHECK(rw_complete(&client,delivered,FR_SLOT,++tick));memcpy(previous,next,FR_SLOT);
 }
 CHECK(rw_success(&client));CHECK(uploads==5);CHECK(service.stats.submitted==RW_JOBS);
 CHECK(service.stats.completed==RW_JOBS&&service.stats.steps==RW_HEIGHT*RW_STEPS*RW_JOBS);
 CHECK(bank.stats.live_objects==0&&bank.stats.used_pages==0);
 CHECK(client.kernel_reads==3u*RW_BYTES*RW_STEPS*RW_JOBS&&client.kernel_writes==RW_BYTES*RW_STEPS*RW_JOBS);
 CHECK(!loss||dropped);CHECK(bank.stats.replayed==(loss&&!cache?1u:0u));
 printf("resident client cache=%u loss=%u slots=%u jobs=%u final_crc=%08x\n",cache?1u:0u,loss?1u:0u,client.slots,client.jobs_completed,client.output_crc[RW_JOBS-1]);
}
int main(void){independent_oracle();run(false,false);run(true,false);run(false,true);run(true,true);
 printf("resident world client PASS: %u assertions; synthetic slots only\n",checks);return 0;}
