#include "rail.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned checks;
#define C(x) do{checks++;assert(x);}while(0)
static void begin(pg_machine *p,uint32_t t) {
    pg_init(p);C(!pg_enable(p));C(pg_begin(p,t,0));C(pg_enable(p));
}
static void ramp(pg_machine *p,uint32_t t) {
    for(unsigned i=100;i<=1100;i+=100) pg_step(p,t+i,2230);
    C(p->state==PG_ON&&p->saw_stable);
}
static void done(pg_machine *p,uint32_t t,uint16_t off) {
    pg_step(p,t+PG_DISCHARGE_US-1,off);
    C(p->state==PG_DISCHARGE&&!pg_enable(p));
    pg_step(p,t+PG_DISCHARGE_US,off);
    C(p->state==PG_LOCKED&&!pg_enable(p));
    C(!pg_begin(p,t+PG_DISCHARGE_US+1,0));
}
int main(void) {
    pg_machine p;
    for(unsigned i=0;i<2;i++) {
        uint32_t t=i?UINT32_MAX-500u:0u;
        begin(&p,t);ramp(&p,t);
        for(unsigned k=1200;k<=PG_PULSE_US;k+=100) pg_step(&p,t+k,2230);
        C(p.state==PG_DISCHARGE&&p.result==PG_SCOPE_ONLY&&!pg_enable(&p));
        done(&p,t+PG_PULSE_US,0);C(!p.discharge_failed);
    }
    pg_init(&p);C(!pg_begin(&p,0,PG_OFF_MAX+1));C(p.result==PG_OFF_NOT_LOW&&!pg_enable(&p));
    begin(&p,0);pg_step(&p,100,PG_HI+1);C(p.result==PG_OVERVOLT&&!pg_enable(&p));done(&p,100,0);
    begin(&p,0);pg_step(&p,PG_GAP_US+1,2230);C(p.result==PG_SAMPLE_GAP&&!pg_enable(&p));done(&p,PG_GAP_US+1,0);
    begin(&p,0);
    for(unsigned i=100;i<=PG_RAMP_US;i+=100) pg_step(&p,i,1000);
    C(p.result==PG_RAMP_TIMEOUT&&!pg_enable(&p));done(&p,PG_RAMP_US,0);
    begin(&p,0);ramp(&p,0);pg_step(&p,1200,PG_LO-1);C(p.result==PG_DROOP&&!pg_enable(&p));done(&p,1200,0);
    begin(&p,0);pg_step(&p,100,2230);pg_step(&p,200,2000);C(p.state==PG_RAMP&&!p.saw_stable);
    for(unsigned i=300;i<=1200;i+=100) pg_step(&p,i,2230);
    C(p.state==PG_DWELL&&!p.saw_stable);pg_step(&p,1300,2230);C(p.state==PG_ON);
    pg_stop(&p,1350,PG_ABORT);C(p.result==PG_ABORT&&!pg_enable(&p));done(&p,1350,300);C(p.discharge_failed&&p.result==PG_ABORT);
    begin(&p,0);ramp(&p,0);
    for(unsigned k=1200;k<=PG_PULSE_US;k+=100) pg_step(&p,k,2230);
    done(&p,PG_PULSE_US,500);C(p.result==PG_DISCHARGE_FAIL&&p.discharge_failed);
    pg_init(&p);pg_stop(&p,0,PG_ABORT);C(!pg_begin(&p,1,0));C(p.result==PG_ABORT);
    C(pg_parse("STATUS",6)==PG_STATUS);C(pg_parse("PULSE RAIL",10)==PG_PULSE);C(pg_parse("STOP",4)==PG_STOP);
    C(pg_parse("PULSE RAIL ",11)==PG_INVALID);C(pg_parse("INIT",4)==PG_INVALID);C(pg_parse("DESTROY ALL RAM",15)==PG_INVALID);
    /* Deterministic hostile sample sequences: on-state always bounded by
     * model timestamps, locked cannot rearm, no rail enable after stop. */
    uint32_t rng=0x7e6c137au;
    for(unsigned run=0;run<10000;run++) {
        begin(&p,UINT32_MAX-1000u);
        uint32_t t=UINT32_MAX-1000u,age=0;
        while(pg_enable(&p)) {
            rng=rng*1664525u+1013904223u;
            uint32_t dt=(rng%600u)+1u;t+=dt;age+=dt;
            uint16_t v=(uint16_t)((rng>>16)%4096u);
            pg_step(&p,t,v);
            C(!pg_enable(&p)||age<PG_PULSE_US);
            C(!pg_enable(&p)||v<=PG_HI);
            C(age<=PG_PULSE_US+600u);
        }
        C(p.state==PG_DISCHARGE);
        pg_step(&p,t+PG_DISCHARGE_US,0);C(p.state==PG_LOCKED);
        C(!pg_begin(&p,t+PG_DISCHARGE_US+1,0));C(!pg_enable(&p));
    }
    printf("PASS rail sequencing model: %u assertions; no physical claims\n",checks);
}
