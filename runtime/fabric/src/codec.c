#include "fabric.h"
#include <string.h>
uint16_t fr_get16(const uint8_t *p){return (uint16_t)((uint16_t)p[0]|((uint16_t)p[1]<<8));}
uint32_t fr_get32(const uint8_t *p){return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
void fr_put16(uint8_t *p,uint16_t v){p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);}
void fr_put32(uint8_t *p,uint32_t v){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(8*i));}
static uint32_t update(uint32_t c,const uint8_t *p,size_t n){
    for(size_t i=0;i<n;i++){
        c^=p[i];
        for(unsigned j=0;j<8;j++)c=(c>>1)^(UINT32_C(0xedb88320)&(0u-(c&1u)));
    }return c;
}
uint32_t fr_crc32(const void *p,size_t n){return ~update(UINT32_MAX,p,n);}
static bool valid(const fr_frame *f){
    return f && f->type>=0x80 && f->type<=0x8f && f->src && f->dst &&
        f->src!=f->dst && f->epoch && f->credit<=1 && f->len<=FR_PAYLOAD &&
        (!f->len||f->payload);
}
bool fr_encode(uint8_t out[FR_SLOT],const fr_frame *f){
    if(!out||!valid(f))return false;
    /* Contract: payload does not alias out. */
    memset(out,0,FR_SLOT);memcpy(out,"ESPL",4);out[6]=f->type;
    fr_put16(out+8,f->src);fr_put16(out+10,f->dst);fr_put32(out+12,f->epoch);
    fr_put32(out+16,f->seq);fr_put32(out+20,f->ack);
    fr_put16(out+24,f->credit);fr_put16(out+26,f->len);fr_put32(out+28,f->job);
    fr_put16(out+34,1);
    if(f->len)memcpy(out+FR_HEADER,f->payload,f->len);
    fr_put32(out+36,~update(update(UINT32_MAX,out,36),out+FR_HEADER,f->len));
    return true;
}
bool fr_decode(const uint8_t *s,size_t n,fr_frame *f){
    if(!s||!f||n!=FR_SLOT||memcmp(s,"ESPL",4)||s[4]||s[5]||s[7]||
       fr_get16(s+32)||fr_get16(s+34)!=1)return false;
    fr_frame v={0};v.type=s[6];v.src=fr_get16(s+8);v.dst=fr_get16(s+10);
    v.epoch=fr_get32(s+12);v.seq=fr_get32(s+16);v.ack=fr_get32(s+20);
    v.credit=fr_get16(s+24);v.len=fr_get16(s+26);v.job=fr_get32(s+28);
    v.payload=s+FR_HEADER;
    if(!valid(&v)||fr_get32(s+36)!=~update(update(UINT32_MAX,s,36),v.payload,v.len))return false;
    for(size_t i=FR_HEADER+v.len;i<n;i++)if(s[i])return false;
    *f=v;return true;
}
