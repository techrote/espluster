#include "psram_guard.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned assertions;
#define CHECK(x) do{assertions++;if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
typedef struct {
    uint8_t bytes[8192];
    uint32_t calls,fail_at,stops,alias_mask;
    bool bad_id,corrupt;
} fake;
static bool probe(void *ctx,const cm_psram_profile *p,uint8_t id[8]){
    fake *f=(fake *)ctx;f->calls++;
    CHECK(p->direct_div>=5&&p->memory_div>=5);
    memset(id,0,8);id[0]=0x0d;id[1]=f->bad_id?0:0x5d;id[2]=0x40;
    return f->calls!=f->fail_at;
}
static bool rd(void *ctx,uint32_t a,uint8_t *out,uint32_t n){
    fake *f=(fake *)ctx;CHECK(n&&n<=FR_BLOCK&&a<=sizeof f->bytes&&n<=sizeof f->bytes-a);
    f->calls++;if(f->calls==f->fail_at)return false;
    for(uint32_t i=0;i<n;i++)out[i]=f->bytes[(a+i)&f->alias_mask];
    if(f->corrupt)out[n-1]^=1;
    return true;
}
static bool wr(void *ctx,uint32_t a,const uint8_t *in,uint32_t n){
    fake *f=(fake *)ctx;CHECK(n&&n<=FR_BLOCK&&a<=sizeof f->bytes&&n<=sizeof f->bytes-a);
    f->calls++;uint32_t count=f->calls==f->fail_at?n/2:n;
    for(uint32_t i=0;i<count;i++)f->bytes[(a+i)&f->alias_mask]=in[i];
    return f->calls!=f->fail_at;
}
static void stop(void *ctx){((fake *)ctx)->stops++;}
static void fresh(fake *f,cm_psram *m){
    memset(f,0,sizeof *f);memset(f->bytes,0xa5,sizeof f->bytes);f->alias_mask=sizeof f->bytes-1;
    cm_psram_io io={f,probe,rd,wr,stop};cm_psram_profile p;
    CHECK(cm_psram_make_profile(150000000,5000000,&p));CHECK(cm_psram_init(m,&io,&p));
}
static void online(fake *f,cm_psram *m){
    fresh(f,m);CHECK(cm_psram_arm(m,CM_PSRAM_ARM_KEY,true));CHECK(cm_psram_probe(m));
    CHECK(cm_psram_verify(m,sizeof f->bytes,77));CHECK(m->state==CM_PSRAM_READY);
}
static void test_profiles(void){
    cm_psram_profile p;
    CHECK(!cm_psram_make_profile(0,5000000,&p));CHECK(!cm_psram_make_profile(150000000,1000000,&p));
    CHECK(!cm_psram_make_profile(150000000,26000000,&p));CHECK(!cm_psram_make_profile(151000000,5000000,&p));
    for(uint32_t hz=120000000;hz<=150000000;hz+=1000000){
        for(uint32_t request=5000000;request<=25000000;request+=5000000){
            CHECK(cm_psram_make_profile(hz,request,&p));CHECK(p.nominal_hz<=request);
            CHECK(hz/p.direct_div<=25000000);CHECK(p.max_select==1&&p.min_deselect==8);
            CHECK((uint64_t)(28u*p.memory_div+64u+5u)*1000000u/hz<8u);
        }
    }
}
static void test_guard(void){
    fake f;cm_psram m;fr_storage s;uint32_t cap=0;
    fresh(&f,&m);CHECK(!cm_psram_probe(&m));CHECK(!cm_psram_verify(&m,256,1));
    CHECK(!cm_psram_arm(&m,CM_PSRAM_ARM_KEY,false));CHECK(!cm_psram_arm(&m,0,true));
    CHECK(f.calls==0);CHECK(!cm_psram_storage(&m,&s,&cap));
    CHECK(cm_psram_arm(&m,CM_PSRAM_ARM_KEY,true));f.bad_id=true;CHECK(!cm_psram_probe(&m));
    CHECK(m.state==CM_PSRAM_QUARANTINED&&f.stops==1);CHECK(!cm_psram_arm(&m,CM_PSRAM_ARM_KEY,true));
    fresh(&f,&m);f.fail_at=1;CHECK(cm_psram_arm(&m,CM_PSRAM_ARM_KEY,true));CHECK(!cm_psram_probe(&m));
    fresh(&f,&m);CHECK(cm_psram_arm(&m,CM_PSRAM_ARM_KEY,true));CHECK(cm_psram_probe(&m));
    CHECK(!cm_psram_verify(&m,255,1));CHECK(!cm_psram_verify(&m,CM_PSRAM_BYTES+256u,1));
    f.alias_mask=4095;CHECK(!cm_psram_verify(&m,8192,9));CHECK(m.first_bad_address!=UINT32_MAX);
    fresh(&f,&m);CHECK(cm_psram_arm(&m,CM_PSRAM_ARM_KEY,true));CHECK(cm_psram_probe(&m));
    f.fail_at=f.calls+2;CHECK(!cm_psram_verify(&m,8192,10));CHECK(m.state==CM_PSRAM_QUARANTINED);
    fresh(&f,&m);CHECK(cm_psram_arm(&m,CM_PSRAM_ARM_KEY,true));CHECK(cm_psram_probe(&m));
    f.corrupt=true;CHECK(!cm_psram_verify(&m,8192,10));CHECK(m.first_bad_address==255);
    online(&f,&m);CHECK(cm_psram_storage(&m,&s,&cap)&&cap==8192);
    uint8_t a[4]={1,2,3,4},b[4]={0};CHECK(s.write(s.ctx,8188,a,4));CHECK(s.read(s.ctx,8188,b,4));
    CHECK(!memcmp(a,b,4));CHECK(!s.read(s.ctx,8192,b,1));CHECK(!s.read(s.ctx,UINT32_MAX,b,1));
    f.fail_at=f.calls+1;CHECK(!s.write(s.ctx,0,a,4));CHECK(m.state==CM_PSRAM_QUARANTINED);
    CHECK(!s.read(s.ctx,8188,b,4));CHECK(!cm_psram_storage(&m,&s,&cap));
    online(&f,&m);cm_psram_stop(&m);CHECK(m.state==CM_PSRAM_STOPPED);CHECK(!cm_psram_arm(&m,CM_PSRAM_ARM_KEY,true));
}
static uint8_t reply[FR_SLOT];
static enum fr_status exchange(fr_bank *b,fr_client *c,uint8_t type,const uint8_t *p,uint32_t n){
    fr_frame f;CHECK(fr_client_begin(c,type,p,n,c->next));
    CHECK(fr_bank_exchange(b,c->id,c->request,FR_SLOT,reply));
    CHECK(fr_client_accept(c,reply,FR_SLOT,&f));return (enum fr_status)fr_get16(f.payload);
}
static fr_handle alloc(fr_bank *b,fr_client *c,uint32_t n){
    uint8_t p[8];fr_put32(p,n);fr_put32(p+4,256);
    CHECK(exchange(b,c,FR_ALLOC,p,sizeof p)==FR_OK);
    fr_handle h={fr_get32(reply+FR_HEADER+4),fr_get32(reply+FR_HEADER+8)};return h;
}
static void test_backend(void){
    static fr_bank bank,other;fake f,g;cm_psram memory,second;fr_storage s,t;uint32_t cap;
    fr_client client,independent;online(&f,&memory);online(&g,&second);
    CHECK(cm_psram_storage(&memory,&s,&cap));CHECK(fr_bank_init_backend(&bank,1,10,&s,cap));
    CHECK(cm_psram_storage(&second,&t,&cap));CHECK(fr_bank_init_backend(&other,2,20,&t,cap));
    CHECK(fr_bank_bind(&bank,17,2));CHECK(fr_bank_bind(&bank,18,3));CHECK(fr_bank_bind(&other,19,4));
    CHECK(fr_client_init(&client,17,1,2,10));CHECK(fr_client_init(&independent,19,2,4,20));
    fr_handle h=alloc(&bank,&client,2048),h2=alloc(&other,&independent,1024);
    uint8_t data[960],out[960],model[2048]={0};uint32_t size=0;memset(data,0xa6,sizeof data);
    CHECK(fr_bank_local_info(&bank,17,10,h,&size)==FR_OK&&size==2048);
    CHECK(fr_bank_local_info(&bank,18,10,h,&size)==FR_DENIED);
    CHECK(fr_bank_local_info(&bank,17,9,h,&size)==FR_DENIED);
    fr_handle stale={h.id,h.generation+1};CHECK(fr_bank_local_info(&bank,17,10,stale,&size)==FR_BAD_HANDLE);
    uint32_t before=f.calls;
    CHECK(fr_bank_local_read(&bank,17,10,h,0,out,960)==FR_OK);CHECK(f.calls==before);
    for(unsigned i=0;i<960;i++)CHECK(out[i]==0);
    CHECK(fr_bank_local_write(&bank,17,10,h,UINT32_MAX,data,1)==FR_BOUNDS);
    CHECK(fr_bank_local_write(&bank,17,10,h,0,data,961)==FR_BOUNDS);
    CHECK(fr_bank_local_write(&bank,17,10,h,0,data,0)==FR_BOUNDS);
    uint32_t random=9;
    for(unsigned i=0;i<1000;i++){
        random=random*1664525u+1013904223u;uint32_t n=random%128u+1u;
        random=random*1664525u+1013904223u;uint32_t at=random%(2049u-n);
        for(uint32_t j=0;j<n;j++)data[j]=(uint8_t)(random+j);
        CHECK(fr_bank_local_write(&bank,17,10,h,at,data,n)==FR_OK);memcpy(model+at,data,n);
        random=random*1664525u+1013904223u;at=random%(2049u-n);
        CHECK(fr_bank_local_read(&bank,17,10,h,at,out,n)==FR_OK);CHECK(!memcmp(out,model+at,n));
    }
    uint8_t copy[28];fr_put32(copy,h.id);fr_put32(copy+4,h.generation);fr_put32(copy+8,0);
    fr_put32(copy+12,h.id);fr_put32(copy+16,h.generation);fr_put32(copy+20,17);fr_put32(copy+24,900);
    CHECK(exchange(&bank,&client,FR_COPY,copy,sizeof copy)==FR_OK);memmove(model+17,model,900);
    CHECK(fr_bank_local_read(&bank,17,10,h,0,out,960)==FR_OK);CHECK(!memcmp(out,model,960));
    uint8_t write[20];fr_put32(write,h.id);fr_put32(write+4,h.generation);fr_put32(write+8,0);fr_put32(write+12,4);
    memset(write+16,0xff,4);f.fail_at=f.calls+1;
    CHECK(exchange(&bank,&client,FR_WRITE,write,sizeof write)==FR_IO_ERROR);
    CHECK(bank.io_failed&&memory.state==CM_PSRAM_QUARANTINED&&bank.io_failures==1);
    uint8_t replay[FR_SLOT];before=f.calls;CHECK(fr_bank_exchange(&bank,17,client.request,FR_SLOT,replay));
    CHECK(!memcmp(reply,replay,FR_SLOT)&&f.calls==before);
    CHECK(exchange(&bank,&client,FR_STATUS,NULL,0)==FR_IO_ERROR);
    CHECK(fr_bank_local_read(&bank,17,10,h,0,out,4)==FR_IO_ERROR);
    CHECK(fr_bank_local_drop(&bank,18,10,h)==FR_DENIED);
    CHECK(fr_bank_local_drop(&bank,17,9,h)==FR_DENIED);
    CHECK(fr_bank_local_drop(&bank,17,10,h)==FR_OK);
    CHECK(fr_bank_local_drop(&bank,17,10,h)==FR_BAD_HANDLE);
    CHECK(fr_bank_local_write(&other,19,20,h2,0,data,32)==FR_OK);
    CHECK(fr_bank_local_read(&other,19,20,h2,0,out,32)==FR_OK);CHECK(!memcmp(data,out,32));
    CHECK(!fr_bank_recover(&bank,11,false,true));CHECK(!fr_bank_recover(&bank,11,true,false));
    CHECK(fr_bank_reset(&bank,11)&&bank.io_failed);CHECK(!fr_bank_recover(&bank,11,true,true));
    online(&f,&memory);CHECK(fr_bank_recover(&bank,12,true,true)&&!bank.io_failed);
    CHECK(fr_bank_local_read(&bank,17,10,h,0,out,4)==FR_DENIED);
    CHECK(fr_client_init(&client,17,1,2,12));h=alloc(&bank,&client,2048);
    CHECK(fr_bank_local_read(&bank,17,12,h,0,out,960)==FR_OK);
    for(unsigned i=0;i<960;i++)CHECK(out[i]==0);
    CHECK(bank.io_failures==1);
}
typedef struct {unsigned calls,admissions;bool deny,oversize;} extension_state;
static enum fr_status extension(void *ctx,const fr_frame *f,uint8_t *out,uint16_t *body){
    extension_state *s=(extension_state *)ctx;CHECK(f->type==0x89);s->calls++;
    fr_put32(out,s->calls);*body=s->oversize?FR_PAYLOAD:4;return FR_OK;
}
static enum fr_status admission(void *ctx,const fr_frame *f){
    extension_state *s=(extension_state *)ctx;(void)f;s->admissions++;
    return s->deny?FR_DENIED:FR_OK;
}
static void test_extension(void){
    static fr_bank bank;uint8_t mem[512],payload[4],req[FR_SLOT],rep[FR_SLOT],again[FR_SLOT];
    extension_state s={0};CHECK(fr_bank_init(&bank,1,10,mem,sizeof mem));CHECK(fr_bank_bind(&bank,17,2));
    fr_bank_set_extension(&bank,&s,extension,admission);
    fr_put32(payload,10);fr_frame f={.type=0x89,.src=17,.dst=1,.epoch=2,.seq=1,.job=1,.credit=1,.len=4,.payload=payload},r;
    CHECK(fr_encode(req,&f));CHECK(fr_bank_exchange(&bank,17,req,FR_SLOT,rep));
    CHECK(fr_decode(rep,FR_SLOT,&r)&&fr_get16(r.payload)==FR_OK&&fr_get32(r.payload+4)==1);
    CHECK(fr_bank_exchange(&bank,17,req,FR_SLOT,again));CHECK(!memcmp(rep,again,FR_SLOT));
    CHECK(s.calls==1&&s.admissions==1);
    s.deny=true;f.seq=2;f.ack=1;CHECK(fr_encode(req,&f));CHECK(fr_bank_exchange(&bank,17,req,FR_SLOT,rep));
    CHECK(fr_decode(rep,FR_SLOT,&r)&&fr_get16(r.payload)==FR_DENIED);
    CHECK(fr_bank_exchange(&bank,17,req,FR_SLOT,again));CHECK(s.calls==1&&s.admissions==2);
    CHECK(fr_bank_reset(&bank,11)&&bank.extension==extension&&bank.admission==admission);
    s.deny=false;s.oversize=true;fr_put32(payload,11);f.seq=1;f.ack=0;
    CHECK(fr_encode(req,&f));CHECK(fr_bank_exchange(&bank,17,req,FR_SLOT,rep));
    CHECK(fr_decode(rep,FR_SLOT,&r)&&fr_get16(r.payload)==FR_BAD_REQUEST);
    CHECK(fr_bank_exchange(&bank,17,req,FR_SLOT,again)&&s.calls==2);
    fr_bank_quarantine(&bank);s.oversize=false;f.seq=2;f.ack=1;
    CHECK(fr_encode(req,&f));CHECK(fr_bank_exchange(&bank,17,req,FR_SLOT,rep));
    CHECK(fr_decode(rep,FR_SLOT,&r)&&fr_get16(r.payload)==FR_OK&&s.calls==3);
    CHECK(fr_bank_init(&bank,1,12,mem,sizeof mem)&&!bank.extension&&!bank.admission);
}
int main(void){test_profiles();test_guard();test_backend();test_extension();printf("memory: %u assertions PASS (host model only)\n",assertions);return 0;}
