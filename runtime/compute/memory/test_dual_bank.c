/* Bounded host coordination model, not an on-wire peer protocol or DMA driver.
 * Two RP bank models and two authorized client sessions use existing ESPL
 * READ/WRITE operations. A private provisional destination becomes publishable
 * only after full readback CRC and epoch/generation revalidation. */
#include "fabric.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { DATA_BYTES=4097, BANK_BYTES=8192, RPC_DEADLINE=100 };
enum fault { NO_FAULT, QUEUE_FULL, CORRUPT_CHUNK, PEER_STALL,
             RESET_DURING_COPY, RESET_BEFORE_COMMIT, RESET_BEFORE_RETIRE };
enum phase { COPYING_READ, COPYING_WRITE, VERIFYING, PREPARED,
             COMMITTED, RETIRED, ABORTED };
enum failure { FAILURE_NONE, FAILURE_EPOCH, FAILURE_RPC, FAILURE_CRC };
static unsigned assertions;
#define CHECK(x) do{assertions++;if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
typedef struct {
    bool frozen;
    uint16_t owner;
} source_lock;
typedef struct {
    fr_bank banks[2];
    fr_client clients[2];
    fr_router router;
    uint8_t memory[2][BANK_BYTES], original[DATA_BYTES];
    uint8_t reply[2][FR_SLOT];
    uint64_t now, wire_bytes, rpcs;
    uint32_t job, queue_rejections, background_completed;
    enum fault fault;
    bool injected, lost_reply;
    source_lock lock;
} fixture;
typedef struct {
    uint16_t bank,owner;
    uint32_t bank_epoch,client_epoch,length,crc;
    fr_handle handle;
} published_object;
typedef struct {
    fixture *f;
    fr_handle source,destination;
    uint32_t source_epoch,destination_epoch,source_client_epoch,destination_client_epoch;
    uint32_t copied,verified,staged,source_crc,destination_crc,expected_crc;
    uint8_t staging[FR_BLOCK];
    enum phase phase;
    enum failure failure;
    bool published,destination_dropped;
    published_object output;
} handoff;
static fixture test_fixture;

static uint32_t crc_update(uint32_t crc,const uint8_t *p,uint32_t n){
    for(uint32_t i=0;i<n;i++){
        crc^=p[i];
        for(unsigned bit=0;bit<8;bit++)crc=(crc>>1)^(UINT32_C(0xedb88320)&(0u-(crc&1u)));
    }
    return crc;
}
static void handle_bytes(uint8_t *p,fr_handle h){fr_put32(p,h.id);fr_put32(p+4,h.generation);}
static enum fr_status admission(void *ctx,const fr_frame *request){
    source_lock *lock=ctx;
    if(lock->frozen&&request->src==lock->owner&&
       (request->type==FR_WRITE||request->type==FR_FILL||
        request->type==FR_COPY||request->type==FR_FREE))return FR_DENIED;
    return FR_OK;
}
static fr_route_cell *route(fixture *f,unsigned endpoint){
    for(unsigned i=0;i<FR_PEERS;i++)
        if(f->router.cells[i].client==f->clients[endpoint].id)return &f->router.cells[i];
    CHECK(false);return NULL;
}
static void pump(fixture *f,unsigned endpoint){
    for(unsigned i=0;i<FR_PEERS&&route(f,endpoint)->state==FR_ROUTE_QUEUED;i++)
        CHECK(fr_router_step(&f->router,++f->now));
    CHECK(route(f,endpoint)->state!=FR_ROUTE_QUEUED);
}
static enum fr_status take_reply(fixture *f,unsigned endpoint,fr_frame *frame){
    CHECK(fr_router_take(&f->router,f->clients[endpoint].id,f->reply[endpoint])==FR_ROUTE_REPLY);
    CHECK(fr_client_accept(&f->clients[endpoint],f->reply[endpoint],FR_SLOT,frame));
    f->rpcs++;f->wire_bytes+=2u*FR_SLOT;
    return (enum fr_status)fr_get16(frame->payload);
}
/* Returns false for a deliberately lost result after the destination WRITE
 * executed. The original client request remains pending until explicit drain. */
