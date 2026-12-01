#include "fabric.h"
#include "smoke.h"
#include <string.h>
static fr_bank b;
static fr_client c;
static uint8_t arena[16*1024],reply[FR_SLOT],body[FR_SLOT];
static fr_frame f;
static bool call(uint8_t op,size_t n){
    return fr_client_begin(&c,op,body,n,c.next)&&
        fr_bank_exchange(&b,c.id,c.request,FR_SLOT,reply)&&
        fr_client_accept(&c,reply,FR_SLOT,&f)&&fr_get16(f.payload)==FR_OK;
}
uint32_t fr_target_smoke(void){
    memset(arena,0xa5,sizeof arena);
    if(!fr_bank_init(&b,100,1,arena,sizeof arena)||!fr_bank_bind(&b,1,1)||
       !fr_client_init(&c,1,100,1,1))return 1;
    if(!fr_client_hello(&c,body) || !fr_bank_exchange(&b,1,body,FR_SLOT,reply) ||
       !fr_client_caps(&c,reply,FR_SLOT,&f))return 2;
    fr_put32(body,1024);fr_put32(body+4,256);
    if(!call(FR_ALLOC,8))return 3;
    fr_put32(body,fr_get32(f.payload+4));fr_put32(body+4,fr_get32(f.payload+8));
    fr_put32(body+8,250);fr_put32(body+12,20);
    if(!call(FR_READ,16))return 4;
    for(unsigned i=0;i<20;i++)if(f.payload[4+i])return 5;
    body[16]=0x5a;
    if(!call(FR_FILL,17)||!call(FR_READ,16))return 6;
    for(unsigned i=0;i<20;i++)if(f.payload[4+i]!=0x5a)return 7;
    if(!call(FR_FREE,8)||b.stats.live_objects)return 8;
    return 0;
}
