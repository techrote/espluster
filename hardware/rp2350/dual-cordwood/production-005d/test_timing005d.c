#include "timing005d.h"
#include <assert.h>
#include <stdio.h>
int main(void){
 uint32_t d=0;
 assert(b005d_timing(150000000,18750000,B005D_READ16,0,&d)&&d==2);
 assert(b005d_timing(120000000,18750000,B005D_SERIAL,96,&d)&&d==2);
 assert(!b005d_timing(150000000,5000000,B005D_READ16,0,&d));
 assert(!b005d_timing(150000000,5000000,B005D_SERIAL,96,&d));
 assert(!b005d_timing(150000000,18750000,B005D_SERIAL,95,&d));
 assert(!b005d_timing(150000000,37500000,B005D_WRITE12,0,&d));
 assert(!b005d_timing(0,18750000,B005D_WRITE12,0,&d));
 uint8_t id[8]={0x0d,0x5d,0x40};assert(b005d_id(id));id[0]=0;assert(!b005d_id(id));id[0]=0x0d;id[1]=0x55;assert(!b005d_id(id));id[1]=0x5d;id[2]=0x20;assert(!b005d_id(id));
 unsigned ok=0,bad=0;
 for(uint32_t s=120000000;s<=150000000;s+=1000000)for(uint32_t h=5000000;h<=18750000;h+=250000)for(unsigned k=0;k<3;k++){
  if(b005d_timing(s,h,k,k==0?96:0,&d)){uint32_t c=k==0?392u:k==1?224u:164u;assert((uint64_t)c*d*1000000u<=(uint64_t)s*6u);assert((uint64_t)d*4*h>=s);ok++;}else bad++;
 }
 printf("healthy-clock planner accepted %u rejected %u; ID negatives passed\n",ok,bad);return 0;
}