static bool rpc(fixture *f,unsigned endpoint,uint8_t kind,const uint8_t *body,
                uint32_t bytes,fr_frame *response,bool inject){
    fr_client *c=&f->clients[endpoint];
    CHECK(fr_client_begin(c,kind,body,bytes,++f->job));
    CHECK(fr_router_submit(&f->router,c->id,fr_client_retry(c),FR_SLOT,f->now+RPC_DEADLINE));
    bool background=false;
    if(inject&&endpoint==1&&kind==FR_WRITE&&f->fault==QUEUE_FULL&&!f->injected){
        f->injected=true;
        /* A full per-client cell must not be overwritten, even by a retry. */
        CHECK(!fr_router_submit(&f->router,c->id,fr_client_retry(c),FR_SLOT,f->now+RPC_DEADLINE));
        f->queue_rejections++;
        CHECK(!memcmp(route(f,endpoint)->slot,fr_client_retry(c),FR_SLOT));
        CHECK(!fr_client_begin(c,FR_STATUS,NULL,0,++f->job));
        /* Another client can still enqueue and complete work fairly. */
        fr_client *other=&f->clients[0];
        CHECK(fr_client_begin(other,FR_STATUS,NULL,0,++f->job));
        CHECK(fr_router_submit(&f->router,other->id,fr_client_retry(other),FR_SLOT,f->now+RPC_DEADLINE));
        background=true;
    }
    pump(f,endpoint);
    if(inject&&endpoint==1&&kind==FR_WRITE&&f->fault==PEER_STALL&&
       fr_get32(body+8)>=FR_BLOCK&&!f->injected){
        f->injected=true;f->lost_reply=true;
        CHECK(route(f,endpoint)->state==FR_ROUTE_REPLY);
        f->now+=RPC_DEADLINE+1u;
        return false;
    }
    enum fr_status status=take_reply(f,endpoint,response);
    if(background){
        fr_frame other;pump(f,0);
        CHECK(take_reply(f,0,&other)==FR_OK);
        f->background_completed++;
    }
    return status==FR_OK;
}
static fr_handle allocate(fixture *f,unsigned endpoint,uint32_t bytes){
    uint8_t body[8];fr_put32(body,bytes);fr_put32(body+4,FR_PAGE);
    fr_frame response;CHECK(rpc(f,endpoint,FR_ALLOC,body,sizeof body,&response,false));
    fr_handle h={fr_get32(response.payload+4),fr_get32(response.payload+8)};
    return h;
}
static void populate(fixture *f,fr_handle source){
    uint8_t body[16+FR_BLOCK];handle_bytes(body,source);
    for(uint32_t off=0;off<DATA_BYTES;){
        uint32_t n=DATA_BYTES-off;if(n>FR_BLOCK)n=FR_BLOCK;
        fr_put32(body+8,off);fr_put32(body+12,n);memcpy(body+16,f->original+off,n);
        fr_frame response;CHECK(rpc(f,0,FR_WRITE,body,16+n,&response,false));off+=n;
    }
}
static void assert_source(const handoff *h){
    fixture *f=h->f;uint8_t actual[FR_BLOCK];
    for(uint32_t off=0;off<DATA_BYTES;){
        uint32_t n=DATA_BYTES-off;if(n>FR_BLOCK)n=FR_BLOCK;
        CHECK(fr_bank_local_read(&f->banks[0],f->clients[0].id,h->source_epoch,
                                 h->source,off,actual,n)==FR_OK);
        CHECK(!memcmp(actual,f->original+off,n));off+=n;
    }
}
static bool current(const handoff *h){
    fixture *f=h->f;uint32_t a=0,b=0;
    return f->banks[0].epoch==h->source_epoch&&f->banks[1].epoch==h->destination_epoch&&
        f->clients[0].epoch==h->source_client_epoch&&f->clients[1].epoch==h->destination_client_epoch&&
        fr_bank_local_info(&f->banks[0],f->clients[0].id,h->source_epoch,h->source,&a)==FR_OK&&
        fr_bank_local_info(&f->banks[1],f->clients[1].id,h->destination_epoch,h->destination,&b)==FR_OK&&
        a==DATA_BYTES&&b==DATA_BYTES;
}
static void abort_handoff(handoff *h,enum failure reason){
    fixture *f=h->f;
    /* A real driver must separately prove DMA/bus ownership returned. Here the
     * bounded router has no DMA; terminal reply/failed states prove drain. */
    if(f->clients[1].pending){
        pump(f,1);fr_frame late;
        if(route(f,1)->state==FR_ROUTE_REPLY)CHECK(take_reply(f,1,&late)==FR_OK);
        else CHECK(fr_router_take(&f->router,f->clients[1].id,f->reply[1])>=FR_ROUTE_FAILED);
    }
    enum fr_status status=fr_bank_local_drop(&f->banks[1],f->clients[1].id,
                                            h->destination_epoch,h->destination);
    h->destination_dropped=status==FR_OK;
    CHECK(status==FR_OK||status==FR_DENIED||status==FR_BAD_HANDLE||status==FR_IO_ERROR);
    h->failure=reason;h->phase=ABORTED;h->published=false;h->staged=0;
    f->lock.frozen=false;
}
static void start(handoff *h,fixture *f,enum fault fault){
    memset(f,0,sizeof *f);memset(h,0,sizeof *h);f->fault=fault;h->f=f;
    CHECK(fr_bank_init(&f->banks[0],101,100,f->memory[0],BANK_BYTES));
    CHECK(fr_bank_init(&f->banks[1],102,200,f->memory[1],BANK_BYTES));
    CHECK(fr_bank_bind(&f->banks[0],1,11));CHECK(fr_bank_bind(&f->banks[1],2,22));
    CHECK(fr_client_init(&f->clients[0],1,101,11,100));
    CHECK(fr_client_init(&f->clients[1],2,102,22,200));
    fr_router_init(&f->router);
    CHECK(fr_router_add(&f->router,&f->banks[0]));CHECK(fr_router_add(&f->router,&f->banks[1]));
    CHECK(fr_router_client(&f->router,1));CHECK(fr_router_client(&f->router,2));
    for(uint32_t i=0;i<DATA_BYTES;i++)f->original[i]=(uint8_t)(i*73u+(i>>3));
    h->source=allocate(f,0,DATA_BYTES);populate(f,h->source);
    f->lock.owner=1;f->lock.frozen=true;
    fr_bank_set_extension(&f->banks[0],&f->lock,NULL,admission);
    h->destination=allocate(f,1,DATA_BYTES);
    h->source_epoch=100;h->destination_epoch=200;
    h->source_client_epoch=11;h->destination_client_epoch=22;
    h->source_crc=UINT32_MAX;h->destination_crc=UINT32_MAX;
    h->expected_crc=fr_crc32(f->original,DATA_BYTES);h->phase=COPYING_READ;
    /* A source-owner write is refused while the manual transfer owns its
     * read lease. Local trusted kernels must honor the same serialization. */
    uint8_t mutate[17];handle_bytes(mutate,h->source);fr_put32(mutate+8,0);
    fr_put32(mutate+12,1);mutate[16]=0xff;fr_frame denied;
    CHECK(!rpc(f,0,FR_FILL,mutate,sizeof mutate,&denied,false));
    CHECK(fr_get16(denied.payload)==FR_DENIED);
    f->rpcs=0;f->wire_bytes=0;
    assert_source(h);
}
static void tick(handoff *h){
    fixture *f=h->f;uint8_t body[16+FR_BLOCK];fr_frame response;
    if(!current(h)){abort_handoff(h,FAILURE_EPOCH);return;}
    if(h->phase==COPYING_READ){
        uint32_t n=DATA_BYTES-h->copied;if(n>FR_BLOCK)n=FR_BLOCK;
        handle_bytes(body,h->source);fr_put32(body+8,h->copied);fr_put32(body+12,n);
        if(!rpc(f,0,FR_READ,body,16,&response,true)){abort_handoff(h,FAILURE_RPC);return;}
        memcpy(h->staging,response.payload+4,n);
        h->source_crc=crc_update(h->source_crc,h->staging,n);
        h->staged=n;h->phase=COPYING_WRITE;
    }else if(h->phase==COPYING_WRITE){
        handle_bytes(body,h->destination);fr_put32(body+8,h->copied);fr_put32(body+12,h->staged);
        memcpy(body+16,h->staging,h->staged);
        if(f->fault==CORRUPT_CHUNK&&h->copied>=FR_BLOCK&&!f->injected){
            body[16]^=1;f->injected=true; /* encoded frame CRC remains valid */
        }
        if(!rpc(f,1,FR_WRITE,body,16+h->staged,&response,true)){abort_handoff(h,FAILURE_RPC);return;}
        h->copied+=h->staged;h->staged=0;
        if(h->copied==DATA_BYTES){
            CHECK((~h->source_crc)==h->expected_crc);h->phase=VERIFYING;
        }else h->phase=COPYING_READ;
    }else if(h->phase==VERIFYING){
        uint32_t n=DATA_BYTES-h->verified;if(n>FR_BLOCK)n=FR_BLOCK;
        handle_bytes(body,h->destination);fr_put32(body+8,h->verified);fr_put32(body+12,n);
        if(!rpc(f,1,FR_READ,body,16,&response,true)){abort_handoff(h,FAILURE_RPC);return;}
        memcpy(h->staging,response.payload+4,n);
        h->destination_crc=crc_update(h->destination_crc,h->staging,n);h->verified+=n;
        if(h->verified==DATA_BYTES){
            if((~h->destination_crc)!=h->expected_crc)abort_handoff(h,FAILURE_CRC);
            else h->phase=PREPARED;
        }
    }else CHECK(false);
}
static bool commit_handoff(handoff *h){
    if(h->phase!=PREPARED)return false;
    if(!current(h)){abort_handoff(h,FAILURE_EPOCH);return false;}
    CHECK(h->verified==DATA_BYTES&&(~h->destination_crc)==h->expected_crc);
    fixture *f=h->f;
    h->output=(published_object){f->banks[1].id,f->clients[1].id,h->destination_epoch,
        h->destination_client_epoch,DATA_BYTES,h->expected_crc,h->destination};
    h->published=true;h->phase=COMMITTED;return true;
}
static bool retire_source(handoff *h){
    if(h->phase!=COMMITTED||!h->published)return false;
    if(!current(h)){abort_handoff(h,FAILURE_EPOCH);return false;}
    CHECK(fr_bank_local_drop(&h->f->banks[0],h->f->clients[0].id,
                              h->source_epoch,h->source)==FR_OK);
    h->f->lock.frozen=false;h->phase=RETIRED;return true;
}
static void prove_reset_aba(handoff *h){
    fixture *f=h->f;
    CHECK(fr_client_init(&f->clients[1],2,102,22,f->banks[1].epoch));
    fr_handle fresh=allocate(f,1,DATA_BYTES);
    /* Same numeric handle after bank reset; epoch is essential. */
    CHECK(fresh.id==h->destination.id&&fresh.generation==h->destination.generation);
    CHECK(fr_bank_local_drop(&f->banks[1],2,h->destination_epoch,h->destination)==FR_DENIED);
    uint32_t size=0;
    CHECK(fr_bank_local_info(&f->banks[1],2,f->banks[1].epoch,fresh,&size)==FR_OK);
    CHECK(size==DATA_BYTES);
    CHECK(fr_bank_local_drop(&f->banks[1],2,f->banks[1].epoch,fresh)==FR_OK);
}
static void scenario(enum fault fault){
    fixture *f=&test_fixture;handoff h;start(&h,f,fault);
    CHECK(!retire_source(&h));CHECK(!commit_handoff(&h));
    unsigned ticks=0;
    while(h.phase<=VERIFYING){
        CHECK(++ticks<=24);assert_source(&h);tick(&h);
        if(fault==RESET_DURING_COPY&&h.copied==2u*FR_BLOCK&&!f->injected){
            f->injected=true;CHECK(fr_bank_reset(&f->banks[1],201));
        }
    }
    assert_source(&h);
    if(fault==RESET_BEFORE_COMMIT){
        CHECK(h.phase==PREPARED);CHECK(fr_bank_reset(&f->banks[1],201));
        CHECK(!commit_handoff(&h));
    }else if(fault==NO_FAULT||fault==QUEUE_FULL||fault==RESET_BEFORE_RETIRE){
        CHECK(h.phase==PREPARED&&!h.published);CHECK(!retire_source(&h));
        CHECK(commit_handoff(&h));assert_source(&h);
        CHECK(h.output.bank==102&&h.output.bank_epoch==200&&h.output.client_epoch==22&&
              h.output.owner==2&&h.output.length==DATA_BYTES&&h.output.crc==h.expected_crc);
        if(fault==RESET_BEFORE_RETIRE){
            CHECK(fr_bank_reset(&f->banks[1],201));CHECK(!retire_source(&h));assert_source(&h);
        }else{
            CHECK(retire_source(&h));uint32_t size=0;
            CHECK(fr_bank_local_info(&f->banks[0],1,100,h.source,&size)==FR_BAD_HANDLE);
            CHECK(fr_bank_local_info(&f->banks[1],2,200,h.destination,&size)==FR_OK);
            CHECK(size==DATA_BYTES&&h.phase==RETIRED&&h.published);
            CHECK(fr_bank_local_drop(&f->banks[1],2,200,h.destination)==FR_OK);
            CHECK(f->rpcs==(fault==QUEUE_FULL?16u:15u));
            printf("handoff %s: %u dataset bytes; %u staging bytes; %" PRIu64
                   " request/reply pairs; %" PRIu64 " fixed-slot wire bytes (host model)\n",
                   fault==QUEUE_FULL?"queue-pressure":"normal",DATA_BYTES,FR_BLOCK,f->rpcs,f->wire_bytes);
        }
    }
    if(fault==QUEUE_FULL)CHECK(f->queue_rejections==1&&f->background_completed==1);
    if(fault==CORRUPT_CHUNK||fault==PEER_STALL||fault==RESET_DURING_COPY||
       fault==RESET_BEFORE_COMMIT||fault==RESET_BEFORE_RETIRE){
        CHECK(h.phase==ABORTED&&!h.published);assert_source(&h);
        if(fault==CORRUPT_CHUNK)CHECK(h.failure==FAILURE_CRC&&h.destination_dropped);
        if(fault==PEER_STALL){
            CHECK(h.failure==FAILURE_RPC&&h.destination_dropped&&f->lost_reply);
            CHECK(f->banks[1].stats.write_bytes>=2u*FR_BLOCK);
            CHECK(!f->clients[1].pending); /* late reply consumed after proven drain */
        }
        if(fault==RESET_DURING_COPY||fault==RESET_BEFORE_COMMIT||fault==RESET_BEFORE_RETIRE){
            CHECK(h.failure==FAILURE_EPOCH&&!h.destination_dropped);prove_reset_aba(&h);
        }
        CHECK(fr_bank_local_drop(&f->banks[0],1,100,h.source)==FR_OK);
    }
    CHECK(f->banks[0].stats.live_objects==0&&f->banks[1].stats.live_objects==0);
    CHECK(!f->banks[0].io_failed&&!f->banks[1].io_failed);
}
int main(void){
    for(unsigned f=NO_FAULT;f<=RESET_BEFORE_RETIRE;f++)scenario((enum fault)f);
    printf("dual-bank explicit handoff: %u assertions PASS; seven deterministic cases; no hardware timing claim\n",assertions);
    return 0;
}
