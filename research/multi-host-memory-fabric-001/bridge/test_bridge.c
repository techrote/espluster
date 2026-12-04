#include "slot_bridge.h"
#include "resident_client.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"FAIL %s:%d %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
static slot_bridge relay;
static fr_bank bank;
static cm_service service;
static rw_client client;
static uint8_t arena[32768],tx[FR_SLOT],previous[FR_SLOT],next[FR_SLOT],rx[FR_SLOT];
static void idle(uint8_t *p,uint16_t src,uint16_t dst,uint32_t epoch){
    fr_frame f={.type=FR_IDLE,.src=src,.dst=dst,.epoch=epoch};
    CHECK(fr_encode(p,&f));
}
static void run(void){
    CHECK(sb_arm(&relay,10,20,100,200,true,0));
    CHECK(fr_bank_init(&bank,20,200,arena,sizeof arena));
    CHECK(fr_bank_bind(&bank,10,100));CHECK(cm_service_init(&service,&bank));CHECK(cm_service_arm(&service,true));
    CHECK(rw_init(&client,10,20,100,200,0));idle(previous,20,10,200);
    uint64_t now=0;unsigned slots=0;
    while(!rw_finished(&client)&&slots++<10000){
        const uint8_t *request;uint32_t ticket;
        CHECK(rw_prepare(&client,++now,&request));
        uint64_t start=++now;CHECK(sb_submit(&relay,request,FR_SLOT,start,start+1000,&ticket));
        CHECK(!sb_submit(&relay,request,FR_SLOT,start,start+1000,&ticket));
        CHECK(sb_take(&relay,ticket,tx,++now));CHECK(!memcmp(tx,request,FR_SLOT));
        CHECK(sb_complete(&relay,ticket,previous,FR_SLOT,true,++now));
        CHECK(sb_collect(&relay,ticket,rx,++now));CHECK(!memcmp(rx,previous,FR_SLOT));
        fr_frame req;CHECK(fr_decode(tx,FR_SLOT,&req));
        if(req.type==FR_IDLE)idle(next,20,10,200);
        else CHECK(cm_service_exchange(&service,10,tx,next,++now));
        (void)cm_service_step(&service,++now);
        CHECK(rw_complete(&client,rx,FR_SLOT,++now));memcpy(previous,next,FR_SLOT);
    }
    CHECK(rw_success(&client));CHECK(bank.stats.live_objects==0);
    CHECK(service.stats.completed==RW_JOBS);CHECK(relay.state==SB_EMPTY);
    printf("relay resident slots=%u CRC=%08x\n",slots,client.output_crc[RW_JOBS-1]);
}
static void negatives(void){
    slot_bridge b={0};uint32_t t=0;
    CHECK(!sb_arm(&b,10,20,100,200,false,0));
    CHECK(sb_arm(&b,10,20,100,200,true,0));CHECK(!sb_arm(&b,10,20,101,201,true,0));
    idle(tx,10,20,99);CHECK(!sb_submit(&b,tx,FR_SLOT,1,100,&t));CHECK(b.state==SB_EMPTY);
    idle(tx,10,20,100);tx[100]=1;CHECK(!sb_submit(&b,tx,FR_SLOT,2,100,&t));
    idle(tx,10,20,100);CHECK(sb_submit(&b,tx,FR_SLOT,3,100,&t));
    CHECK(!sb_take(&b,t+1,rx,4));CHECK(sb_take(&b,t,rx,5));
    idle(previous,20,10,200);CHECK(!sb_complete(&b,t,previous,FR_SLOT,false,6));
    CHECK(b.state==SB_QUARANTINE);CHECK(!sb_collect(&b,t,rx,7));
    CHECK(!sb_arm(&b,10,20,101,201,true,8));
    slot_bridge stale={0};CHECK(sb_arm(&stale,10,20,100,200,true,0));
    CHECK(sb_submit(&stale,tx,FR_SLOT,1,100,&t));CHECK(sb_take(&stale,t,rx,2));
    idle(previous,20,10,199);CHECK(!sb_complete(&stale,t,previous,FR_SLOT,true,3));CHECK(stale.state==SB_QUARANTINE);
    slot_bridge timeout={0};CHECK(sb_arm(&timeout,10,20,100,200,true,0));
    CHECK(sb_submit(&timeout,tx,FR_SLOT,1,10,&t));CHECK(sb_take(&timeout,t,rx,2));
    idle(previous,20,10,200);CHECK(!sb_complete(&timeout,t,previous,FR_SLOT,true,10));CHECK(timeout.state==SB_QUARANTINE);
    slot_bridge clock={0};CHECK(sb_arm(&clock,10,20,100,200,true,10));sb_tick(&clock,9);CHECK(clock.state==SB_QUARANTINE);
}
int main(void){run();negatives();printf("bridge PASS %u assertions; native model only\n",checks);return 0;}
