#include "bench3.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static bt_actor rp,s3;
static uint8_t arena_rp[BT_ARENA],arena_s3[BT_ARENA],swap[FR_SLOT];
static unsigned checks;
#define T(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL %s:%d %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
static void simulate(char mode,uint32_t fault,uint32_t bytes,uint32_t blocks,uint32_t cycles,bool emit){
    bt_config c={mode,1001,1002,10000000,bytes,blocks,cycles,fault,21600};
    T(bt_init(&rp,&c,true,arena_rp,0));T(bt_init(&s3,&c,false,arena_s3,0));
    bt_actor *client=rp.client_role?&rp:&s3,*bank=rp.client_role?&s3:&rp;
    uint64_t t=0;uint32_t slots=0;
    while(!bt_finished(client)){
        const uint8_t *rt,*st;uint8_t *rr,*sr;
        T(bt_prepare(&rp,t,&rt,&rr));T(bt_prepare(&s3,t,&st,&sr));
        T(!bt_prepare(&rp,t,&rt,&rr));T(bt_queued(&rp));T(bt_queued(&s3));
        memcpy(swap,rt,FR_SLOT);memcpy(rr,st,FR_SLOT);memcpy(sr,swap,FR_SLOT);
        t+=10000;slots++;
        T(bt_complete(&rp,FR_SLOT,t));T(bt_complete(&s3,FR_SLOT,t));
        T(slots<=bt_expected_slots(&c));
    }
    T(bt_success(client));T(bt_success(bank));T(client->slots==bank->slots);
    T(client->retry_sends==fault);T(bank->bank.stats.replayed==fault);
    T(client->operations==bt_expected_ops(&c));T(client->unique_read==bt_expected_bytes(&c));
    T(client->cycle==cycles);T(bt_quantile(client,50)<=bt_quantile(client,95));
    T(bt_quantile(client,95)<=client->lat_max);
    if(emit){
        rp.wire_us=(uint64_t)slots*820u;rp.service_us=slots*100u;s3.service_us=slots*100u;
        s3.cpu_valid=true;s3.cpu_window_us=t;s3.cpu_idle_us=t/2;
        const char *sha="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
        bt_report(&rp,"pico2",sha,"0123456789abcdef",10000000,t,true,"complete");
        bt_report(&s3,"esp32s3",sha,"0123456789abcdef",0,t,true,"complete");
    }
    printf("PASS synthetic mode=%c block=%lu blocks=%lu cycles=%lu fault=%lu slots=%lu bytes_each=%llu digest=%08lx\n",mode,(unsigned long)bytes,(unsigned long)blocks,(unsigned long)cycles,(unsigned long)fault,(unsigned long)slots,(unsigned long long)client->unique_read,(unsigned long)client->digest);
}
int main(int argc,char **argv){
    if(argc==2&&!strcmp(argv[1],"--reports")){
        for(char m='A';m<='B';m++)for(unsigned f=0;f<2;f++)simulate(m,f,256,3,5,true);
        return 0;
    }
    if(argc==2&&!strcmp(argv[1],"--sustained")){
        simulate('B',1,960,64,1707,true);return 0;
    }
    bt_config c;
    T(bt_parse_arm("ARM3 B 1001 1002 10000000 960 64 1707 1 7200",&c));
    T(bt_expected_bytes(&c)>=UINT64_C(100)*1024*1024);
    T(bt_expected_slots(&c)==450653);T(bt_token("0123456789abcdef"));T(!bt_token("0123456789ABCDEf"));
    char token[17]={0};
    T(bt_console("ARM3 0123456789abcdef B 1 2 1000000 64 1 1 0 30",token,&c)==BT_CONSOLE_REFUSED);
    T(bt_console("IDENT3 0123456789abcdef",token,&c)==BT_CONSOLE_IDENT);
    T(bt_console("ARM3 1123456789abcdef B 1 2 1000000 64 1 1 0 30",token,&c)==BT_CONSOLE_REFUSED);
    T(bt_console("ARM3 0123456789abcdef B 1 2 1000000 64 1 1 0 30",token,&c)==BT_CONSOLE_ARM);
    T(bt_abort_command("ABORT3 0123456789abcdef",token));T(!bt_abort_command("ABORT3 1123456789abcdef",token));
    const char *bad[]={"","ARM3","ARM A 1 2 1000000 1 0","ARM3 C 1 2 1000000 64 1 1 0 10","ARM3 A 1 1 1000000 64 1 1 0 10","ARM3 A 1 2 1000000 65 1 1 0 10","ARM3 A 1 2 1000000 64 65 1 0 10","ARM3 A 1 2 1000000 64 1 0 0 10","ARM3 A 1 2 1000000 64 1 1 2 10","ARM3 A 4294967296 2 1000000 64 1 1 0 10","ARM3 A 1 2 1000000 960 64 1707 0 1","ARM3 A 1 2 1000000 960 64 65536 0 21600","ARM3 A 1 2 1000000 64 1 1 0 10 "};
    for(unsigned i=0;i<sizeof bad/sizeof bad[0];i++)T(!bt_parse_arm(bad[i],&c));
    T(bt_pattern(1,0,0,960)==bt_pattern(257,0,0,960));T(bt_pattern(1,0,1,960)!=bt_pattern(257,0,1,960));
    for(unsigned i=1;i<BT_HIST;i++)T(bt_hist_upper(i)>=bt_hist_upper(i-1));
    const unsigned sizes[]={64,256,512,960};
    for(char m='A';m<='B';m++)for(unsigned f=0;f<2;f++)for(unsigned j=0;j<4;j++)simulate(m,f,sizes[j],8,9,false);
    simulate('B',1,64,2,260,false); /* cycle tag crosses byte boundary */
    c=(bt_config){'A',1001,1002,1000000,64,1,1,0,30};
    T(bt_init(&rp,&c,true,arena_rp,0));T(bt_init(&s3,&c,false,arena_s3,0));
    const uint8_t *tx;uint8_t *rx;
    T(bt_prepare(&s3,0,&tx,&rx));T(bt_queued(&s3));memset(rx,0,FR_SLOT);
    T(!bt_complete(&s3,FR_SLOT-4,1));T(bt_finished(&s3));T(!bt_success(&s3));T(!bt_prepare(&s3,2,&tx,&rx));
    printf("PASS sustained actor %u assertions, synthetic only\n",checks);
    return 0;
}
