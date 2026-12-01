#include "cm_service.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"adversarial %s:%d %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
static struct {uint8_t data[65536];uint32_t calls,fail_call,fail_base,fail_size;} storage;
static fr_bank bank;static cm_service service;static fr_client client;
static uint8_t reply[FR_SLOT];static fr_frame response;static uint64_t now;
static bool rd(void *ctx,uint32_t off,uint8_t *p,uint32_t n){
 (void)ctx;CHECK(off<=sizeof storage.data&&n<=sizeof storage.data-off);storage.calls++;
 if(storage.calls==storage.fail_call)return false;
 memcpy(p,storage.data+off,n);return true;
}
static bool wr(void *ctx,uint32_t off,const uint8_t *p,uint32_t n){
 (void)ctx;CHECK(off<=sizeof storage.data&&n<=sizeof storage.data-off);storage.calls++;
 bool fail=storage.calls==storage.fail_call||(storage.fail_size&&off>=storage.fail_base&&off-storage.fail_base<storage.fail_size);
 memcpy(storage.data+off,p,fail?n/2:n);return !fail;
}
static void init(void){
 memset(&storage,0,sizeof storage);now=0;fr_storage backend={NULL,rd,wr};
 CHECK(fr_bank_init_backend(&bank,91,100,&backend,sizeof storage.data));CHECK(fr_bank_bind(&bank,7,50));
 CHECK(fr_client_init(&client,7,91,50,100));CHECK(cm_service_init(&service,&bank));CHECK(cm_service_arm(&service,true));
}
static enum fr_status rpc(uint8_t type,const uint8_t *p,uint32_t n){
 CHECK(fr_client_begin(&client,type,p,n,client.next));
 CHECK(cm_service_exchange(&service,7,client.request,reply,++now));
 CHECK(cm_client_accept(&client,reply,FR_SLOT,&response));return (enum fr_status)fr_get16(response.payload);
}
static fr_handle alloc(uint32_t size){
 uint8_t p[8];fr_put32(p,size);fr_put32(p+4,256);CHECK(rpc(FR_ALLOC,p,8)==FR_OK);
 fr_handle h={fr_get32(response.payload+4),fr_get32(response.payload+8)};return h;
}
static cm_ticket submit(cm_submission q){
 uint8_t p[CM_SUBMIT_BYTES];if(!q.deadline_us)q.deadline_us=100000;
 cm_submission_encode(p,&q);CHECK(rpc(CM_SUBMIT,p,sizeof p)==FR_OK);
 cm_ticket t={fr_get32(response.payload+4),fr_get32(response.payload+8)};return t;
}
static enum fr_status ticket(uint8_t type,cm_ticket t){
 uint8_t p[8];fr_put32(p,t.id);fr_put32(p+4,t.generation);return rpc(type,p,sizeof p);
}
static void quarantine_management(void){
 init();fr_handle dest=alloc(2048);cm_ticket t=submit((cm_submission){.kernel=CM_FILL,.destination=dest,.count=2048,.param0=0x5a});
 CHECK(cm_service_step(&service,++now));CHECK(service.jobs[t.id-1].progress==FR_BLOCK);
 storage.fail_call=storage.calls+1;CHECK(cm_service_step(&service,++now));
 CHECK(bank.io_failed&&!bank.objects[dest.id-1].live);
 CHECK(rpc(CM_CAPS,NULL,0)==FR_OK);CHECK(!(fr_get16(response.payload+6)&CM_CAP_STORAGE_HEALTHY));
 CHECK(ticket(CM_POLL,t)==FR_OK);CHECK(fr_get16(response.payload+12)==CM_FAILED);
 CHECK(fr_get16(response.payload+14)==CM_FAILURE_STORAGE);CHECK(fr_get32(response.payload+28)&CM_OUTPUT_DROPPED);
 CHECK(ticket(CM_CANCEL,t)==FR_OK);CHECK(ticket(CM_RELEASE,t)==FR_OK);
 CHECK(rpc(FR_STATUS,NULL,0)==FR_IO_ERROR);CHECK(!cm_service_arm(&service,true));
 uint8_t p[CM_SUBMIT_BYTES];cm_submission q={.kernel=CM_FILL,.destination=dest,.count=16,.deadline_us=100};
 cm_submission_encode(p,&q);CHECK(rpc(CM_SUBMIT,p,sizeof p)==FR_IO_ERROR);
 storage.fail_call=0;CHECK(fr_bank_recover(&bank,101,true,true));
 CHECK(fr_client_init(&client,7,91,50,101));CHECK(rpc(CM_CAPS,NULL,0)==FR_OK);
 CHECK(!(fr_get16(response.payload+6)&CM_CAP_ARMED));CHECK(cm_service_arm(&service,true));
 dest=alloc(256);t=submit((cm_submission){.kernel=CM_FILL,.destination=dest,.count=256,.param0=7});
 CHECK(cm_service_step(&service,++now));CHECK(ticket(CM_POLL,t)==FR_OK&&fr_get16(response.payload+12)==CM_DONE);
}
static void state_failure_and_cancel(void){
 init();fr_handle input=alloc(960),output=alloc(960),state=alloc(1040);
 cm_submission q={.kernel=CM_DELAY_Q15,.source=input,.destination=output,.state=state,.count=480,.param0=512,.param1=32768};
 cm_ticket t=submit(q);storage.fail_base=bank.objects[state.id-1].base;storage.fail_size=1040;
 CHECK(cm_service_step(&service,++now));CHECK(bank.io_failed);
 CHECK(!bank.objects[state.id-1].live&&!bank.objects[output.id-1].live&&bank.objects[input.id-1].live);
 CHECK(ticket(CM_POLL,t)==FR_OK);CHECK((fr_get32(response.payload+28)&(CM_OUTPUT_DROPPED|CM_STATE_DROPPED))==(CM_OUTPUT_DROPPED|CM_STATE_DROPPED));
 init();input=alloc(960);output=alloc(960);state=alloc(1040);q.source=input;q.destination=output;q.state=state;
 t=submit(q);CHECK(ticket(CM_CANCEL,t)==FR_OK);CHECK(bank.objects[state.id-1].live&&!bank.objects[output.id-1].live);
 CHECK(ticket(CM_RELEASE,t)==FR_OK);output=alloc(960);q.destination=output;t=submit(q);
 CHECK(cm_service_step(&service,++now));CHECK(service.jobs[t.id-1].touched_state);
 CHECK(ticket(CM_CANCEL,t)==FR_OK);CHECK(!bank.objects[state.id-1].live&&!bank.objects[output.id-1].live);
 CHECK(bank.objects[input.id-1].live);
}
static void limits_and_nan(void){
 init();fr_handle input=alloc(8192),output=alloc(8192);uint8_t p[CM_SUBMIT_BYTES];
 cm_submission q={.kernel=CM_COPY,.source=input,.destination=output,.count=32,.deadline_us=100};
 const uint32_t bad_counts[]={0,CM_MAX_UNITS+1u,UINT32_MAX};
 for(unsigned i=0;i<sizeof bad_counts/sizeof bad_counts[0];i++){
  q.count=bad_counts[i];cm_submission_encode(p,&q);CHECK(rpc(CM_SUBMIT,p,sizeof p)==FR_BAD_REQUEST);
 }
 q.count=32;q.source_offset=UINT32_MAX;cm_submission_encode(p,&q);CHECK(rpc(CM_SUBMIT,p,sizeof p)==FR_BOUNDS);
 q.source_offset=0;q.destination=input;cm_submission_encode(p,&q);CHECK(rpc(CM_SUBMIT,p,sizeof p)==FR_BAD_REQUEST);
 q.destination=output;q.kernel=CM_FFT;q.count=129;cm_submission_encode(p,&q);CHECK(rpc(CM_SUBMIT,p,sizeof p)==FR_BAD_REQUEST);
 q.count=128;uint8_t nan[4];fr_put32(nan,UINT32_C(0x7fc00000));
 CHECK(fr_bank_local_write(&bank,7,100,input,0,nan,4)==FR_OK);
 cm_ticket t=submit(q);CHECK(cm_service_step(&service,++now));CHECK(ticket(CM_POLL,t)==FR_OK);
 CHECK(fr_get16(response.payload+14)==CM_FAILURE_KERNEL);CHECK(!bank.objects[output.id-1].live&&bank.objects[input.id-1].live);
 CHECK(ticket(CM_RELEASE,t)==FR_OK);
 output=alloc(8192);q=(cm_submission){.kernel=CM_DIFFUSION,.source=input,.destination=output,.count=256,.param0=256,.param1=1};
 t=submit(q);CHECK(cm_service_step(&service,++now));CHECK(ticket(CM_POLL,t)==FR_OK&&fr_get16(response.payload+12)==CM_DONE);
}
int main(void){quarantine_management();state_failure_and_cancel();limits_and_nan();printf("compute service adversarial: %u checks PASS (host only)\n",checks);return 0;}
