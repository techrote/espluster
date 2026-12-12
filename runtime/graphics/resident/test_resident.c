#include "gfx_resident.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define T(x) do { checks++;if(!(x)){fprintf(stderr,"FAIL %s:%d %s\n",__FILE__,__LINE__,#x);exit(1);} } while(0)
static uint8_t memory[256*1024];
static fr_bank bank;
static gr_store store;
static fr_client client;
static uint32_t job;
static void reset(void){
 memset(memory,0x98,sizeof memory);T(fr_bank_init(&bank,101,7,memory,sizeof memory));
 T(fr_bank_bind(&bank,1,9));T(gr_store_init(&store,&bank,1));
 T(fr_client_init(&client,1,101,9,7));job=0;
}
static enum fr_status wire(uint8_t kind,const uint8_t *p,size_t n){
 uint8_t reply[FR_SLOT];fr_frame result;
 T(fr_client_begin(&client,kind,p,n,++job));
 T(fr_bank_exchange(&bank,1,client.request,FR_SLOT,reply));
 T(fr_client_accept(&client,reply,FR_SLOT,&result));
 return (enum fr_status)fr_get16(result.payload);
}
static gfx_frame_description describe(uint32_t index,const uint8_t *p,uint32_t n){
 gfx_frame_description d={0};d.scene_generation=1;d.palette_generation=2;
 d.cancellation_generation=3;d.frame_index=index;d.width=n/2;d.height=1;
 d.stride_bytes=n;d.decoded_bytes=n;d.timestamp_us=(uint64_t)index*50000;
 d.reference_crc32=fr_crc32(p,n);d.pixel_format=GFX_RGB565_BE;return d;
}
static fr_handle frame(uint32_t index,const uint8_t *p,uint32_t n){
 gfx_frame_description d=describe(index,p,n);fr_handle h;
 T(gr_frame_alloc(&store,&d,n,d.reference_crc32,&h)==GR_OK);
 uint32_t pos=0;while(pos<n){uint32_t k=n-pos;if(k>FR_BLOCK)k=FR_BLOCK;
  T(gr_frame_write(&store,h,pos,p+pos,k)==GR_OK);pos+=k;}
 T(gr_frame_publish_begin(&store,h)==GR_OK);
 gr_status st;do{st=gr_frame_publish_step(&store,h);}while(st==GR_BUSY);
 T(st==GR_OK);return h;
}
static void lifecycle(void){
 reset();uint8_t bytes[1600],read[960];for(unsigned i=0;i<sizeof bytes;i++)bytes[i]=(uint8_t)(i*31+7);
 gfx_frame_description d=describe(0,bytes,sizeof bytes);fr_handle h;
 T(gr_frame_alloc(&store,&d,sizeof bytes,d.reference_crc32,&h)==GR_OK);
 T(gr_frame_read(&store,h,0,read,10)==GR_STATE);
 T(gr_frame_publish_begin(&store,h)==GR_STATE);
 T(gr_frame_write(&store,h,960,bytes+960,640)==GR_BOUNDS);
 T(gr_frame_write(&store,h,0,bytes,960)==GR_OK);
 T(gr_frame_write(&store,h,0,bytes,960)==GR_OK); /* exact duplicate */
 bytes[0]^=1;T(gr_frame_write(&store,h,0,bytes,960)==GR_INTEGRITY);bytes[0]^=1;
 T(gr_frame_write(&store,h,960,bytes+960,640)==GR_OK);
 T(gr_frame_publish_begin(&store,h)==GR_OK);
 T(gr_frame_write(&store,h,0,bytes,1)==GR_STATE);
 T(fr_bank_local_write(&bank,1,7,h,0,bytes,1)==FR_DENIED);
 T(gr_frame_publish_step(&store,h)==GR_BUSY);
 T(gr_frame_read(&store,h,0,read,10)==GR_STATE);
 T(gr_frame_publish_step(&store,h)==GR_OK);
 T(gr_frame_read(&store,h,0,read,sizeof read)==GR_OK);T(!memcmp(read,bytes,sizeof read));
 uint8_t p[28]={0};fr_put32(p,h.id);fr_put32(p+4,h.generation);fr_put32(p+12,1);p[16]=99;
 T(wire(FR_WRITE,p,17)==FR_DENIED);T(wire(FR_FILL,p,17)==FR_DENIED);
 fr_put32(p+12,h.id);fr_put32(p+16,h.generation);fr_put32(p+24,1);
 T(wire(FR_COPY,p,28)==FR_DENIED);
 gr_borrow_ticket b;T(gr_frame_acquire(&store,h,&b)==GR_OK);
 T(gr_frame_free(&store,h)==GR_STATE);T(!fr_bank_reset(&bank,8));T(!fr_bank_bind(&bank,1,10));
 T(gr_frame_quarantine(&store,b)==GR_QUARANTINED);
 T(gr_frame_retire(&store,b,false)==GR_QUARANTINED);T(gr_frame_free(&store,h)==GR_STATE);
 T(gr_frame_retire(&store,b,true)==GR_OK);T(gr_frame_retire(&store,b,true)==GR_HANDLE);
 T(gr_frame_free(&store,h)==GR_OK);T(gr_frame_read(&store,h,0,read,1)==GR_HANDLE);
 fr_handle replacement=frame(0,bytes,64);T(replacement.id==h.id&&replacement.generation>h.generation);
 T(gr_frame_read(&store,h,0,read,1)==GR_HANDLE);
 T(fr_bank_bind(&bank,1,10));T(gr_frame_info(&store,replacement,(gr_frame *)&store.scratch)==GR_STALE);
}
static void sequence_tests(void){
 reset();uint8_t p[64];for(unsigned i=0;i<64;i++)p[i]=(uint8_t)i;
 fr_handle frames[3];for(unsigned i=0;i<3;i++)frames[i]=frame(i,p,sizeof p);
 gr_sequence_ticket q;fr_handle wrong[3]={frames[1],frames[0],frames[2]};
 T(gr_sequence_create(&store,wrong,3,&q)==GR_STATE);
 T(gr_sequence_create(&store,frames,3,&q)==GR_OK);
 T(gr_frame_free(&store,frames[1])==GR_STATE);
 fr_handle h;T(gr_sequence_frame(&store,q,2,&h)==GR_OK);T(h.id==frames[2].id);
 T(gr_sequence_frame(&store,q,3,&h)==GR_BOUNDS);
 gr_borrow_ticket b;T(gr_frame_acquire(&store,frames[1],&b)==GR_OK);
 T(gr_sequence_cancel(&store,q)==GR_OK);T(gr_sequence_frame(&store,q,0,&h)==GR_HANDLE);
 T(gr_frame_free(&store,frames[0])==GR_OK);T(gr_frame_free(&store,frames[1])==GR_STATE);
 T(gr_frame_quarantine(&store,b)==GR_QUARANTINED);T(gr_frame_retire(&store,b,true)==GR_OK);
 T(gr_frame_free(&store,frames[1])==GR_OK);T(gr_frame_free(&store,frames[2])==GR_OK);
 reset();frames[0]=frame(0,p,sizeof p);frames[1]=frame(1,p,sizeof p);
 store.frames[frames[1].id-1].description.palette_generation++;
 T(gr_sequence_create(&store,frames,2,&q)==GR_STATE);
 T(bank.objects[frames[0].id-1].borrows==0);T(gr_frame_free(&store,frames[0])==GR_OK);
}
static void negative_controls(void){
 reset();uint8_t p[64]={0};gfx_frame_description d=describe(0,p,sizeof p);fr_handle h;
 T(gr_frame_alloc(&store,&d,64,d.reference_crc32^1,&h)==GR_INTEGRITY);
 T(gr_frame_alloc(&store,&d,64,d.reference_crc32,&h)==GR_OK);
 p[22]=1;T(gr_frame_write(&store,h,0,p,64)==GR_OK);T(gr_frame_publish_begin(&store,h)==GR_OK);
 T(gr_frame_publish_step(&store,h)==GR_INTEGRITY);T(gr_frame_read(&store,h,0,p,1)==GR_STATE);
 T(gr_frame_free(&store,h)==GR_OK);
 d.width=UINT32_MAX;T(gr_frame_alloc(&store,&d,64,0,&h)==GR_ARGUMENT);
 reset();memset(p,0,sizeof p);h=frame(0,p,sizeof p);gr_borrow_ticket b[GR_BORROWS+1];
 for(unsigned i=0;i<GR_BORROWS;i++)T(gr_frame_acquire(&store,h,&b[i])==GR_OK);
 T(gr_frame_acquire(&store,h,&b[GR_BORROWS])==GR_CAPACITY);
 fr_bank_quarantine(&bank);T(gr_frame_retire(&store,b[0],true)==GR_OK);
 for(unsigned i=1;i<GR_BORROWS;i++)T(gr_frame_retire(&store,b[i],true)==GR_OK);
 T(gr_frame_free(&store,h)==GR_OK);
 reset();for(unsigned i=0;i<GR_FRAMES;i++)h=frame(i,p,sizeof p);
 d=describe(32,p,sizeof p);T(gr_frame_alloc(&store,&d,64,d.reference_crc32,&h)==GR_CAPACITY);
 T(bank.stats.live_objects==GR_FRAMES);
}
int main(void){lifecycle();sequence_tests();negative_controls();printf("resident graphics: %u checks PASS (host functional; physical NOT_RUN)\n",checks);return 0;}
