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
bool fr_bank_init_backend(fr_bank *b,uint16_t id,uint32_t epoch,
                          const fr_storage *storage,uint32_t cap){
    if(!b||!id||!epoch||!storage||!storage->read||!storage->write||
       !cap||cap>FR_CAPACITY||cap%FR_PAGE)return false;
    fr_storage copy=*storage;
    memset(b,0,sizeof *b);b->id=id;b->epoch=epoch;b->capacity=cap;
    b->storage=copy;return true;
}
void fr_bank_quarantine(fr_bank *b){
    if(b){if(!b->io_failed)b->io_failures++;b->io_failed=true;}
}
void fr_bank_set_extension(fr_bank *b,void *ctx,fr_bank_extension_fn extension,
                           fr_bank_admission_fn admission){
    if(b){b->extension_ctx=ctx;b->extension=extension;b->admission=admission;}
}
bool fr_bank_bind(fr_bank *b,uint16_t id,uint32_t epoch){
    if(!b||!id||id==b->id||!epoch)return false;
    fr_peer *p=peer(b,id);
    if(p){
        if(epoch<p->epoch)return false;
        if(epoch==p->epoch)return true; /* never reset sequence on same epoch */
        for(unsigned i=0;i<FR_OBJECTS;i++)
            if(b->objects[i].live&&b->objects[i].owner==id&&b->objects[i].borrows)return false;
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
    for(unsigned i=0;i<FR_OBJECTS;i++)if(b->objects[i].live&&b->objects[i].borrows)return false;
    memset(b->objects,0,sizeof b->objects);memset(b->initialized,0,sizeof b->initialized);
    for(unsigned i=0;i<FR_PEERS;i++){
        b->peers[i].last=0;
        memset(b->peers[i].request,0,FR_SLOT);memset(b->peers[i].reply,0,FR_SLOT);
    }
    memset(&b->stats,0,sizeof b->stats);b->epoch=epoch;return true;
}
bool fr_bank_recover(fr_bank *b,uint32_t epoch,bool drained,bool admitted){
    if(!b||!drained||!admitted||!fr_bank_reset(b,epoch))return false;
    b->io_failed=false;return true;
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
static bool storage_read(fr_bank *b,uint32_t addr,uint8_t *p,uint32_t n){
    if(b->io_failed)return false;
    if(b->storage.read){
        if(!b->storage.read(b->storage.ctx,addr,p,n)){fr_bank_quarantine(b);return false;}
    }else memcpy(p,b->memory+addr,n);
    return true;
}
static bool storage_write(fr_bank *b,uint32_t addr,const uint8_t *p,uint32_t n){
    if(b->io_failed)return false;
    if(b->storage.write){
        if(!b->storage.write(b->storage.ctx,addr,p,n)){fr_bank_quarantine(b);return false;}
    }else memcpy(b->memory+addr,p,n);
    return true;
}
static bool read_bytes(fr_bank *b,uint32_t addr,uint8_t *p,uint32_t n){
    while(n){
        uint32_t page=addr/FR_PAGE,k=FR_PAGE-addr%FR_PAGE;if(k>n)k=n;
        if(initialized(b,page)){if(!storage_read(b,addr,p,k))return false;}
        else memset(p,0,k);
        p+=k;addr+=k;n-=k;
    }
    return true;
}
static bool write_bytes(fr_bank *b,uint32_t addr,const uint8_t *p,uint32_t n){
    static const uint8_t zero[FR_PAGE]={0};
    while(n){
        uint32_t page=addr/FR_PAGE,k=FR_PAGE-addr%FR_PAGE;if(k>n)k=n;
        if(!initialized(b,page)){
            if(!storage_write(b,page*FR_PAGE,zero,FR_PAGE))return false;
            b->initialized[page/8]|=(uint8_t)(1u<<(page%8));
        }
        if(!storage_write(b,addr,p,k))return false;
        p+=k;addr+=k;n-=k;
    }
    return true;
}
static fr_object *local_object(fr_bank *b,uint16_t owner,uint32_t epoch,
                                fr_handle h,enum fr_status *err){
    if(!b||!owner||!epoch){*err=FR_BAD_REQUEST;return NULL;}
    if(epoch!=b->epoch||!peer(b,owner)){*err=FR_DENIED;return NULL;}
    if(b->io_failed){*err=FR_IO_ERROR;return NULL;}
    uint8_t key[8];fr_put32(key,h.id);fr_put32(key+4,h.generation);
    return lookup(b,owner,key,err);
}
enum fr_status fr_bank_local_info(fr_bank *b,uint16_t owner,uint32_t epoch,
                                  fr_handle h,uint32_t *size){
    enum fr_status err=FR_OK;
    if(!size)return FR_BAD_REQUEST;
    fr_object *o=local_object(b,owner,epoch,h,&err);
    if(!o)return err;
    *size=o->size;return FR_OK;
}
enum fr_status fr_bank_local_drop(fr_bank *b,uint16_t owner,uint32_t epoch,fr_handle h){
    if(!b||!owner||!epoch)return FR_BAD_REQUEST;
    if(epoch!=b->epoch||!peer(b,owner))return FR_DENIED;
    uint8_t key[8];fr_put32(key,h.id);fr_put32(key+4,h.generation);
    enum fr_status err=FR_OK;fr_object *o=lookup(b,owner,key,&err);
    if(!o)return err;
    if(o->borrows)return FR_DENIED;
    release(b,o);return FR_OK;
}
enum fr_status fr_bank_local_writable(fr_bank *b,uint16_t owner,uint32_t epoch,
                                     fr_handle h,uint32_t *size){
    enum fr_status err=FR_OK;
    if(!size)return FR_BAD_REQUEST;
    fr_object *o=local_object(b,owner,epoch,h,&err);
    if(!o)return err;
    if(o->sealed||o->borrows)return FR_DENIED;
    *size=o->size;return FR_OK;
}
enum fr_status fr_bank_local_seal(fr_bank *b,uint16_t owner,uint32_t epoch,fr_handle h){
    enum fr_status err=FR_OK;
    fr_object *o=local_object(b,owner,epoch,h,&err);
    if(!o)return err;
    if(o->borrows)return FR_DENIED;
    o->sealed=true;return FR_OK;
}
enum fr_status fr_bank_local_acquire(fr_bank *b,uint16_t owner,uint32_t epoch,fr_handle h){
    enum fr_status err=FR_OK;
    fr_object *o=local_object(b,owner,epoch,h,&err);
    if(!o)return err;
    if(!o->sealed||o->borrows==UINT32_MAX)return FR_DENIED;
    o->borrows++;return FR_OK;
}
enum fr_status fr_bank_local_retire(fr_bank *b,uint16_t owner,uint32_t epoch,fr_handle h){
    /* A quarantined backend can still retire a proven external borrow. */
    if(!b||!owner||!epoch)return FR_BAD_REQUEST;
    if(epoch!=b->epoch||!peer(b,owner))return FR_DENIED;
    uint8_t key[8];fr_put32(key,h.id);fr_put32(key+4,h.generation);
    enum fr_status err=FR_OK;fr_object *o=lookup(b,owner,key,&err);
    if(!o)return err;
    if(!o->borrows)return FR_DENIED;
    o->borrows--;return FR_OK;
}
enum fr_status fr_bank_local_read(fr_bank *b,uint16_t owner,uint32_t epoch,
                                  fr_handle h,uint32_t off,uint8_t *out,uint32_t n){
    enum fr_status err=FR_OK;
    if(!out)return FR_BAD_REQUEST;
    fr_object *o=local_object(b,owner,epoch,h,&err);
    if(!o)return err;
    if(!span(o,off,n))return FR_BOUNDS;
    if(!read_bytes(b,o->base+off,out,n)){
        memset(out,0,n);return FR_IO_ERROR;
    }
    b->stats.read_bytes+=n;return FR_OK;
}
enum fr_status fr_bank_local_write(fr_bank *b,uint16_t owner,uint32_t epoch,
                                   fr_handle h,uint32_t off,const uint8_t *in,uint32_t n){
    enum fr_status err=FR_OK;
    if(!in)return FR_BAD_REQUEST;
    fr_object *o=local_object(b,owner,epoch,h,&err);
    if(!o)return err;
    if(o->sealed||o->borrows)return FR_DENIED;
    if(!span(o,off,n))return FR_BOUNDS;
    if(!write_bytes(b,o->base+off,in,n))return FR_IO_ERROR;
    b->stats.write_bytes+=n;return FR_OK;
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
        o->sealed=false;o->borrows=0;
        uninit(b,pos,pages);b->stats.used_pages+=pages;b->stats.live_objects++;
        fr_put32(out,slot+1);fr_put32(out+4,o->generation);fr_put32(out+8,size);return FR_OK;
    }
    return FR_NO_SPACE;
}
enum fr_status fr_bank_local_alloc(fr_bank *b,uint16_t owner,uint32_t epoch,
                                  uint32_t size,uint32_t align,fr_handle *out){
    if(!b||!out||!owner||!epoch)return FR_BAD_REQUEST;
    if(epoch!=b->epoch||!peer(b,owner))return FR_DENIED;
    if(b->io_failed)return FR_IO_ERROR;
    uint8_t result[12];enum fr_status err=allocate(b,owner,size,align,result);
    if(err==FR_OK){out->id=fr_get32(result);out->generation=fr_get32(result+4);}
    return err;
}
static enum fr_status execute(fr_bank *b,const fr_frame *f,uint8_t *out,uint16_t *n){
    /* 4-byte destination epoch checked before entry. Output excludes status. */
    const uint8_t *p=f->payload+4;uint16_t len=(uint16_t)(f->len-4);
    enum fr_status err=FR_OK;fr_object *a,*z;uint32_t off,count,to;
    *n=0;
    if(b->io_failed&&f->type!=FR_STATUS&&
       !(f->type>=0x89u&&f->type<=0x8du&&b->extension))return FR_IO_ERROR;
    if(b->admission){
        enum fr_status admitted=b->admission(b->extension_ctx,f);
        if(admitted!=FR_OK)return admitted;
    }
    switch(f->type){
    case FR_ALLOC:
        if(len!=8)return FR_BAD_REQUEST;
        err=allocate(b,f->src,fr_get32(p),fr_get32(p+4),out);
        if(err==FR_OK)*n=12;
        return err;
    case FR_FREE:
        if(len!=8)return FR_BAD_REQUEST;
        a=lookup(b,f->src,p,&err);if(!a)return err;
        if(a->borrows)return FR_DENIED;
        release(b,a);return FR_OK;
    case FR_STATUS:
        if(len)return FR_BAD_REQUEST;
        if(b->io_failed)return FR_IO_ERROR;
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
            if(!read_bytes(b,a->base+off,out,count))return FR_IO_ERROR;
            *n=(uint16_t)count;b->stats.read_bytes+=count;
        }else if(f->type==FR_CRC){
            if(!read_bytes(b,a->base+off,b->scratch,count))return FR_IO_ERROR;
            fr_put32(out,fr_crc32(b->scratch,count));*n=4;b->stats.read_bytes+=count;
        }else{
            if(a->sealed||a->borrows)return FR_DENIED;
            const uint8_t *data=p+16;
            if(f->type==FR_FILL){memset(b->scratch,p[16],count);data=b->scratch;}
            if(!write_bytes(b,a->base+off,data,count))return FR_IO_ERROR;
            b->stats.write_bytes+=count;
        }return FR_OK;
    case FR_COPY:
        if(len!=28)return FR_BAD_REQUEST;
        off=fr_get32(p+8);to=fr_get32(p+20);count=fr_get32(p+24);
        a=lookup(b,f->src,p,&err);if(!a)return err;
        z=lookup(b,f->src,p+12,&err);if(!z)return err;
        if(z->sealed||z->borrows)return FR_DENIED;
        if(!span(a,off,count)||!span(z,to,count))return FR_BOUNDS;
        /* Snapshot before write gives overlap-safe within-bank copy. */
        if(!read_bytes(b,a->base+off,b->scratch,count)||
           !write_bytes(b,z->base+to,b->scratch,count))return FR_IO_ERROR;
        b->stats.read_bytes+=count;b->stats.write_bytes+=count;return FR_OK;
    default:
        if(f->type>=0x89u&&f->type<=0x8du&&b->extension){
            err=b->extension(b->extension_ctx,f,out,n);
            if(*n>FR_PAYLOAD-4u){*n=0;return FR_BAD_REQUEST;}
            return err;
        }
        return FR_UNSUPPORTED;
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
