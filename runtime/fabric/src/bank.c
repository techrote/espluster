#include "fabric.h"
#include <string.h>
static fr_peer *peer(fr_bank *b,uint16_t id){
    for(unsigned i=0;i<FR_PEERS;i++)if(b->peers[i].id==id)return &b->peers[i];
    return NULL;
}
static void uninit(fr_bank *b,uint32_t base,uint32_t pages){
    for(uint32_t i=base/FR_PAGE;i<base/FR_PAGE+pages;i++)
        b->initialized[i/8]&=(uint8_t)~(1u<<(i%8));
}
static void release(fr_bank *b,fr_object *o){
    b->stats.used_pages-=o->pages;b->stats.live_objects--;o->live=false;
}
bool fr_bank_init(fr_bank *b,uint16_t id,uint32_t epoch,uint8_t *mem,uint32_t cap){
    if(!b||!id||!epoch||!mem||!cap||cap>FR_CAPACITY||cap%FR_PAGE)return false;
    memset(b,0,sizeof *b);b->id=id;b->epoch=epoch;b->memory=mem;b->capacity=cap;return true;
}
bool fr_bank_bind(fr_bank *b,uint16_t id,uint32_t epoch){
    if(!b||!id||id==b->id||!epoch)return false;
    fr_peer *p=peer(b,id);
    if(p){
        if(epoch<p->epoch)return false;
        if(epoch==p->epoch)return true; /* never reset sequence on same epoch */
        for(unsigned i=0;i<FR_OBJECTS;i++)if(b->objects[i].live&&b->objects[i].owner==id)
            release(b,&b->objects[i]);
    }else{
        for(unsigned i=0;i<FR_PEERS;i++)if(!b->peers[i].id){p=&b->peers[i];break;}
        if(!p)return false;
    }
    memset(p,0,sizeof *p);p->id=id;p->epoch=epoch;return true;
}
bool fr_bank_reset(fr_bank *b,uint32_t epoch){
    if(!b||epoch<=b->epoch)return false;
    memset(b->objects,0,sizeof b->objects);memset(b->initialized,0,sizeof b->initialized);
    for(unsigned i=0;i<FR_PEERS;i++){
        b->peers[i].last=0;
        memset(b->peers[i].request,0,FR_SLOT);memset(b->peers[i].reply,0,FR_SLOT);
    }
    memset(&b->stats,0,sizeof b->stats);b->epoch=epoch;return true;
}
void fr_bank_health(const fr_bank *b,fr_stats *out){if(b&&out)*out=b->stats;}
static fr_object *lookup(fr_bank *b,uint16_t owner,const uint8_t *p,enum fr_status *err){
    uint32_t id=fr_get32(p),gen=fr_get32(p+4);
    if(!id||id>FR_OBJECTS){*err=FR_BAD_HANDLE;return NULL;}
    fr_object *o=&b->objects[id-1];
    if(!o->live||gen!=o->generation){*err=FR_BAD_HANDLE;return NULL;}
    if(o->owner!=owner){*err=FR_DENIED;return NULL;}
    return o;
}
static bool span(const fr_object *o,uint32_t off,uint32_t n){
    return n&&n<=FR_BLOCK&&off<=o->size&&n<=o->size-off;
}
static bool initialized(const fr_bank *b,uint32_t page){
    return (b->initialized[page/8]&(1u<<(page%8)))!=0;
}
static void read_bytes(fr_bank *b,uint32_t addr,uint8_t *p,uint32_t n){
    while(n){
        uint32_t page=addr/FR_PAGE,k=FR_PAGE-addr%FR_PAGE;if(k>n)k=n;
        if(initialized(b,page))memcpy(p,b->memory+addr,k);else memset(p,0,k);
        p+=k;addr+=k;n-=k;
    }
}
static void write_bytes(fr_bank *b,uint32_t addr,const uint8_t *p,uint32_t n){
    while(n){
        uint32_t page=addr/FR_PAGE,k=FR_PAGE-addr%FR_PAGE;if(k>n)k=n;
        if(!initialized(b,page)){
            memset(b->memory+page*FR_PAGE,0,FR_PAGE);
            b->initialized[page/8]|=(uint8_t)(1u<<(page%8));
        }
        memcpy(b->memory+addr,p,k);p+=k;addr+=k;n-=k;
    }
}
static enum fr_status allocate(fr_bank *b,uint16_t owner,uint32_t size,uint32_t align,uint8_t *out){
    if(!size||size>b->capacity||!align||align>4096||(align&(align-1)))return FR_BAD_REQUEST;
    if(align<FR_PAGE)align=FR_PAGE;
    uint32_t pages=(size+FR_PAGE-1)/FR_PAGE,bytes=pages*FR_PAGE;
    unsigned slot=0;
    for(;slot<FR_OBJECTS;slot++)if(!b->objects[slot].live&&b->objects[slot].generation!=UINT32_MAX)break;
    if(slot==FR_OBJECTS)return FR_NO_SPACE;
    uint32_t pos=0;
    for(unsigned pass=0;pass<=FR_OBJECTS;pass++){
        pos=(pos+align-1)&~(align-1);
        if(pos>b->capacity||bytes>b->capacity-pos)return FR_NO_SPACE;
        uint32_t advance=pos;
        for(unsigned i=0;i<FR_OBJECTS;i++){
            fr_object *o=&b->objects[i];
            if(o->live&&pos<o->base+o->pages*FR_PAGE&&o->base<pos+bytes&&
               o->base+o->pages*FR_PAGE>advance)advance=o->base+o->pages*FR_PAGE;
        }
        if(advance!=pos){pos=advance;continue;}
        fr_object *o=&b->objects[slot];
        o->base=pos;o->size=size;o->pages=pages;o->generation++;o->owner=owner;o->live=true;
        uninit(b,pos,pages);b->stats.used_pages+=pages;b->stats.live_objects++;
        fr_put32(out,slot+1);fr_put32(out+4,o->generation);fr_put32(out+8,size);return FR_OK;
    }
    return FR_NO_SPACE;
}
static enum fr_status execute(fr_bank *b,const fr_frame *f,uint8_t *out,uint16_t *n){
    /* 4-byte destination epoch checked before entry. Output excludes status. */
    const uint8_t *p=f->payload+4;uint16_t len=(uint16_t)(f->len-4);
    enum fr_status err=FR_OK;fr_object *a,*z;uint32_t off,count,to;
    *n=0;
    switch(f->type){
    case FR_ALLOC:
        if(len!=8)return FR_BAD_REQUEST;
        err=allocate(b,f->src,fr_get32(p),fr_get32(p+4),out);
        if(err==FR_OK)*n=12;
        return err;
    case FR_FREE:
        if(len!=8)return FR_BAD_REQUEST;
        a=lookup(b,f->src,p,&err);if(!a)return err;
        release(b,a);return FR_OK;
    case FR_STATUS:
        if(len)return FR_BAD_REQUEST;
        fr_put32(out,b->stats.live_objects);fr_put32(out+4,b->stats.used_pages);
        fr_put32(out+8,b->capacity);*n=12;return FR_OK;
    case FR_READ:case FR_WRITE:case FR_FILL:case FR_CRC:
        if(len<16)return FR_BAD_REQUEST;
        off=fr_get32(p+8);count=fr_get32(p+12);
        if(!count||count>FR_BLOCK)return FR_BOUNDS;
        if((f->type==FR_WRITE&&len!=16+count)||(f->type==FR_FILL&&len!=17)||
           ((f->type==FR_READ||f->type==FR_CRC)&&len!=16))return FR_BAD_REQUEST;
        a=lookup(b,f->src,p,&err);if(!a)return err;
        if(!span(a,off,count))return FR_BOUNDS;
        if(f->type==FR_READ){
            read_bytes(b,a->base+off,out,count);*n=(uint16_t)count;b->stats.read_bytes+=count;
        }else if(f->type==FR_CRC){
            read_bytes(b,a->base+off,b->scratch,count);fr_put32(out,fr_crc32(b->scratch,count));*n=4;b->stats.read_bytes+=count;
        }else{
            const uint8_t *data=p+16;
            if(f->type==FR_FILL){memset(b->scratch,p[16],count);data=b->scratch;}
            write_bytes(b,a->base+off,data,count);b->stats.write_bytes+=count;
        }return FR_OK;
    case FR_COPY:
        if(len!=28)return FR_BAD_REQUEST;
        off=fr_get32(p+8);to=fr_get32(p+20);count=fr_get32(p+24);
        a=lookup(b,f->src,p,&err);if(!a)return err;
        z=lookup(b,f->src,p+12,&err);if(!z)return err;
        if(!span(a,off,count)||!span(z,to,count))return FR_BOUNDS;
        /* Snapshot before write gives overlap-safe within-bank copy. */
        read_bytes(b,a->base+off,b->scratch,count);write_bytes(b,z->base+to,b->scratch,count);
        b->stats.read_bytes+=count;b->stats.write_bytes+=count;return FR_OK;
    default:return FR_UNSUPPORTED;
    }
}
bool fr_bank_exchange(fr_bank *b,uint16_t ingress,const uint8_t *req,size_t n,uint8_t reply[FR_SLOT]){
    fr_frame f;fr_peer *p;
    /* ingress comes from provisioned physical/link identity, not wire src. */
    if(!b||!reply||!req)return false;
    /* Response encoding must not overwrite any part of the request before
     * it is cached for exact replay. Reject overlapping slot buffers. */
    uintptr_t rp=(uintptr_t)req, wp=(uintptr_t)reply;
    if((rp>wp?rp-wp:wp-rp)<FR_SLOT){b->stats.rejected++;return false;}
    if(!fr_decode(req,n,&f)||f.src!=ingress||f.dst!=b->id||
       !(p=peer(b,ingress))||f.epoch!=p->epoch||f.type==FR_REPLY){
        b->stats.rejected++;return false;
    }
    if(f.type==FR_IDLE){return false;} /* no service mutation, no reply */
    uint8_t payload[FR_PAYLOAD]={0};uint16_t body=0;enum fr_status err=FR_OK;
    if(f.type==FR_HELLO){
        if(f.seq||f.ack||f.job||f.len!=4||fr_get32(f.payload)||f.credit!=1){b->stats.rejected++;return false;}
        fr_put16(payload+4,1);fr_put16(payload+6,0);fr_put32(payload+8,FR_FEATURES);
        fr_put32(payload+12,b->capacity);fr_put16(payload+16,FR_BLOCK);
        fr_put16(payload+18,FR_OBJECTS);fr_put16(payload+20,b->id);fr_put16(payload+22,FR_PEERS);
        fr_put32(payload+24,b->epoch);body=24;
    }else{
        if(!f.seq||!f.job||f.credit!=1||f.len<4||fr_get32(f.payload)!=b->epoch){
            b->stats.rejected++;return false;
        }
        if(f.seq==p->last){
            if(memcmp(req,p->request,FR_SLOT)){b->stats.rejected++;return false;}
            memcpy(reply,p->reply,FR_SLOT);b->stats.replayed++;return true;
        }
        if(p->last==UINT32_MAX||f.seq!=p->last+1||f.ack!=p->last){
            b->stats.rejected++;return false;
        }
        err=execute(b,&f,payload+4,&body);
        if(err!=FR_OK)body=0;
    }
    fr_put16(payload,(uint16_t)err);
    fr_frame r={.type=FR_REPLY,.src=b->id,.dst=f.src,.epoch=b->epoch,
        .seq=f.seq,.ack=f.seq,.job=f.job,.credit=1,.len=(uint16_t)(4+body),.payload=payload};
    if(!fr_encode(reply,&r))return false; /* validated fixed schema; cannot fail */
    if(f.type!=FR_HELLO){
        memcpy(p->request,req,FR_SLOT);memcpy(p->reply,reply,FR_SLOT);
        p->last=f.seq;b->stats.accepted++;
    }
    return true;
}
