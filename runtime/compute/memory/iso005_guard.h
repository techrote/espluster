#ifndef ESPL_ISO005_GUARD_H
#define ESPL_ISO005_GUARD_H
#include <stdbool.h>
#include <stdint.h>
/* Digital state only: neither PG nor gate sense proves an analogue voltage or
 * isolation. A CPU halt, internal reset, unsampled transient, or stuck bus is
 * outside this model. Never use this guard as fabrication authority. */
enum iso005_state { ISO005_OFF, ISO005_DWELL, ISO005_PREPARED,
 ISO005_WAIT_GATE, ISO005_ACTIVE, ISO005_FAULT, ISO005_STOPPED };
enum iso005_reason { ISO005_NONE, ISO005_POLICY, ISO005_PRECONDITION,
 ISO005_GATE_EARLY, ISO005_GATE_TIMEOUT, ISO005_CONTROL_LOST,
 ISO005_CANCELLED, ISO005_PROTOCOL };
enum { ISO005_DWELL_US=1000, ISO005_GATE_TIMEOUT_US=20 };
typedef struct { enum iso005_state state; enum iso005_reason reason;
 uint32_t start, dwell_us, requests; bool request; } iso005_guard;
static inline bool iso005_fail(iso005_guard *g, enum iso005_reason why){
 if(g->state!=ISO005_FAULT&&g->state!=ISO005_STOPPED){g->state=ISO005_FAULT;g->reason=why;}
 g->request=false;return false;
}
static inline bool iso005_begin(iso005_guard *g,bool allowed,bool fixture,bool pg,bool gate,uint32_t now){
 if(g->state!=ISO005_OFF)return false;
 if(!allowed)return iso005_fail(g,ISO005_POLICY);
 if(!fixture||!pg)return iso005_fail(g,ISO005_PRECONDITION);
 if(gate)return iso005_fail(g,ISO005_GATE_EARLY);
 g->start=now;g->state=ISO005_DWELL;return true;
}
static inline bool iso005_sample(iso005_guard *g,bool fixture,bool pg,bool gate,bool cancel,uint32_t now){
 if(g->state==ISO005_FAULT||g->state==ISO005_STOPPED||g->state==ISO005_OFF)return false;
 if(cancel)return iso005_fail(g,ISO005_CANCELLED);
 if(!fixture||!pg)return iso005_fail(g,ISO005_CONTROL_LOST);
 if(g->state==ISO005_DWELL||g->state==ISO005_PREPARED){
  if(gate)return iso005_fail(g,ISO005_GATE_EARLY);
  if(g->state==ISO005_DWELL){g->dwell_us=now-g->start;if(g->dwell_us>=ISO005_DWELL_US)g->state=ISO005_PREPARED;}
 }else if(g->state==ISO005_WAIT_GATE){
  if(now-g->start>=ISO005_GATE_TIMEOUT_US)return iso005_fail(g,ISO005_GATE_TIMEOUT);
  if(gate)g->state=ISO005_ACTIVE;
 }else if(g->state==ISO005_ACTIVE){
  if(!gate)return iso005_fail(g,ISO005_CONTROL_LOST);
 }else return iso005_fail(g,ISO005_PROTOCOL);
 return true;
}
static inline bool iso005_request(iso005_guard *g,uint32_t now){
 if(g->state!=ISO005_PREPARED)return iso005_fail(g,ISO005_PROTOCOL);
 g->start=now;g->request=true;g->requests++;g->state=ISO005_WAIT_GATE;return true;
}
static inline void iso005_stop(iso005_guard *g){
 g->request=false;if(g->state!=ISO005_FAULT)g->state=ISO005_STOPPED;
}
#endif
