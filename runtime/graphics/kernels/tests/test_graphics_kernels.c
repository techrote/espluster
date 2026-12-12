#include "gfx_kernels.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned long checks;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL %s:%d %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
static uint32_t random_state=0x715d9a37;
static uint8_t random_byte(void){random_state^=random_state<<13;random_state^=random_state>>17;random_state^=random_state<<5;return (uint8_t)random_state;}
static void fill(uint8_t *p,size_t n){for(size_t i=0;i<n;i++)p[i]=random_byte();}
static uint16_t u16(const uint8_t *p){return (uint16_t)((p[0]<<8)|p[1]);}
static void basic(void){
 uint8_t a[4099],b[4099],out[8198],ref[8198],pal[515];fill(a,sizeof a);fill(b,sizeof b);fill(pal,sizeof pal);
 const size_t sizes[]={0,1,2,3,4,7,8,15,16,17,31,32,63,127,239,240,319,320,511,1023,2047,4096};
 for(unsigned offset=0;offset<3;offset++)for(unsigned k=0;k<sizeof sizes/sizeof *sizes;k++){
  size_t n=sizes[k];memset(out,0xa5,sizeof out);memset(ref,0xa5,sizeof ref);
  CHECK(gxk_palette_expand_ref(a+offset,pal+1,ref+offset,n)==GXK_OK);
  CHECK(gxk_palette_expand(a+offset,pal+1,out+offset,n)==GXK_OK);CHECK(!memcmp(out,ref,sizeof out));
  for(size_t i=0;i<n;i++)CHECK(u16(out+offset+2*i)==u16(pal+1+2*a[offset+i]));
  CHECK(gxk_byteswap16_ref(a+offset,ref+offset,n/2)==GXK_OK);
  CHECK(gxk_byteswap16(a+offset,out+offset,n/2)==GXK_OK);CHECK(!memcmp(out,ref,sizeof out));
  CHECK(gxk_xor_ref(a+offset,b+offset,ref+offset,n)==GXK_OK);
  CHECK(gxk_xor(a+offset,b+offset,out+offset,n)==GXK_OK);CHECK(!memcmp(out,ref,sizeof out));
  CHECK(gxk_crc32_ref(a+offset,n)==gxk_crc32(a+offset,n));
  for(unsigned alpha=0;alpha<256;alpha+=17){
   CHECK(gxk_blend565_ref(a+offset,b+offset,ref+offset,n/2,(uint8_t)alpha)==GXK_OK);
   CHECK(gxk_blend565(a+offset,b+offset,out+offset,n/2,(uint8_t)alpha)==GXK_OK);CHECK(!memcmp(out,ref,sizeof out));
  }
 }
 CHECK(gxk_crc32((const uint8_t *)"123456789",9)==UINT32_C(0xcbf43926));
 CHECK(gxk_crc32(NULL,0)==0);CHECK(gxk_byteswap16(NULL,NULL,0)==GXK_OK);
 CHECK(gxk_palette_expand(NULL,NULL,NULL,0)==GXK_OK);CHECK(gxk_xor(NULL,NULL,NULL,0)==GXK_OK);
 CHECK(gxk_byteswap16(a,a+1,8)==GXK_ALIAS);CHECK(gxk_xor(a,b,a+1,8)==GXK_ALIAS);
 CHECK(gxk_palette_expand(a,pal,a,8)==GXK_ALIAS);CHECK(gxk_palette_expand(a,pal,pal+1,8)==GXK_ALIAS);
 CHECK(gxk_blend565(a,b,a+1,8,127)==GXK_ALIAS);CHECK(gxk_byteswap16(NULL,out,1)==GXK_ARGUMENT);
 CHECK(gxk_xor(a,b,out,GXK_MAX_BYTES+1u)==GXK_BOUNDS);
 CHECK(gxk_palette_expand(a,pal,out,GXK_MAX_PIXELS+1u)==GXK_BOUNDS);
 memcpy(out,a,100);memcpy(ref,a,100);CHECK(gxk_copy(out,out+1,99)==GXK_OK);memmove(ref+1,ref,99);CHECK(!memcmp(out,ref,100));
 memcpy(out,a,99);CHECK(gxk_byteswap16(out,out,49)==GXK_OK);CHECK(gxk_byteswap16(out,out,49)==GXK_OK);CHECK(!memcmp(out,a,99));
 memcpy(out,a,99);CHECK(gxk_xor(out,b,out,99)==GXK_OK);CHECK(gxk_xor(out,b,out,99)==GXK_OK);CHECK(!memcmp(out,a,99));
 CHECK(gxk_index_composite(a,pal,b,out,100,a[15])==GXK_OK);
 for(unsigned i=0;i<100;i++)CHECK(u16(out+2*i)==u16(a[i]==a[15]?b+2*i:pal+2*a[i]));
}
static void all_blend_channels(void){
 uint8_t f[2],b[2],d[2],r[2];
 /* Exhaust each pair of six-bit channel values and every alpha; carry-free
  * placement also exercises both five-bit channels at their own extremes. */
 for(unsigned a=0;a<256;a++)for(unsigned x=0;x<64;x++)for(unsigned y=0;y<64;y++){
  uint16_t ff=(uint16_t)(((x&31)<<11)|(x<<5)|(x&31)),bb=(uint16_t)(((y&31)<<11)|(y<<5)|(y&31));
  f[0]=(uint8_t)(ff>>8);f[1]=(uint8_t)ff;b[0]=(uint8_t)(bb>>8);b[1]=(uint8_t)bb;
  CHECK(gxk_blend565_ref(f,b,r,1,(uint8_t)a)==GXK_OK);CHECK(gxk_blend565(f,b,d,1,(uint8_t)a)==GXK_OK);CHECK(!memcmp(d,r,2));
 }
}
static void scaling_and_regions(void){
 uint8_t src[13*9*2],out[19*17*2],copy[sizeof out],dirty[20];fill(src,sizeof src);
 CHECK(gxk_scale_nearest(src,13,9,out,19,17)==GXK_OK);
 for(unsigned y=0;y<17;y++)for(unsigned x=0;x<19;x++)CHECK(u16(out+2*(y*19+x))==u16(src+2*((y*9/17)*13+x*13/19)));
 CHECK(gxk_scale_bilinear(src,13,9,out,13,9)==GXK_OK);CHECK(!memcmp(src,out,sizeof src));
 CHECK(gxk_scale_bilinear(src,1,1,out,19,17)==GXK_OK);for(unsigned i=0;i<19*17;i++)CHECK(u16(out+2*i)==u16(src));
 CHECK(gxk_scale_nearest(src,13,9,src,13,9)==GXK_ALIAS);CHECK(gxk_scale_nearest(src,0,9,out,19,17)==GXK_BOUNDS);
 CHECK(gxk_scale_bilinear(src,1025,1,out,1,1)==GXK_BOUNDS);
 CHECK(gxk_scale_nearest(src,13,9,out,19,17)==GXK_OK);memcpy(copy,out,sizeof out);
 out[0]^=1;out[2*(18+16*19)+1]^=1;uint32_t changed=9,covered=9;
 CHECK(gxk_dirty_tiles(out,copy,19,17,8,8,dirty,sizeof dirty,&changed,&covered)==GXK_OK);
 CHECK(changed==2);CHECK(covered==64+3);CHECK(dirty[0]&&dirty[8]);
 for(unsigned i=1;i<8;i++)CHECK(!dirty[i]);
 uint32_t bytes;CHECK(gxk_compare(out,copy,sizeof out,&bytes)==GXK_OK);CHECK(bytes==2);
 CHECK(gxk_dirty_tiles(out,copy,19,17,8,8,dirty,8,&changed,&covered)==GXK_CAPACITY);
 CHECK(gxk_dirty_tiles(out,copy,19,17,8,8,out,sizeof out,&changed,&covered)==GXK_ALIAS);
 /* Negative control: verifier must find an intentionally corrupted result. */
 CHECK(gxk_xor(src,src,out,sizeof src)==GXK_OK);memset(copy,0,sizeof src);out[7]=1;
 CHECK(gxk_compare(out,copy,sizeof src,&bytes)==GXK_OK);CHECK(bytes==1);CHECK(gxk_crc32(out,sizeof src)!=gxk_crc32(copy,sizeof src));
}
int main(void){basic();all_blend_channels();scaling_and_regions();printf("graphics kernels PASS checks=%lu class=host-functional target_simd=0\n",checks);return 0;}
