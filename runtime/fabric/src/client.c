#include "fabric.h"
#include <string.h>
bool fr_client_init(fr_client *c,uint16_t id,uint16_t bank,uint32_t epoch,uint32_t bank_epoch){
    if(!c||!id||!bank||id==bank||!epoch||!bank_epoch)return false;
    memset(c,0,sizeof *c);c->id=id;c->bank=bank;c->epoch=epoch;c->bank_epoch=bank_epoch;c->next=1;return true;
}
bool fr_client_hello(const fr_client *c,uint8_t out[FR_SLOT]){
    uint8_t p[4]={0};
    if(!c)return false;
    fr_frame f={.type=FR_HELLO,.src=c->id,.dst=c->bank,.epoch=c->epoch,.credit=1,.len=4,.payload=p};
    return fr_encode(out,&f);
}
bool fr_client_caps(const fr_client *c,const uint8_t *s,size_t n,fr_frame *f){
    if(!c||!fr_decode(s,n,f)||f->type!=FR_REPLY||f->src!=c->bank||f->dst!=c->id||
       f->epoch!=c->bank_epoch||f->seq||f->ack||f->job||f->credit!=1||f->len!=28||
       fr_get32(f->payload)||fr_get16(f->payload+4)!=1||fr_get16(f->payload+6)||
       fr_get32(f->payload+8)!=FR_FEATURES||!fr_get32(f->payload+12)||
       fr_get32(f->payload+12)>FR_CAPACITY||fr_get32(f->payload+12)%FR_PAGE||
       fr_get16(f->payload+16)!=FR_BLOCK||fr_get16(f->payload+18)!=FR_OBJECTS||
       fr_get16(f->payload+20)!=c->bank||fr_get16(f->payload+22)!=FR_PEERS||
       fr_get32(f->payload+24)!=c->bank_epoch)return false;
    return true;
}
bool fr_client_begin(fr_client *c,uint8_t kind,const uint8_t *body,size_t n,uint32_t job){
    if(!c||c->pending||c->exhausted||!job||n>FR_PAYLOAD-4||(n&&!body)||
       kind<=FR_HELLO||kind>=FR_IDLE)return false;
    uint8_t p[FR_PAYLOAD];fr_put32(p,c->bank_epoch);if(n)memcpy(p+4,body,n);
    fr_frame f={.type=kind,.src=c->id,.dst=c->bank,.epoch=c->epoch,.seq=c->next,
        .ack=c->next-1,.job=job,.credit=1,.len=(uint16_t)(n+4),.payload=p};
    if(!fr_encode(c->request,&f))return false;
    c->pending=true;return true;
}
const uint8_t *fr_client_retry(const fr_client *c){return c&&c->pending?c->request:NULL;}
bool fr_client_accept(fr_client *c,const uint8_t *r,size_t n,fr_frame *f){
    fr_frame req;
    if(!c||!c->pending||!fr_decode(c->request,FR_SLOT,&req)||!fr_decode(r,n,f)||
       f->type!=FR_REPLY||f->src!=c->bank||f->dst!=c->id||f->epoch!=c->bank_epoch||
       f->seq!=c->next||f->ack!=c->next||f->job!=req.job||f->credit!=1||
       f->len<4||fr_get16(f->payload+2)||fr_get16(f->payload)>FR_UNSUPPORTED)return false;
    uint16_t status=fr_get16(f->payload),expected=4;
    if(!status){
        switch(req.type){
        case FR_ALLOC:
            if(req.len!=12||f->len!=16||!fr_get32(f->payload+4)||
               fr_get32(f->payload+4)>FR_OBJECTS||!fr_get32(f->payload+8)||
               fr_get32(f->payload+12)!=fr_get32(req.payload+4))return false;
            expected=16;break;
        case FR_READ:
            if(req.len!=20||!fr_get32(req.payload+16)||fr_get32(req.payload+16)>FR_BLOCK)return false;
            expected=(uint16_t)(4+fr_get32(req.payload+16));break;
        case FR_CRC:expected=8;break;
        case FR_STATUS:expected=16;break;
        case FR_FREE:case FR_WRITE:case FR_FILL:case FR_COPY:break;
        default:return false;
        }
    }
    if(f->len!=expected)return false;
    c->pending=false;
    if(c->next==UINT32_MAX)c->exhausted=true;else c->next++;
    return true;
}
