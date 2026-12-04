#ifndef ESPL_INTERLOCK005B_H
#define ESPL_INTERLOCK005B_H
#include <stdint.h>
#include <stdbool.h>
/* Sampled digital witness, not proof of analogue containment. The external
 * one-shots establish the independent candidate window; no software timing
 * value is an electrical guarantee. Every operation must have a fresh window. */
enum { B05_OFF=0,B05_DWELL,B05_READY,B05_WAIT,B05_ACTIVE,B05_FAULT,B05_STOPPED };
enum { B05_NONE=0,B05_POLICY,B05_PRECONDITION,B05_UNEXPECTED,B05_TIMEOUT,B05_LOST,B05_ABORT,B05_PROTOCOL };
enum { B05_DWELL_US=1000, B05_WAIT_US=30, B05_MAPPED_HZ=15000000 };
typedef struct { bool fixture,pg,gate,cycle,window,fault,selected,abort,done; } b05_inputs;
typedef struct { uint32_t state,reason,start,dwell_us,requests,completed; bool request; } b05_guard;
static inline bool b05_fail(b05_guard *g,unsigned why){
 if(g->state!=B05_FAULT&&g->state!=B05_STOPPED){g->state=B05_FAULT;g->reason=why;}
 g->request=false;return false;
}
static inline bool b05_valid(b05_inputs s){return s.fixture&&s.pg&&!s.fault&&!s.abort;}
static inline bool b05_begin(b05_guard *g,bool enabled,b05_inputs s,uint32_t now){
 if(g->state!=B05_OFF)return false;
 if(!enabled)return b05_fail(g,B05_POLICY);
 if(!b05_valid(s)||s.gate||s.window||s.cycle||s.selected||s.done)return b05_fail(g,B05_PRECONDITION);
 g->state=B05_DWELL;g->start=now;return true;
}
static inline bool b05_dwell(b05_guard *g,b05_inputs s,uint32_t now){
 if(g->state!=B05_DWELL)return b05_fail(g,B05_PROTOCOL);
 if(!b05_valid(s)||s.gate||s.window||s.cycle||s.selected||s.done)return b05_fail(g,B05_LOST);
 g->dwell_us=now-g->start;
 if(g->dwell_us>=B05_DWELL_US){g->request=true;g->state=B05_READY;}
 return true;
}
static inline bool b05_ready(b05_guard *g,b05_inputs s){
 if(g->state!=B05_READY)return false;
 if(!b05_valid(s)||s.selected||s.gate)return b05_fail(g,B05_LOST);
 return true;
}
static inline bool b05_ticket(b05_guard *g,b05_inputs s,uint32_t now){
 if(!b05_ready(g,s)||s.cycle||s.window||s.gate||s.done)return b05_fail(g,B05_PROTOCOL);
 g->requests++;g->start=now;g->state=B05_WAIT;return true;
}
static inline bool b05_wait(b05_guard *g,b05_inputs s,uint32_t now){
 if(g->state!=B05_WAIT)return b05_fail(g,B05_PROTOCOL);
 if(!b05_valid(s)||s.selected||s.done)return b05_fail(g,B05_LOST);
 if(now-g->start>=B05_WAIT_US)return b05_fail(g,B05_TIMEOUT);
 if(s.gate&&s.window&&s.cycle)g->state=B05_ACTIVE;
 return true;
}
static inline bool b05_live(b05_guard *g,b05_inputs s){
 if(g->state!=B05_ACTIVE)return b05_fail(g,B05_PROTOCOL);
 if(!b05_valid(s)||!s.gate||!s.window||!s.cycle||s.done)return b05_fail(g,B05_LOST);
 return true;
}
static inline bool b05_complete(b05_guard *g,b05_inputs s){
 if(g->state!=B05_ACTIVE||!b05_valid(s)||!s.cycle||!s.window||!s.done||s.gate||s.selected)return b05_fail(g,B05_UNEXPECTED);
 g->completed++;g->state=B05_READY;return true;
}
static inline void b05_stop(b05_guard *g){g->request=false;if(g->state!=B05_FAULT)g->state=B05_STOPPED;}
#endif
