#include "bench.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static bt_actor rp,s3;
static uint8_t arena_rp[BT_ARENA],arena_s3[BT_ARENA],swap[FR_SLOT];
static unsigned checks;
#define T(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL %s:%d %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
static void simulate(char mode,uint32_t fault,uint32_t blocks,bool emit){
    bt_config c={mode,1001,1002,1000000,blocks,fault};
    T(bt_init(&rp,&c,true,arena_rp,0));T(bt_init(&s3,&c,false,arena_s3,0));
    bt_actor *client=rp.client_role?&rp:&s3,*bank=rp.client_role?&s3:&rp;
    uint64_t t=0;unsigned slots=0;
    while(!bt_finished(client)){
        const uint8_t *rt,*st;uint8_t *rr,*sr;
        T(bt_prepare(&rp,t,&rt,&rr));T(bt_prepare(&s3,t,&st,&sr));
        T(!bt_prepare(&rp,t,&rt,&rr));T(bt_queued(&rp));T(bt_queued(&s3));
        memcpy(swap,rt,FR_SLOT);memcpy(rr,st,FR_SLOT);memcpy(sr,swap,FR_SLOT);
        t+=10000;slots++;
        T(bt_complete(&rp,FR_SLOT,t));T(bt_complete(&s3,FR_SLOT,t));
        T(slots<BT_MAX_SLOTS);
    }
    T(bt_success(client));T(bt_success(bank));T(client->slots==bank->slots);
    T(client->retry_sends==fault);T(bank->bank.stats.replayed==fault);
    T(client->operations==bt_expected_ops(&c));T(client->digest!=2166136261u);
    T(bt_quantile(client,50)<=bt_quantile(client,95));T(bt_quantile(client,95)<=bt_quantile(client,100));
    if(emit){
        rp.wire_us=(uint64_t)slots*8196u;
        const char *sha="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
        bt_report(&rp,"pico2",sha,1000000,t,true,"complete");
        bt_report(&s3,"esp32s3",sha,0,t,true,"complete");
    }
    printf("PASS host slot model mode=%c blocks=%lu fault=%lu slots=%u digest=%08lx\n",mode,(unsigned long)blocks,(unsigned long)fault,slots,(unsigned long)client->digest);
}
int main(int argc,char **argv){
    if(argc==2&&!strcmp(argv[1],"--reports")){
        for(char m='A';m<='B';m++)for(unsigned fault=0;fault<2;fault++)simulate(m,fault,2,true);
        return 0;
    }
    bt_config c;
    T(bt_parse_arm("ARM A 1001 1002 1000000 64 1",&c));T(c.blocks==64&&c.fault==1);
    const char *bad[]={"","ARM","ARM A","ARM C 1 2 1000000 1 0","ARM A 1 1 1000000 1 0","ARM A 0 2 1000000 1 0","ARM A 1 2 999999 1 0","ARM A 1 2 1000000 65 0","ARM A 1 2 1000000 1 2","ARM A 4294967296 2 1000000 1 0","ARM A 1 2 1000000 1 0 ","ARM A -1 2 1000000 1 0","ARM A 1 2 1000000 0 0","ARM A 1 2 1000000 1"};
    for(unsigned i=0;i<sizeof bad/sizeof bad[0];i++)T(!bt_parse_arm(bad[i],&c));
    for(char m='A';m<='B';m++)for(unsigned f=0;f<2;f++){simulate(m,f,1,false);simulate(m,f,64,false);}
    c=(bt_config){'A',1001,1002,1000000,1,0};
    T(bt_init(&rp,&c,true,arena_rp,0));T(bt_init(&s3,&c,false,arena_s3,0));
    const uint8_t *tx;uint8_t *rx;
    T(bt_prepare(&s3,0,&tx,&rx));T(bt_queued(&s3));memset(rx,0,FR_SLOT);
    T(!bt_complete(&s3,FR_SLOT-4,1));T(bt_finished(&s3));T(!bt_success(&s3));T(!bt_prepare(&s3,2,&tx,&rx));
    T(bt_prepare(&rp,0,&tx,&rx));T(bt_queued(&rp));memset(rx,0,FR_SLOT);
    T(!bt_complete(&rp,FR_SLOT,3000001));T(bt_finished(&rp));T(!bt_success(&rp));
    printf("PASS transport workload and slot-state tests: %u assertions; synthetic only\n",checks);
    return 0;
}
