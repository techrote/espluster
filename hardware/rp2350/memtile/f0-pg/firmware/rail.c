#include "rail.h"
#include <string.h>
static uint32_t elapsed(uint32_t now,uint32_t then) { return now-then; }
static bool in_band(uint16_t v) {return v>=PG_LO && v<=PG_HI;}
bool pg_enable(const pg_machine *p) {
    return p->state==PG_RAMP || p->state==PG_DWELL || p->state==PG_ON;
}
void pg_init(pg_machine *p) {
    memset(p,0,sizeof *p);
    p->state=PG_IDLE;
    p->minimum=UINT16_MAX;
}
void pg_stop(pg_machine *p,uint32_t now,pg_result why) {
    if(pg_enable(p)) {
        p->state=PG_DISCHARGE;
        p->off=now;
        p->result=why;
    } else if(p->state==PG_IDLE) {
        p->state=PG_LOCKED;
        p->result=why;
    }
}
bool pg_begin(pg_machine *p,uint32_t now,uint16_t adc) {
    if(p->state!=PG_IDLE) return false;
    p->last_adc=adc;
    if(adc>PG_OFF_MAX) {
        pg_stop(p,now,PG_OFF_NOT_LOW);
        return false;
    }
    p->state=PG_RAMP;
    p->start=p->last=now;
    return true;
}
void pg_step(pg_machine *p,uint32_t now,uint16_t adc) {
    p->last_adc=adc;
    if(p->state==PG_DISCHARGE) {
        if(elapsed(now,p->off)>=PG_DISCHARGE_US) {
            p->discharge_failed=adc>PG_OFF_MAX;
            if(p->discharge_failed && p->result==PG_SCOPE_ONLY) p->result=PG_DISCHARGE_FAIL;
            p->state=PG_LOCKED;
        }
        return;
    }
    if(!pg_enable(p)) return;
    if(adc<p->minimum) p->minimum=adc;
    if(adc>p->maximum) p->maximum=adc;
    if(elapsed(now,p->last)>PG_GAP_US) {pg_stop(p,now,PG_SAMPLE_GAP);return;}
    p->last=now;
    if(adc>PG_HI) {pg_stop(p,now,PG_OVERVOLT);return;}
    if(p->state==PG_ON && adc<PG_LO) {pg_stop(p,now,PG_DROOP);return;}
    if(elapsed(now,p->start)>=PG_PULSE_US) {
        pg_stop(p,now,p->state==PG_ON?PG_SCOPE_ONLY:PG_RAMP_TIMEOUT);
        return;
    }
    if(p->state!=PG_ON && elapsed(now,p->start)>=PG_RAMP_US) {
        pg_stop(p,now,PG_RAMP_TIMEOUT);return;
    }
    if(p->state==PG_RAMP && in_band(adc)) {
        p->state=PG_DWELL;p->stable=now;
    } else if(p->state==PG_DWELL) {
        if(!in_band(adc)) p->state=PG_RAMP;
        else if(elapsed(now,p->stable)>=PG_DWELL_US) {
            p->state=PG_ON;p->saw_stable=true;
        }
    }
}
pg_command pg_parse(const char *s,size_t n) {
    if(!s || n>32) return PG_INVALID;
    if(n==6 && !memcmp(s,"STATUS",6)) return PG_STATUS;
    if(n==10 && !memcmp(s,"PULSE RAIL",10)) return PG_PULSE;
    if(n==4 && !memcmp(s,"STOP",4)) return PG_STOP;
    return PG_INVALID;
}
