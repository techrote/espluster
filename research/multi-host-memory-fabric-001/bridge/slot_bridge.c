#include "slot_bridge.h"
#include <string.h>

void sb_fault(slot_bridge *s){if(s)s->state=SB_QUARANTINE;}
void sb_tick(slot_bridge *s,uint64_t now){
    if(!s||s->state==SB_QUARANTINE)return;
    if(now<s->now){sb_fault(s);return;}
    s->now=now;
    if((s->state==SB_QUEUED||s->state==SB_ACTIVE||s->state==SB_REPLY)&&now>=s->deadline)
        sb_fault(s);
}
bool sb_arm(slot_bridge *s,uint16_t client,uint16_t bank,uint32_t ce,uint32_t be,
            bool admitted,uint64_t now){
    if(!s||s->state!=SB_FRESH||!admitted||!client||!bank||client==bank||!ce||!be)return false;
    s->client=client;s->bank=bank;s->client_epoch=ce;s->bank_epoch=be;
    s->ticket=0;s->now=now;s->state=SB_EMPTY;return true;
}
static bool correct_request(const slot_bridge *s,const uint8_t *slot,size_t n){
    fr_frame f;
    if(!fr_decode(slot,n,&f)||f.src!=s->client||f.dst!=s->bank||f.epoch!=s->client_epoch||f.type==FR_REPLY)return false;
    if(f.type==FR_IDLE)return !f.seq&&!f.ack&&!f.job&&!f.credit&&!f.len;
    if(f.type==FR_HELLO)return !f.seq&&!f.ack&&!f.job&&f.credit==1&&f.len==4;
    return f.seq&&f.ack==f.seq-1&&f.job&&f.credit==1&&f.len>=4&&fr_get32(f.payload)==s->bank_epoch;
}
static bool correct_reply(const slot_bridge *s,const uint8_t *slot,size_t n){
    fr_frame f;
    if(!fr_decode(slot,n,&f)||f.src!=s->bank||f.dst!=s->client||f.epoch!=s->bank_epoch)return false;
    if(f.type==FR_IDLE)return !f.seq&&!f.ack&&!f.job&&!f.credit&&!f.len;
    /* Physical full-duplex slot returns previous response; sequence/job
     * interpretation remains with the inherited stop-and-wait logical client. */
    return f.type==FR_REPLY&&f.credit==1&&f.len>=4;
}
bool sb_submit(slot_bridge *s,const uint8_t *slot,size_t n,uint64_t now,uint64_t deadline,uint32_t *ticket){
    if(!s||!ticket)return false;
    sb_tick(s,now);
    if(s->state!=SB_EMPTY||deadline<=now||!correct_request(s,slot,n))return false;
    if(s->ticket==UINT32_MAX){sb_fault(s);return false;}
    ++s->ticket;memcpy(s->tx,slot,FR_SLOT);s->deadline=deadline;s->state=SB_QUEUED;*ticket=s->ticket;return true;
}
bool sb_take(slot_bridge *s,uint32_t ticket,uint8_t out[FR_SLOT],uint64_t now){
    if(!s||!out)return false;
    sb_tick(s,now);if(s->state!=SB_QUEUED||ticket!=s->ticket)return false;
    memcpy(out,s->tx,FR_SLOT);s->state=SB_ACTIVE;return true;
}
bool sb_complete(slot_bridge *s,uint32_t ticket,const uint8_t *slot,size_t n,bool drained,uint64_t now){
    if(!s)return false;
    sb_tick(s,now);if(s->state!=SB_ACTIVE)return false;
    if(ticket!=s->ticket||!drained||!correct_reply(s,slot,n)){sb_fault(s);return false;}
    memcpy(s->rx,slot,FR_SLOT);s->state=SB_REPLY;return true;
}
bool sb_collect(slot_bridge *s,uint32_t ticket,uint8_t out[FR_SLOT],uint64_t now){
    if(!s||!out)return false;
    sb_tick(s,now);if(s->state!=SB_REPLY||ticket!=s->ticket)return false;
    memcpy(out,s->rx,FR_SLOT);s->state=SB_EMPTY;return true;
}
