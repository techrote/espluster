#include "block005c.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct {uint8_t *ram;unsigned calls,stops,fail_at;bool bad_id;} emu;
static bool id(void *p,uint8_t out[8]){emu *e=p;memset(out,0,8);out[1]=e->bad_id?0:0x5d;out[2]=0x40;return true;}
static bool rd(void *p,uint32_t a,uint8_t out[16]){emu *e=p;assert(a<=B005C_CAPACITY-16);assert(a/1024==(a+15)/1024);if(++e->calls==e->fail_at)return false;memcpy(out,e->ram+a,16);return true;}
static bool wr(void *p,uint32_t a,const uint8_t in[12]){emu *e=p;assert(a<=B005C_CAPACITY-12);assert(a/1024==(a+11)/1024);if(++e->calls==e->fail_at){memcpy(e->ram+a,in,3);return false;}memcpy(e->ram+a,in,12);return true;}
static void stop(void *p){((emu *)p)->stops++;}
static uint32_t random32(uint32_t *r){*r=*r*UINT32_C(1664525)+UINT32_C(1013904223);return *r;}
int main(void){emu e={0};e.ram=malloc(B005C_CAPACITY);uint8_t *oracle=malloc(B005C_CAPACITY);assert(e.ram&&oracle);memset(e.ram,0x31,B005C_CAPACITY);memset(oracle,0x31,B005C_CAPACITY);b005c_bus bus={&e,id,rd,wr,stop};b005c_storage s;uint8_t ident[8],in[128],out[128];assert(b005c_init(&s,&bus));assert(!b005c_read(&s,0,out,1));assert(b005c_identify(&s,ident));uint32_t seed=23405;
    for(unsigned t=0;t<10000;t++){uint32_t n=1+random32(&seed)%128,a=random32(&seed)%(B005C_CAPACITY-n+1);if(t%3==0)a=1024-(t%64);for(uint32_t j=0;j<n;j++)in[j]=(uint8_t)(random32(&seed)>>24);assert(b005c_write(&s,a,in,n));memcpy(oracle+a,in,n);assert(b005c_read(&s,a,out,n));assert(!memcmp(out,oracle+a,n));}
    assert(!memcmp(e.ram,oracle,B005C_CAPACITY));assert(!b005c_read(&s,UINT32_MAX,out,1));assert(!b005c_write(&s,B005C_CAPACITY-1,in,2));assert(b005c_read(&s,B005C_CAPACITY,NULL,0));
    e.fail_at=e.calls+1;assert(!b005c_write(&s,0,in,12));assert(s.terminal&&e.stops==1);assert(!b005c_read(&s,0,out,1));assert(!b005c_identify(&s,ident));b005c_stop(&s);assert(e.stops==1);
    e.bad_id=true;assert(b005c_init(&s,&bus));assert(!b005c_identify(&s,ident));assert(s.terminal&&e.stops==2);
    printf("PASS 10000 randomized writes/reads, full 8MiB oracle, extent and terminal fault tests; bus calls=%u\n",e.calls);free(e.ram);free(oracle);return 0;}
