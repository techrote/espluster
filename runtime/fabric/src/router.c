#include "fabric.h"
#include <string.h>
static fr_route_cell *cell(fr_router *r,uint16_t id){
    if(!id)return NULL;
    for(unsigned i=0;i<FR_PEERS;i++)if(r->cells[i].client==id)return &r->cells[i];
    return NULL;
}
void fr_router_init(fr_router *r){memset(r,0,sizeof *r);r->online=true;}
bool fr_router_add(fr_router *r,fr_bank *b){
    if(!r||!b||!b->id||cell(r,b->id))return false;
    for(unsigned i=0;i<FR_BANKS;i++)if(r->banks[i]&&r->banks[i]->id==b->id)return false;
    for(unsigned i=0;i<FR_BANKS;i++)if(!r->banks[i]){r->banks[i]=b;return true;}
    return false;
}
bool fr_router_client(fr_router *r,uint16_t id){
    if(!r||!id||cell(r,id))return false;
    for(unsigned i=0;i<FR_BANKS;i++)if(r->banks[i]&&r->banks[i]->id==id)return false;
    for(unsigned i=0;i<FR_PEERS;i++)if(!r->cells[i].client){r->cells[i].client=id;return true;}
    return false;
}
bool fr_router_submit(fr_router *r,uint16_t ingress,const uint8_t *s,size_t n,uint64_t deadline){
    fr_frame f;fr_route_cell *c;
    if(!r||!r->online||!(c=cell(r,ingress))||c->state!=FR_ROUTE_FREE||
       !fr_decode(s,n,&f)||f.src!=ingress||f.type==FR_REPLY||f.type==FR_IDLE||
       deadline<=r->last_now)return false;
    bool found=false;for(unsigned i=0;i<FR_BANKS;i++)if(r->banks[i]&&r->banks[i]->id==f.dst)found=true;
    if(!found)return false;
    memcpy(c->slot,s,FR_SLOT);c->deadline=deadline;c->state=FR_ROUTE_QUEUED;return true;
}
bool fr_router_cancel(fr_router *r,uint16_t id){
    fr_route_cell *c=r?cell(r,id):NULL;
    if(!c||c->state!=FR_ROUTE_QUEUED)return false;
    c->state=FR_ROUTE_CANCELLED;return true;
}
bool fr_router_step(fr_router *r,uint64_t now){
    if(!r||now<r->last_now)return false;
    r->last_now=now;
    for(unsigned n=0;n<FR_PEERS;n++){
        unsigned i=(r->cursor+n)%FR_PEERS;fr_route_cell *c=&r->cells[i];
        if(c->state!=FR_ROUTE_QUEUED)continue;
        r->cursor=(uint8_t)((i+1)%FR_PEERS);
        if(now>=c->deadline){c->state=FR_ROUTE_EXPIRED;return true;}
        if(!r->online){c->state=FR_ROUTE_FAILED;return true;}
        uint16_t dst=fr_get16(c->slot+10);
        for(unsigned j=0;j<FR_BANKS;j++)if(r->banks[j]&&r->banks[j]->id==dst){
            if(fr_bank_exchange(r->banks[j],c->client,c->slot,FR_SLOT,r->reply)){
                memcpy(c->slot,r->reply,FR_SLOT);c->state=FR_ROUTE_REPLY;return true;
            }break;
        }
        c->state=FR_ROUTE_FAILED;return true;
    }return false;
}
enum fr_route_state fr_router_take(fr_router *r,uint16_t id,uint8_t out[FR_SLOT]){
    fr_route_cell *c=r?cell(r,id):NULL;
    if(!c)return FR_ROUTE_FREE;
    enum fr_route_state s=c->state;
    if(s==FR_ROUTE_REPLY){if(!out)return s;memcpy(out,c->slot,FR_SLOT);}
    if(s>=FR_ROUTE_REPLY)c->state=FR_ROUTE_FREE;
    return s;
}
