#include "fabric.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define T(x) do { checks++; if(!(x)){fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x);exit(1);} }while(0)
static fr_bank bank,b2;
static fr_client a,b;
static uint8_t mem[FR_CAPACITY],mem2[4096],rx[FR_SLOT],saved[FR_SLOT],body[FR_PAYLOAD],tmp[FR_SLOT];
static fr_frame result;
static uint32_t rng=0x12345678u;
static uint32_t rnd(void){rng=rng*1664525u+1013904223u;return rng;}
static void start(void){
    memset(mem,0xa5,sizeof mem);
    T(fr_bank_init(&bank,100,10,mem,sizeof mem));T(fr_bank_bind(&bank,1,20));T(fr_bank_bind(&bank,2,30));
    T(fr_client_init(&a,1,100,20,10));T(fr_client_init(&b,2,100,30,10));
}
static void handle(uint8_t *p,fr_handle h){fr_put32(p,h.id);fr_put32(p+4,h.generation);}
static unsigned call(fr_client *c,uint8_t kind,const uint8_t *p,size_t n){
    T(fr_client_begin(c,kind,p,n,c->next));T(fr_bank_exchange(&bank,c->id,c->request,FR_SLOT,rx));
    T(fr_client_accept(c,rx,FR_SLOT,&result));T(!fr_client_retry(c));
    return fr_get16(result.payload);
}
static fr_handle alloc(fr_client *c,uint32_t size,uint32_t align){
    fr_put32(body,size);fr_put32(body+4,align);T(call(c,FR_ALLOC,body,8)==FR_OK);
    return (fr_handle){fr_get32(result.payload+4),fr_get32(result.payload+8)};
}
static void span(fr_handle h,uint32_t off,uint32_t n){handle(body,h);fr_put32(body+8,off);fr_put32(body+12,n);}
static void expect_zero(fr_client *c,fr_handle h,uint32_t off,uint32_t n){
    span(h,off,n);T(call(c,FR_READ,body,16)==FR_OK);T(result.len==n+4);
    for(uint32_t i=0;i<n;i++)T(result.payload[i+4]==0);
}
static void codec(void){
    T(fr_crc32("123456789",9)==0xcbf43926u);T(fr_crc32("",0)==0);
    uint8_t p[]={0,1,2,0xff,0x80};
    fr_frame f={.type=FR_WRITE,.src=1,.dst=100,.epoch=0x12345678,.seq=3,.ack=2,.job=0xaabbccdd,.credit=1,.len=sizeof p,.payload=p};
    T(fr_encode(saved,&f));fr_frame d;T(fr_decode(saved,FR_SLOT,&d));
    T(d.epoch==f.epoch&&d.job==f.job&&d.seq==3&&d.len==5&&!memcmp(d.payload,p,5));
    for(size_t i=0;i<FR_SLOT;i++){
        memcpy(tmp,saved,FR_SLOT);tmp[i]^=1;T(!fr_decode(tmp,FR_SLOT,&d));
    }
    for(size_t i=0;i<FR_SLOT;i++)T(!fr_decode(saved,i,&d));
    T(!fr_decode(saved,FR_SLOT+1,&d));T(!fr_decode(NULL,FR_SLOT,&d));
    for(unsigned i=0;i<10000;i++){
        for(unsigned j=0;j<FR_SLOT;j++)tmp[j]=(uint8_t)(rnd()>>24);
        T(!fr_decode(tmp,FR_SLOT,&d));
    }
    f.credit=2;T(!fr_encode(tmp,&f));f.credit=1;f.len=985;T(!fr_encode(tmp,&f));
}
static void service(void){
    start();
    T(fr_client_hello(&a,tmp));T(fr_bank_exchange(&bank,1,tmp,FR_SLOT,rx));
    T(fr_client_caps(&a,rx,FR_SLOT,&result));T(fr_get32(result.payload+12)==FR_CAPACITY);
    T(bank.peers[0].last==0);T(!fr_bank_exchange(&bank,2,tmp,FR_SLOT,rx));
    fr_handle h=alloc(&a,2048,4096);
    expect_zero(&a,h,0,960);expect_zero(&a,h,253,960);
    span(h,253,960);for(unsigned i=0;i<960;i++)body[16+i]=(uint8_t)(i*37u);
    T(call(&a,FR_WRITE,body,976)==FR_OK);span(h,253,960);
    T(call(&a,FR_READ,body,16)==FR_OK);for(unsigned i=0;i<960;i++)T(result.payload[4+i]==(uint8_t)(i*37u));
    span(h,253,960);uint8_t expected[960];for(unsigned i=0;i<960;i++)expected[i]=(uint8_t)(i*37u);
    T(call(&a,FR_CRC,body,16)==FR_OK);T(fr_get32(result.payload+4)==fr_crc32(expected,sizeof expected));
    expect_zero(&a,h,0,253);
    span(h,250,20);body[16]=0x7a;T(call(&a,FR_FILL,body,17)==FR_OK);
    span(h,250,20);T(call(&a,FR_READ,body,16)==FR_OK);for(unsigned i=0;i<20;i++)T(result.payload[4+i]==0x7a);
    handle(body,h);fr_put32(body+8,253);handle(body+12,h);fr_put32(body+20,260);fr_put32(body+24,500);
    span(h,253,500);T(call(&a,FR_READ,body,16)==FR_OK);memcpy(expected,result.payload+4,500);
    handle(body,h);fr_put32(body+8,253);handle(body+12,h);fr_put32(body+20,260);fr_put32(body+24,500);
    T(call(&a,FR_COPY,body,28)==FR_OK);span(h,260,500);T(call(&a,FR_READ,body,16)==FR_OK);T(!memcmp(result.payload+4,expected,500));
    span(h,0,4);T(call(&b,FR_READ,body,16)==FR_DENIED);
    span(h,UINT32_MAX,1);T(call(&a,FR_READ,body,16)==FR_BOUNDS);
    span(h,2047,2);T(call(&a,FR_READ,body,16)==FR_BOUNDS);
    span(h,0,961);T(call(&a,FR_READ,body,16)==FR_BOUNDS);
    span(h,0,4);T(call(&a,FR_WRITE,body,16)==FR_BAD_REQUEST);
    T(call(&a,0x89,NULL,0)==FR_UNSUPPORTED);
    handle(body,h);T(call(&a,FR_FREE,body,8)==FR_OK);span(h,0,4);T(call(&a,FR_READ,body,16)==FR_BAD_HANDLE);
    fr_handle h2=alloc(&a,2048,4096);T(h2.id==h.id&&h2.generation!=h.generation);
    expect_zero(&a,h2,250,960);T(bank.stats.live_objects==1);
    T(call(&a,FR_STATUS,NULL,0)==FR_OK);T(fr_get32(result.payload+4)==1);
}
static void replay(void){
    start();fr_put32(body,256);fr_put32(body+4,1);
    T(fr_client_begin(&a,FR_ALLOC,body,8,42));T(!fr_client_begin(&a,FR_ALLOC,body,8,43));
    memcpy(saved,fr_client_retry(&a),FR_SLOT);
    T(fr_bank_exchange(&bank,1,saved,FR_SLOT,rx));memcpy(tmp,rx,FR_SLOT);
    T(bank.stats.live_objects==1);T(fr_bank_exchange(&bank,1,saved,FR_SLOT,rx));
    T(!memcmp(tmp,rx,FR_SLOT)&&bank.stats.replayed==1&&bank.stats.live_objects==1);
    fr_frame q;T(fr_decode(saved,FR_SLOT,&q));q.job=43;T(fr_encode(tmp,&q));
    T(!fr_bank_exchange(&bank,1,tmp,FR_SLOT,rx));T(bank.stats.live_objects==1);
    T(fr_bank_exchange(&bank,1,saved,FR_SLOT,rx));T(fr_decode(rx,FR_SLOT,&q));q.job++;
    T(fr_encode(tmp,&q));T(!fr_client_accept(&a,tmp,FR_SLOT,&result));T(a.pending);
    T(fr_client_accept(&a,rx,FR_SLOT,&result));T(!a.pending);
    fr_handle h={fr_get32(result.payload+4),fr_get32(result.payload+8)};
    span(h,0,3);body[16]=1;body[17]=2;body[18]=3;T(call(&a,FR_WRITE,body,19)==FR_OK);
    T(!fr_bank_exchange(&bank,1,saved,FR_SLOT,rx));T(!fr_bank_exchange(&bank,2,a.request,FR_SLOT,rx));
    T(fr_bank_bind(&bank,1,20));T(bank.peers[0].last==2);T(!fr_bank_bind(&bank,1,19));
    T(fr_bank_bind(&bank,1,21));T(bank.stats.live_objects==0);
    T(!fr_bank_exchange(&bank,1,a.request,FR_SLOT,rx));T(fr_client_init(&a,1,100,21,10));
    h=alloc(&a,256,1);expect_zero(&a,h,0,256);
    T(!fr_bank_reset(&bank,10));T(fr_bank_reset(&bank,11));T(bank.stats.live_objects==0);
    T(!fr_bank_exchange(&bank,1,a.request,FR_SLOT,rx));T(fr_client_init(&a,1,100,21,11));
    h=alloc(&a,256,1);expect_zero(&a,h,0,256);
    bank.peers[0].last=UINT32_MAX-1;a.next=UINT32_MAX;
    T(call(&a,FR_STATUS,NULL,0)==FR_OK);T(a.exhausted&&!fr_client_begin(&a,FR_STATUS,NULL,0,1));
}
static void capacity(void){
    start();fr_handle h=alloc(&a,FR_CAPACITY,4096);
    fr_put32(body,1);fr_put32(body+4,1);T(call(&a,FR_ALLOC,body,8)==FR_NO_SPACE);
    span(h,FR_CAPACITY-1,1);body[16]=0x66;T(call(&a,FR_WRITE,body,17)==FR_OK);
    span(h,FR_CAPACITY-1,1);T(call(&a,FR_READ,body,16)==FR_OK&&result.payload[4]==0x66);
    handle(body,h);T(call(&a,FR_FREE,body,8)==FR_OK);
    fr_handle hs[FR_OBJECTS];for(unsigned i=0;i<FR_OBJECTS;i++)hs[i]=alloc(&a,1,4096);
    fr_put32(body,1);fr_put32(body+4,1);T(call(&a,FR_ALLOC,body,8)==FR_NO_SPACE);
    for(unsigned i=0;i<FR_OBJECTS;i++){handle(body,hs[i]);T(call(&a,FR_FREE,body,8)==FR_OK);}
    T(bank.stats.used_pages==0&&bank.stats.live_objects==0);
    fr_put32(body,UINT32_MAX);fr_put32(body+4,1);T(call(&a,FR_ALLOC,body,8)==FR_BAD_REQUEST);
    fr_put32(body,1);fr_put32(body+4,3);T(call(&a,FR_ALLOC,body,8)==FR_BAD_REQUEST);
    bank.objects[0].generation=UINT32_MAX;h=alloc(&a,256,1);T(h.id!=1);
}
static void router(void){
    start();T(fr_bank_init(&b2,101,11,mem2,sizeof mem2));T(fr_bank_bind(&b2,2,30));
    T(fr_client_init(&b,2,101,30,11));
    fr_router r;fr_router_init(&r);T(fr_router_add(&r,&bank));T(fr_router_add(&r,&b2));
    T(!fr_router_add(&r,&bank));T(fr_router_client(&r,1));T(fr_router_client(&r,2));
    T(fr_client_begin(&a,FR_STATUS,NULL,0,1));T(fr_client_begin(&b,FR_STATUS,NULL,0,1));
    T(!fr_router_submit(&r,2,a.request,FR_SLOT,10));T(fr_router_submit(&r,1,a.request,FR_SLOT,10));
    T(!fr_router_submit(&r,1,a.request,FR_SLOT,10));T(fr_router_submit(&r,2,b.request,FR_SLOT,10));
    T(fr_router_step(&r,1));T(fr_router_take(&r,1,rx)==FR_ROUTE_REPLY);T(fr_client_accept(&a,rx,FR_SLOT,&result));
    T(fr_router_take(&r,2,rx)==FR_ROUTE_QUEUED);
    T(fr_router_step(&r,2));T(fr_router_take(&r,2,rx)==FR_ROUTE_REPLY);T(fr_client_accept(&b,rx,FR_SLOT,&result));
    T(fr_client_begin(&a,FR_STATUS,NULL,0,2));T(fr_router_submit(&r,1,a.request,FR_SLOT,3));T(fr_router_step(&r,3));
    T(fr_router_take(&r,1,rx)==FR_ROUTE_EXPIRED);T(bank.stats.accepted==1);
    T(fr_router_submit(&r,1,a.request,FR_SLOT,10));T(fr_router_cancel(&r,1));T(fr_router_take(&r,1,rx)==FR_ROUTE_CANCELLED);
    T(fr_router_submit(&r,1,a.request,FR_SLOT,10));r.online=false;T(fr_router_step(&r,4));
    T(fr_router_take(&r,1,rx)==FR_ROUTE_FAILED);T(!fr_router_submit(&r,1,a.request,FR_SLOT,10));
    /* Same pending request still works directly without AUX. */
    T(fr_bank_exchange(&bank,1,a.request,FR_SLOT,rx));T(fr_client_accept(&a,rx,FR_SLOT,&result));
    fr_stats s;fr_bank_health(&bank,&s);T(s.accepted==2);
}
static void fd(void){
    start();fr_fd d;uint32_t ticket;const uint8_t *tx;uint8_t *in;
    T(fr_fd_init(&d,&bank,1));T(fr_fd_prepare(&d,&ticket,&tx,&in));T(!fr_fd_ready(&d));
    T(fr_decode(tx,FR_SLOT,&result)&&result.type==FR_IDLE);T(!fr_fd_complete(&d,ticket,FR_SLOT));
    T(!fr_fd_queued(&d,ticket+1));T(fr_fd_queued(&d,ticket));T(fr_fd_ready(&d));
    T(!fr_fd_prepare(&d,&ticket,&tx,&in));T(!fr_fd_drain(&d,ticket,false));
    T(fr_client_begin(&a,FR_STATUS,NULL,0,7));memcpy(in,a.request,FR_SLOT);
    T(fr_fd_complete(&d,ticket,FR_SLOT));T(!fr_fd_ready(&d));
    T(fr_fd_prepare(&d,&ticket,&tx,&in));T(fr_client_accept(&a,tx,FR_SLOT,&result));
    fr_frame poll={.type=FR_IDLE,.src=1,.dst=100,.epoch=20};T(fr_encode(in,&poll));
    T(fr_fd_queued(&d,ticket));T(!fr_fd_complete(&d,ticket-1,FR_SLOT));T(fr_fd_ready(&d));
    T(fr_fd_complete(&d,ticket,FR_SLOT));T(bank.stats.accepted==1);
    T(fr_fd_prepare(&d,&ticket,&tx,&in));T(fr_fd_queued(&d,ticket));T(!fr_fd_complete(&d,ticket,FR_SLOT-4));
    T(d.bad_slots==1);T(fr_fd_prepare(&d,&ticket,&tx,&in));T(fr_fd_drain(&d,ticket,true));T(!fr_fd_ready(&d));
}
int main(int argc,char **argv){
    if(argc==2&&!strcmp(argv[1],"--vector")){
        uint8_t p[]={0,1,2,0xff,0x80};
        fr_frame v={.type=FR_WRITE,.src=1,.dst=100,.epoch=0x12345678,.seq=3,.ack=2,.job=0xaabbccdd,.credit=1,.len=5,.payload=p};
        if(!fr_encode(tmp,&v))return 1;
        for(unsigned i=0;i<FR_SLOT;i++)printf("%02x",tmp[i]);puts("");return 0;
    }
    codec();service();replay();capacity();router();fd();
    printf("PASS fabric core: %u assertions; bank metadata=%zu B, router=%zu B, FD=%zu B\n",checks,sizeof(fr_bank),sizeof(fr_router),sizeof(fr_fd));return 0;
}
