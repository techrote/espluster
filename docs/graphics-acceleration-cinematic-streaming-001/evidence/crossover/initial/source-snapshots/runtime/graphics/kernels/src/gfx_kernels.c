#include "gfx_kernels.h"
#include <limits.h>
#include <string.h>

#if defined(GXK_ENABLE_S3_PIE) && GXK_ENABLE_S3_PIE
#if !defined(__XTENSA__)
#error "S3 PIE requires the pinned ESP32-S3 Xtensa target; use portable defaults on hosts"
#endif
/* Private task-context-only helpers. Q registers are caller-saved under the
 * pinned S3 ABI; IDF 5.5.1's CP3 handler owns task preemption save/restore.
 * Every pointer must be 16-byte aligned. Neither helper accepts byte tails. */
extern void gxk_s3_xor_blocks(const uint8_t *,const uint8_t *,uint8_t *,size_t);
extern void gxk_s3_copy_blocks(const uint8_t *,uint8_t *,size_t);
#endif

static int span(const void *a,size_t n){return n==0||(a&&n<=UINTPTR_MAX-(uintptr_t)a);}
static int overlap(const void *a,size_t an,const void *b,size_t bn){
 if(!an||!bn)return 0;
 return (uintptr_t)a<(uintptr_t)b+bn&&(uintptr_t)b<(uintptr_t)a+an;
}
static gxk_status one(const uint8_t *a,uint8_t *d,size_t n,int inplace){
 if(n>GXK_MAX_BYTES)return GXK_BOUNDS;
 if(!span(a,n)||!span(d,n))return GXK_ARGUMENT;
 return overlap(a,n,d,n)&&(!inplace||a!=d)?GXK_ALIAS:GXK_OK;
}
static gxk_status pair(const uint8_t *a,const uint8_t *b,uint8_t *d,size_t n){
 gxk_status e=one(a,d,n,1);if(e!=GXK_OK)return e;
 return one(b,d,n,1);
}
static uint16_t be16(const uint8_t *p){return (uint16_t)(((uint16_t)p[0]<<8)|p[1]);}
static void put16(uint8_t *p,uint16_t v){p[0]=(uint8_t)(v>>8);p[1]=(uint8_t)v;}
gxk_capabilities gxk_get_capabilities(void){
 /* This flag means compiled ISA candidate, not measured acceleration. */
 gxk_capabilities c={1,0x7ffu,GXK_MAX_PIXELS,GXK_MAX_BYTES,1,0,1,0};
#if defined(GXK_ENABLE_S3_PIE) && GXK_ENABLE_S3_PIE
 c.has_target_simd=1;
#endif
 return c;
}
gxk_status gxk_copy(const uint8_t *s,uint8_t *d,size_t n){
 if(n>GXK_MAX_BYTES)return GXK_BOUNDS;
 if(!span(s,n)||!span(d,n))return GXK_ARGUMENT;
#if defined(GXK_ENABLE_S3_PIE) && GXK_ENABLE_S3_PIE
 if(n>=16&&!(((uintptr_t)s|(uintptr_t)d)&15u)&&!overlap(s,n,d,n)){
  size_t blocks=n/16;gxk_s3_copy_blocks(s,d,blocks);
  size_t done=blocks*16;if(done<n)memcpy(d+done,s+done,n-done);
  return GXK_OK;
 }
#endif
 if(n)memmove(d,s,n);
 return GXK_OK;
}
static gxk_status palette_args(const uint8_t *s,const uint8_t *p,uint8_t *d,size_t n){
 if(n>GXK_MAX_PIXELS)return GXK_BOUNDS;
 if(!n)return GXK_OK;
 if(!span(s,n)||!span(p,512)||!span(d,2*n))return GXK_ARGUMENT;
 if(overlap(s,n,d,2*n)||overlap(p,512,d,2*n))return GXK_ALIAS;
 return GXK_OK;
}
gxk_status gxk_palette_expand_ref(const uint8_t *s,const uint8_t p[512],uint8_t *d,size_t n){
 gxk_status e=palette_args(s,p,d,n);if(e!=GXK_OK)return e;
 for(size_t i=0;i<n;i++){d[2*i]=p[2*s[i]];d[2*i+1]=p[2*s[i]+1];}
 return GXK_OK;
}
gxk_status gxk_palette_expand(const uint8_t *s,const uint8_t p[512],uint8_t *d,size_t n){
 gxk_status e=palette_args(s,p,d,n);if(e!=GXK_OK)return e;size_t i=0;
 /* Independent palette loads, four pixel stores; safe at arbitrary alignment. */
 for(;i+4<=n;i+=4){
  const uint8_t *a=p+2*s[i],*b=p+2*s[i+1],*c=p+2*s[i+2],*f=p+2*s[i+3];
  d[2*i]=a[0];d[2*i+1]=a[1];d[2*i+2]=b[0];d[2*i+3]=b[1];
  d[2*i+4]=c[0];d[2*i+5]=c[1];d[2*i+6]=f[0];d[2*i+7]=f[1];
 }
 for(;i<n;i++){d[2*i]=p[2*s[i]];d[2*i+1]=p[2*s[i]+1];}
 return GXK_OK;
}
gxk_status gxk_byteswap16_ref(const uint8_t *s,uint8_t *d,size_t n){
 if(n>GXK_MAX_PIXELS)return GXK_BOUNDS;
 gxk_status e=one(s,d,n*2,1);if(e!=GXK_OK)return e;
 for(size_t i=0;i<n;i++){uint8_t a=s[2*i],b=s[2*i+1];d[2*i]=b;d[2*i+1]=a;}
 return GXK_OK;
}
gxk_status gxk_byteswap16(const uint8_t *s,uint8_t *d,size_t n){
 if(n>GXK_MAX_PIXELS)return GXK_BOUNDS;
 gxk_status e=one(s,d,n*2,1);if(e!=GXK_OK)return e;
 size_t i=0;
 for(;i+2<=n;i+=2){uint32_t v;memcpy(&v,s+2*i,4);v=((v&UINT32_C(0x00ff00ff))<<8)|((v&UINT32_C(0xff00ff00))>>8);memcpy(d+2*i,&v,4);}
 if(i<n){uint8_t a=s[2*i],b=s[2*i+1];d[2*i]=b;d[2*i+1]=a;}
 return GXK_OK;
}
gxk_status gxk_xor_ref(const uint8_t *a,const uint8_t *b,uint8_t *d,size_t n){
 gxk_status e=pair(a,b,d,n);if(e!=GXK_OK)return e;for(size_t i=0;i<n;i++)d[i]=a[i]^b[i];
 return GXK_OK;
}
gxk_status gxk_xor(const uint8_t *a,const uint8_t *b,uint8_t *d,size_t n){
 gxk_status e=pair(a,b,d,n);if(e!=GXK_OK)return e;size_t i=0;
#if defined(GXK_ENABLE_S3_PIE) && GXK_ENABLE_S3_PIE
 if(n>=16&&!(((uintptr_t)a|(uintptr_t)b|(uintptr_t)d)&15u)){
  size_t blocks=n/16;gxk_s3_xor_blocks(a,b,d,blocks);i=blocks*16;
 }
#endif
 for(;i+16<=n;i+=16)for(unsigned k=0;k<16;k+=4){uint32_t x,y;memcpy(&x,a+i+k,4);memcpy(&y,b+i+k,4);x^=y;memcpy(d+i+k,&x,4);}
 for(;i<n;i++)d[i]=a[i]^b[i];
 return GXK_OK;
}
static uint16_t blend_ref(uint16_t f,uint16_t b,unsigned a){
 unsigned r=(((f>>11)&31)*a+((b>>11)&31)*(255-a)+127)/255;
 unsigned g=(((f>>5)&63)*a+((b>>5)&63)*(255-a)+127)/255;
 unsigned z=((f&31)*a+(b&31)*(255-a)+127)/255;
 return (uint16_t)((r<<11)|(g<<5)|z);
}
/* Division by 255 exact over this range after rounding numerator. */
static unsigned div255(unsigned v){return (v+1+(v>>8))>>8;}
static uint16_t blend_packed(uint16_t f,uint16_t b,unsigned a){
 unsigned r=div255((f>>11)*a+(b>>11)*(255-a)+127);
 unsigned g=div255(((f>>5)&63)*a+((b>>5)&63)*(255-a)+127);
 unsigned z=div255((f&31)*a+(b&31)*(255-a)+127);
 return (uint16_t)((r<<11)|(g<<5)|z);
}
gxk_status gxk_blend565_ref(const uint8_t *f,const uint8_t *b,uint8_t *d,size_t n,uint8_t a){
 if(n>GXK_MAX_PIXELS)return GXK_BOUNDS;
 gxk_status e=pair(f,b,d,n*2);if(e!=GXK_OK)return e;
 for(size_t i=0;i<n;i++)put16(d+2*i,blend_ref(be16(f+2*i),be16(b+2*i),a));
 return GXK_OK;
}
gxk_status gxk_blend565(const uint8_t *f,const uint8_t *b,uint8_t *d,size_t n,uint8_t a){
 if(n>GXK_MAX_PIXELS)return GXK_BOUNDS;
 gxk_status e=pair(f,b,d,n*2);if(e!=GXK_OK)return e;
 for(size_t i=0;i<n;i++)put16(d+2*i,blend_packed(be16(f+2*i),be16(b+2*i),a));
 return GXK_OK;
}
gxk_status gxk_index_composite(const uint8_t *s,const uint8_t p[512],const uint8_t *b,uint8_t *d,size_t n,uint8_t transparent){
 gxk_status e=palette_args(s,p,d,n);if(e!=GXK_OK)return e;e=one(b,d,n*2,1);if(e!=GXK_OK)return e;
 for(size_t i=0;i<n;i++){const uint8_t *pixel=s[i]==transparent?b+2*i:p+2*s[i];d[2*i]=pixel[0];d[2*i+1]=pixel[1];}
 return GXK_OK;
}
static gxk_status scale_args(const uint8_t *s,uint32_t sw,uint32_t sh,uint8_t *d,uint32_t w,uint32_t h){
 if(!sw||!sh||!w||!h||sw>GXK_MAX_EDGE||sh>GXK_MAX_EDGE||w>GXK_MAX_EDGE||h>GXK_MAX_EDGE)return GXK_BOUNDS;
 size_t in=(size_t)sw*sh*2,out=(size_t)w*h*2;
 if(!span(s,in)||!span(d,out))return GXK_ARGUMENT;
 return overlap(s,in,d,out)?GXK_ALIAS:GXK_OK;
}
gxk_status gxk_scale_nearest(const uint8_t *s,uint32_t sw,uint32_t sh,uint8_t *d,uint32_t w,uint32_t h){
 gxk_status e=scale_args(s,sw,sh,d,w,h);if(e!=GXK_OK)return e;
 for(uint32_t y=0;y<h;y++)for(uint32_t x=0;x<w;x++){const uint8_t *p=s+2*((y*sh/h)*sw+x*sw/w);size_t i=2*((size_t)y*w+x);d[i]=p[0];d[i+1]=p[1];}
 return GXK_OK;
}
gxk_status gxk_scale_bilinear(const uint8_t *s,uint32_t sw,uint32_t sh,uint8_t *d,uint32_t w,uint32_t h){
 gxk_status e=scale_args(s,sw,sh,d,w,h);if(e!=GXK_OK)return e;
 for(uint32_t y=0;y<h;y++){
  uint32_t yy=h==1?0:(uint32_t)(((uint64_t)y*(sh-1)*65536)/(h-1)),y0=yy>>16,y1=y0+1<sh?y0+1:y0,fy=yy&65535;
  for(uint32_t x=0;x<w;x++){
   uint32_t xx=w==1?0:(uint32_t)(((uint64_t)x*(sw-1)*65536)/(w-1)),x0=xx>>16,x1=x0+1<sw?x0+1:x0,fx=xx&65535;
   uint16_t p[4]={be16(s+2*(y0*sw+x0)),be16(s+2*(y0*sw+x1)),be16(s+2*(y1*sw+x0)),be16(s+2*(y1*sw+x1))};
   uint64_t a[4]={(uint64_t)(65536-fx)*(65536-fy),(uint64_t)fx*(65536-fy),(uint64_t)(65536-fx)*fy,(uint64_t)fx*fy};
   uint64_t r=UINT64_C(1)<<31,g=r,b=r;for(unsigned k=0;k<4;k++){r+=(p[k]>>11)*a[k];g+=((p[k]>>5)&63)*a[k];b+=(p[k]&31)*a[k];}
   put16(d+2*((size_t)y*w+x),(uint16_t)(((r>>32)<<11)|((g>>32)<<5)|(b>>32)));
  }
 }
 return GXK_OK;
}
gxk_status gxk_compare(const uint8_t *a,const uint8_t *b,size_t n,uint32_t *count){
 if(!count||n>GXK_MAX_BYTES||!span(a,n)||!span(b,n))return GXK_ARGUMENT;
 uint32_t result=0;for(size_t i=0;i<n;i++)result+=(a[i]!=b[i]);*count=result;
 return GXK_OK;
}
gxk_status gxk_dirty_tiles(const uint8_t *a,const uint8_t *b,uint32_t w,uint32_t h,uint32_t tw,uint32_t th,uint8_t *out,size_t cap,uint32_t *changed,uint32_t *covered){
 if(!w||!h||w>GXK_MAX_EDGE||h>GXK_MAX_EDGE||!tw||!th||tw>GXK_MAX_EDGE||th>GXK_MAX_EDGE)return GXK_BOUNDS;
 size_t n=(size_t)w*h*2,columns=(w+tw-1)/tw,rows=(h+th-1)/th,tiles=columns*rows;
 if(cap<tiles)return GXK_CAPACITY;
 if(!span(a,n)||!span(b,n)||!span(out,tiles)||!changed||!covered)return GXK_ARGUMENT;
 if(overlap(a,n,out,tiles)||overlap(b,n,out,tiles))return GXK_ALIAS;
 memset(out,0,tiles);uint32_t c=0,v=0;
 for(uint32_t y=0;y<h;y++)for(uint32_t x=0;x<w;x++){size_t i=2*((size_t)y*w+x);if(a[i]!=b[i]||a[i+1]!=b[i+1]){c++;out[(y/th)*columns+x/tw]=1;}}
 for(uint32_t y=0;y<rows;y++)for(uint32_t x=0;x<columns;x++)if(out[y*columns+x]){uint32_t ww=w-x*tw,hh=h-y*th;if(ww>tw)ww=tw;if(hh>th)hh=th;v+=ww*hh;}
 *changed=c;*covered=v;
 return GXK_OK;
}
uint32_t gxk_crc32_ref(const uint8_t *p,size_t n){
 uint32_t c=UINT32_MAX;for(size_t i=0;i<n;i++){c^=p[i];for(unsigned b=0;b<8;b++)c=(c>>1)^(UINT32_C(0xedb88320)&(0u-(c&1u)));}return ~c;
}
uint32_t gxk_crc32(const uint8_t *p,size_t n){
 static const uint32_t table[16]={0x00000000,0x1db71064,0x3b6e20c8,0x26d930ac,0x76dc4190,0x6b6b51f4,0x4db26158,0x5005713c,0xedb88320,0xf00f9344,0xd6d6a3e8,0xcb61b38c,0x9b64c2b0,0x86d3d2d4,0xa00ae278,0xbdbdf21c};
 uint32_t c=UINT32_MAX;for(size_t i=0;i<n;i++){c^=p[i];c=(c>>4)^table[c&15];c=(c>>4)^table[c&15];}return ~c;
}
