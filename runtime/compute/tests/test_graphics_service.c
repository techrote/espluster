#include "cm_service.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL %s:%d %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
enum { CAPACITY=512*1024 };
static fr_bank bank;static cm_service service;static fr_client client;
static uint8_t memory[CAPACITY],reply[FR_SLOT];static fr_frame response;
static uint64_t now;static uint32_t request_id;
static unsigned rpc(uint8_t kind,const uint8_t *p,size_t n){
 CHECK(fr_client_begin(&client,kind,p,n,++request_id));
 CHECK(cm_service_exchange(&service,client.id,client.request,reply,++now));
 CHECK(cm_client_accept(&client,reply,FR_SLOT,&response));return fr_get16(response.payload);
}
static void init(void){
 memset(memory,0xc5,sizeof memory);CHECK(fr_bank_init(&bank,101,10,memory,sizeof memory));
 CHECK(fr_bank_bind(&bank,1,30));CHECK(fr_client_init(&client,1,101,30,10));CHECK(cm_service_init(&service,&bank));CHECK(cm_service_arm(&service,true));now=1;
}
static void caps(uint32_t selector){uint8_t p[4];fr_put32(p,selector);CHECK(rpc(CM_CAPS,selector?p:NULL,selector?4:0)==FR_OK);}
static fr_handle alloc(uint32_t n){uint8_t p[8];fr_put32(p,n);fr_put32(p+4,256);CHECK(rpc(FR_ALLOC,p,8)==FR_OK);fr_handle h={fr_get32(response.payload+4),fr_get32(response.payload+8)};return h;}
static void range(uint8_t *p,fr_handle h,uint32_t offset,uint32_t n){fr_put32(p,h.id);fr_put32(p+4,h.generation);fr_put32(p+8,offset);fr_put32(p+12,n);}
static void write_bytes(fr_handle h,uint32_t offset,const uint8_t *p,uint32_t n){
 while(n){uint32_t k=n>FR_BLOCK?FR_BLOCK:n;uint8_t body[16+FR_BLOCK];range(body,h,offset,k);memcpy(body+16,p,k);CHECK(rpc(FR_WRITE,body,16+k)==FR_OK);p+=k;offset+=k;n-=k;}
}
static void read_bytes(fr_handle h,uint32_t offset,uint8_t *p,uint32_t n){
 while(n){uint32_t k=n>FR_BLOCK?FR_BLOCK:n;uint8_t body[16];range(body,h,offset,k);CHECK(rpc(FR_READ,body,16)==FR_OK);memcpy(p,response.payload+4,k);p+=k;offset+=k;n-=k;}
}
static unsigned submit_result(cm_submission q){uint8_t p[64];if(!q.deadline_us)q.deadline_us=1000000;cm_submission_encode(p,&q);return rpc(CM_SUBMIT,p,64);}
static cm_ticket submit(cm_submission q){CHECK(submit_result(q)==FR_OK);cm_ticket t={fr_get32(response.payload+4),fr_get32(response.payload+8)};return t;}
static unsigned ticket_rpc(uint8_t kind,cm_ticket t){uint8_t p[8];fr_put32(p,t.id);fr_put32(p+4,t.generation);return rpc(kind,p,8);}
static uint32_t finish(cm_ticket t){
 unsigned guard=0;while(service.jobs[t.id-1].state==CM_QUEUED||service.jobs[t.id-1].state==CM_RUNNING){CHECK(++guard<5000);CHECK(cm_service_step(&service,++now));}
 CHECK(ticket_rpc(CM_POLL,t)==FR_OK);CHECK(fr_get16(response.payload+12)==CM_DONE);CHECK(fr_get32(response.payload+28)==CM_OUTPUT_VALID);return fr_get32(response.payload+24);
}
static void release(cm_ticket t){CHECK(ticket_rpc(CM_RELEASE,t)==FR_OK);}
static void free_object(fr_handle h){uint8_t p[8];fr_put32(p,h.id);fr_put32(p+4,h.generation);CHECK(rpc(FR_FREE,p,8)==FR_OK);}
static uint16_t pixel(const uint8_t *p){return (uint16_t)((p[0]<<8)|p[1]);}
static void putpixel(uint8_t *p,uint16_t v){p[0]=(uint8_t)(v>>8);p[1]=(uint8_t)v;}
static void negotiated_exact_operations(void){
 init();caps(0);CHECK(fr_get16(response.payload+4)==1);CHECK(fr_get32(response.payload+8)==0xff);
 fr_handle a=alloc(8192),b=alloc(8192),p=alloc(512),aux=alloc(8192);
 cm_submission q={.kernel=CM_GFX_PALETTE_EXPAND,.source=a,.destination=b,.auxiliary=p,.count=1027};
 CHECK(submit_result(q)==FR_UNSUPPORTED);caps(CM_RESIDENT_SELECTOR);CHECK(fr_get16(response.payload+4)==2);CHECK(fr_get32(response.payload+8)==0x3fff);CHECK(submit_result(q)==FR_UNSUPPORTED);
 caps(CM_GRAPHICS_SELECTOR);CHECK(fr_get16(response.payload+4)==3);CHECK(fr_get32(response.payload+8)==0x1fffff);
 caps(0);CHECK(fr_get16(response.payload+4)==1);CHECK(fr_get32(response.payload+8)==0xff); /* legacy query unchanged */
 uint8_t in[8192],second[8192],palette[512],expected[8192],got[8192];
 for(unsigned i=0;i<sizeof in;i++){in[i]=(uint8_t)(i*79+13);second[i]=(uint8_t)(i*31+7);}
 for(unsigned i=0;i<256;i++)putpixel(palette+2*i,(uint16_t)(i*233+0x29));
 write_bytes(a,0,in,sizeof in);write_bytes(aux,0,second,sizeof second);write_bytes(p,0,palette,512);
 q.source_offset=3;q.destination_offset=5;
 for(unsigned i=0;i<q.count;i++)memcpy(expected+2*i,palette+2*in[i+3],2);
 cm_ticket t=submit(q);CHECK(finish(t)==fr_crc32(expected,q.count*2));release(t);read_bytes(b,5,got,q.count*2);CHECK(!memcmp(got,expected,q.count*2));
 q=(cm_submission){.kernel=CM_GFX_BYTESWAP,.source=a,.destination=b,.source_offset=1,.destination_offset=3,.count=1027};
 for(unsigned i=0;i<q.count;i++){expected[2*i]=in[2*i+2];expected[2*i+1]=in[2*i+1];}
 t=submit(q);CHECK(finish(t)==fr_crc32(expected,q.count*2));release(t);read_bytes(b,3,got,q.count*2);CHECK(!memcmp(got,expected,q.count*2));
 q=(cm_submission){.kernel=CM_GFX_XOR,.source=a,.destination=b,.auxiliary=aux,.source_offset=7,.destination_offset=11,.count=2049};
 for(unsigned i=0;i<q.count;i++)expected[i]=in[i+7]^second[i];
 t=submit(q);CHECK(finish(t)==fr_crc32(expected,q.count));release(t);read_bytes(b,11,got,q.count);CHECK(!memcmp(got,expected,q.count));
 q=(cm_submission){.kernel=CM_GFX_BLEND,.source=a,.destination=b,.auxiliary=aux,.source_offset=1,.count=1027,.param0=137};
 for(unsigned i=0;i<q.count;i++){
  uint16_t f=pixel(in+1+2*i),bg=pixel(second+2*i);unsigned r=((f>>11)*137+(bg>>11)*118+127)/255,g=(((f>>5)&63)*137+((bg>>5)&63)*118+127)/255,blue=((f&31)*137+(bg&31)*118+127)/255;
  putpixel(expected+2*i,(uint16_t)((r<<11)|(g<<5)|blue));
 }
 t=submit(q);CHECK(finish(t)==fr_crc32(expected,q.count*2));release(t);read_bytes(b,0,got,q.count*2);CHECK(!memcmp(got,expected,q.count*2));
 q=(cm_submission){.kernel=CM_GFX_SCALE_NEAREST,.source=a,.destination=b,.source_offset=1,.destination_offset=7,.count=31*17,.param0=13|(9u<<16),.param1=31|(17u<<16)};
 for(unsigned y=0;y<17;y++)for(unsigned x=0;x<31;x++)memcpy(expected+2*(y*31+x),in+1+2*((y*9/17)*13+x*13/31),2);
 t=submit(q);CHECK(finish(t)==fr_crc32(expected,q.count*2));release(t);read_bytes(b,7,got,q.count*2);CHECK(!memcmp(got,expected,q.count*2));
 q=(cm_submission){.kernel=CM_GFX_COMPARE,.source=a,.auxiliary=aux,.count=4001};uint32_t differences=0;for(unsigned i=0;i<q.count;i++)differences+=in[i]!=second[i];
 t=submit(q);CHECK(finish(t)==differences);release(t);
 free_object(a);free_object(b);free_object(p);free_object(aux);
}
static void failures_publication_and_replay(void){
 init();caps(CM_GRAPHICS_SELECTOR);uint8_t data[2049],got[2049];for(unsigned i=0;i<sizeof data;i++)data[i]=(uint8_t)(i*93);
 fr_handle src=alloc(sizeof data),dst=alloc(sizeof data),palette=alloc(512);write_bytes(src,0,data,sizeof data);
 cm_submission q={.kernel=CM_GFX_XOR,.source=src,.destination=dst,.auxiliary=src,.count=1};CHECK(submit_result(q)==FR_BAD_REQUEST);
 q=(cm_submission){.kernel=CM_GFX_BYTESWAP,.source=src,.destination=dst,.count=1025};CHECK(submit_result(q)==FR_BOUNDS);
 q=(cm_submission){.kernel=CM_GFX_SCALE_NEAREST,.source=src,.destination=dst,.count=1,.param0=513|(1u<<16),.param1=1|(1u<<16)};CHECK(submit_result(q)==FR_BAD_REQUEST);
 q=(cm_submission){.kernel=CM_GFX_PALETTE_EXPAND,.source=src,.destination=dst,.auxiliary=palette,.count=1000,.deadline_us=10000};
 uint8_t body[64],copy[FR_SLOT],first[FR_SLOT];cm_submission_encode(body,&q);CHECK(fr_client_begin(&client,CM_SUBMIT,body,64,++request_id));memcpy(copy,client.request,FR_SLOT);
 CHECK(cm_service_exchange(&service,client.id,copy,first,++now));CHECK(cm_client_accept(&client,first,FR_SLOT,&response));cm_ticket t={fr_get32(response.payload+4),fr_get32(response.payload+8)};uint64_t submitted=service.stats.submitted;
 CHECK(cm_service_exchange(&service,client.id,copy,reply,++now));CHECK(!memcmp(first,reply,FR_SLOT));CHECK(service.stats.submitted==submitted);
 CHECK(cm_service_step(&service,++now));CHECK(service.jobs[t.id-1].progress==240);uint8_t range_body[16];range(range_body,src,0,1);CHECK(rpc(FR_READ,range_body,16)==FR_DENIED);
 CHECK(ticket_rpc(CM_CANCEL,t)==FR_OK);CHECK(fr_get16(response.payload+12)==CM_CANCELLED);release(t);range(range_body,dst,0,1);CHECK(rpc(FR_READ,range_body,16)==FR_BAD_HANDLE);
 read_bytes(src,0,got,sizeof got);CHECK(!memcmp(got,data,sizeof got));
 q=(cm_submission){.kernel=CM_GFX_PUBLISH,.source=src,.count=sizeof data,.param0=fr_crc32(data,sizeof data)^1};t=submit(q);
 while(service.jobs[t.id-1].state==CM_QUEUED||service.jobs[t.id-1].state==CM_RUNNING)CHECK(cm_service_step(&service,++now));
 CHECK(ticket_rpc(CM_POLL,t)==FR_OK);CHECK(fr_get16(response.payload+12)==CM_FAILED);release(t);uint32_t size=0;CHECK(fr_bank_local_writable(&bank,client.id,bank.epoch,src,&size)==FR_OK);
 q.param0^=1;t=submit(q);CHECK(finish(t)==q.param0);release(t);CHECK(fr_bank_local_writable(&bank,client.id,bank.epoch,src,&size)==FR_DENIED);
 q=(cm_submission){.kernel=CM_FILL,.destination=src,.count=10,.param0=5};CHECK(submit_result(q)==FR_DENIED);read_bytes(src,0,got,sizeof got);CHECK(!memcmp(got,data,sizeof got));
 q=(cm_submission){.kernel=CM_GFX_BYTESWAP,.source=palette,.destination=src,.count=10};CHECK(submit_result(q)==FR_DENIED);read_bytes(src,0,got,sizeof got);CHECK(!memcmp(got,data,sizeof got));
 q=(cm_submission){.kernel=CM_GFX_PUBLISH,.source=src,.count=sizeof data-1,.param0=0};CHECK(submit_result(q)==FR_BOUNDS);
 /* Client epoch change must require RG01 again, even when the ID is reused. */
 CHECK(fr_bank_bind(&bank,1,31));CHECK(fr_client_init(&client,1,101,31,bank.epoch));src=alloc(512);dst=alloc(512);
 q=(cm_submission){.kernel=CM_GFX_BYTESWAP,.source=src,.destination=dst,.count=10};CHECK(submit_result(q)==FR_UNSUPPORTED);caps(CM_GRAPHICS_SELECTOR);t=submit(q);finish(t);release(t);
 CHECK(fr_bank_reset(&bank,11));CHECK(fr_client_init(&client,1,101,31,11));CHECK(!cm_service_step(&service,++now));CHECK(cm_service_arm(&service,true));src=alloc(512);dst=alloc(512);q.source=src;q.destination=dst;CHECK(submit_result(q)==FR_UNSUPPORTED);
}
int main(void){negotiated_exact_operations();failures_publication_and_replay();printf("graphics service PASS checks=%u encoded_rpc=true physical=false\n",checks);return 0;}
