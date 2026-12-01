/* Deterministic host fabric evaluator. No physical timing or throughput. */
#include "fabric.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define MUST(x) do{if(!(x)){fprintf(stderr,"eval failed line %d: %s\n",__LINE__,#x);exit(1);}}while(0)
enum { WORK=65536, CHUNK=960 };
static fr_bank banks[FR_BANKS];static fr_router router;
static fr_client clients[FR_PEERS];static fr_handle handles[FR_PEERS];
static uint8_t *mem[FR_BANKS];
static uint8_t body[FR_PAYLOAD],reply[FR_SLOT];
static uint64_t ticks,logical_write,logical_read,wire_slots,retries;
static unsigned hist[FR_PEERS+1],counts[FR_PEERS];
static fr_frame response;
static uint8_t pattern(unsigned client,uint32_t i){return (uint8_t)((i*37u+(i>>8)*13u+client*71u)^((i>>5)+client));}
static void fields(fr_handle h,uint32_t off,uint32_t n){
    fr_put32(body,h.id);fr_put32(body+4,h.generation);fr_put32(body+8,off);fr_put32(body+12,n);
}
static void dispatch(unsigned idx,bool routed,bool lose){
    fr_client *c=&clients[idx];fr_bank *b=&banks[c->bank-100];
    uint64_t start=ticks;
    if(routed){
        MUST(fr_router_submit(&router,c->id,c->request,FR_SLOT,ticks+FR_PEERS+2));
        MUST(fr_router_step(&router,++ticks));
        MUST(fr_router_take(&router,c->id,reply)==FR_ROUTE_REPLY);
    }else {ticks++;MUST(fr_bank_exchange(b,c->id,c->request,FR_SLOT,reply));}
    wire_slots+=2; /* request and later reply model slots, no wire time claim */
    if(lose){ /* execute once, discard reply, exact duplicate replay */
        retries++;
        if(routed){
            MUST(fr_router_submit(&router,c->id,c->request,FR_SLOT,ticks+FR_PEERS+2));
            MUST(fr_router_step(&router,++ticks));
            MUST(fr_router_take(&router,c->id,reply)==FR_ROUTE_REPLY);
        }else{ticks++;MUST(fr_bank_exchange(b,c->id,c->request,FR_SLOT,reply));}
        wire_slots+=2;
    }
    MUST(fr_client_accept(c,reply,FR_SLOT,&response));MUST(fr_get16(response.payload)==FR_OK);counts[idx]++;
    unsigned dt=(unsigned)(ticks-start);MUST(dt>0&&dt<=FR_PEERS);hist[dt]++;
}
static void op(unsigned i,uint8_t kind,size_t len,bool routed,bool lose){
    fr_client *c=&clients[i];MUST(fr_client_begin(c,kind,body,len,c->next));dispatch(i,routed,lose);
}
static void profile(const char *name,unsigned nb,bool routed,bool comma){
    unsigned nc=nb*2;MUST(nc<=FR_PEERS);
    ticks=logical_write=logical_read=wire_slots=retries=0;
    memset(hist,0,sizeof hist);memset(counts,0,sizeof counts);fr_router_init(&router);
    for(unsigned i=0;i<nb;i++){
        mem[i]=malloc(FR_CAPACITY);MUST(mem[i]!=NULL);memset(mem[i],0xcc,FR_CAPACITY);
        MUST(fr_bank_init(&banks[i],(uint16_t)(100+i),1000+i,mem[i],FR_CAPACITY));
        MUST(fr_router_add(&router,&banks[i]));
    }
    for(unsigned i=0;i<nc;i++){
        unsigned k=i%nb;MUST(fr_bank_bind(&banks[k],(uint16_t)(i+1),50+i));
        MUST(fr_client_init(&clients[i],(uint16_t)(i+1),(uint16_t)(100+k),50+i,1000+k));
        MUST(fr_router_client(&router,(uint16_t)(i+1)));
        fr_put32(body,WORK);fr_put32(body+4,256);op(i,FR_ALLOC,8,routed,false);
        handles[i]=(fr_handle){fr_get32(response.payload+4),fr_get32(response.payload+8)};
    }
    /* All clients have one pending request in each modeled batch. Fair
     * router services each exactly once; direct profile bypasses AUX. */
    for(uint32_t off=0;off<WORK;off+=CHUNK){
        uint32_t n=WORK-off;if(n>CHUNK)n=CHUNK;
        uint64_t enqueue=ticks;
        for(unsigned i=0;i<nc;i++){
            fields(handles[i],off,n);for(uint32_t j=0;j<n;j++)body[16+j]=pattern(i,off+j);
            fr_client *c=&clients[i];MUST(fr_client_begin(c,FR_WRITE,body,16+n,c->next));
            if(routed)MUST(fr_router_submit(&router,c->id,c->request,FR_SLOT,ticks+FR_PEERS+2));
        }
        if(routed){
            for(unsigned j=0;j<nc;j++){
                MUST(fr_router_step(&router,++ticks));
                unsigned completed=0;
                for(unsigned i=0;i<nc;i++)if(clients[i].pending){
                    enum fr_route_state s=fr_router_take(&router,clients[i].id,reply);
                    if(s==FR_ROUTE_QUEUED)continue;
                    MUST(s==FR_ROUTE_REPLY);
                    MUST(fr_client_accept(&clients[i],reply,FR_SLOT,&response)&&fr_get16(response.payload)==FR_OK);
                    counts[i]++;wire_slots+=2;hist[(unsigned)(ticks-enqueue)]++;completed++;
                }
                MUST(completed==1);
            }
        }else for(unsigned i=0;i<nc;i++)dispatch(i,false,false);
        logical_write+=(uint64_t)n*nc;
    }
    uint32_t digest=2166136261u;
    for(uint32_t off=0;off<WORK;off+=CHUNK){
        uint32_t n=WORK-off;if(n>CHUNK)n=CHUNK;
        for(unsigned i=0;i<nc;i++){
            fields(handles[i],off,n);op(i,FR_READ,16,routed,((off/CHUNK+i)%13)==0);
            MUST(response.len==4+n);
            for(uint32_t j=0;j<n;j++){
                uint8_t v=response.payload[4+j];MUST(v==pattern(i,off+j));digest=(digest^v)*16777619u;
            }logical_read+=n;
        }
    }
    /* Same-bank reduction CRC of a deterministic 960B chunk. */
    for(unsigned i=0;i<nc;i++){
        fields(handles[i],0,CHUNK);op(i,FR_CRC,16,routed,false);
        for(unsigned j=0;j<CHUNK;j++)body[j]=pattern(i,j);
        MUST(fr_get32(response.payload+4)==fr_crc32(body,CHUNK));
    }
    uint64_t accepted=0,replayed=0;for(unsigned i=0;i<nc;i++){
        fr_put32(body,handles[i].id);fr_put32(body+4,handles[i].generation);op(i,FR_FREE,8,routed,false);
    }
    for(unsigned i=0;i<nb;i++){
        fr_stats s;fr_bank_health(&banks[i],&s);MUST(s.live_objects==0&&s.used_pages==0);
        accepted+=s.accepted;replayed+=s.replayed;free(mem[i]);mem[i]=NULL;
    }
    MUST(replayed==retries);unsigned min=counts[0],max=counts[0];for(unsigned i=0;i<nc;i++){if(counts[i]<min)min=counts[i];if(counts[i]>max)max=counts[i];}
    MUST(min==max);unsigned total=0;for(unsigned i=1;i<=FR_PEERS;i++)total+=hist[i];
    unsigned q50=0,q95=0,q99=0,cumulative=0;
    for(unsigned i=1;i<=FR_PEERS;i++){cumulative+=hist[i];if(!q50&&cumulative*100>=total*50)q50=i;if(!q95&&cumulative*100>=total*95)q95=i;if(!q99&&cumulative*100>=total*99)q99=i;}
    printf("%s{\"profile\":\"%s\",\"banks\":%u,\"clients\":%u,\"routed\":%s,\"model_ticks\":%llu,\"request_reply_slot_count\":%llu,\"unique_write_bytes\":%llu,\"unique_read_bytes\":%llu,\"accepted_ops\":%llu,\"replayed_ops\":%llu,\"completion_ticks_p50\":%u,\"completion_ticks_p95\":%u,\"completion_ticks_p99\":%u,\"per_client_min_ops\":%u,\"per_client_max_ops\":%u,\"digest\":\"%08x\"}",
      comma?",":"",name,nb,nc,routed?"true":"false",(unsigned long long)ticks,(unsigned long long)wire_slots,(unsigned long long)logical_write,(unsigned long long)logical_read,(unsigned long long)accepted,(unsigned long long)replayed,q50,q95,q99,min,max,digest);
}
int main(void){
    printf("{\"evidence_kind\":\"host_model\",\"physical_admission\":false,\"physical_goodput_mb_s\":null,\"physical_latency_us\":null,\"physical_energy_j\":null,\"profiles\":[");
    profile("aux-hat",2,true,false);profile("aux-devbase",2,true,true);
    profile("dual-cordwood",2,false,true);profile("quad-cordwood",4,false,true);
    puts("]}");return 0;
}
