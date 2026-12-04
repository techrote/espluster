#ifndef ESPL_TIMING005D_H
#define ESPL_TIMING005D_H
#include <stdint.h>
#include <stdbool.h>
/* Healthy-clock budget only; not independent CE protection.
 * Conservative instruction-cycle bounds including turnarounds and IRQ tail.
 * All clocks are integer divisors. Guard margin: 6 us allocation vs 8 us tCEM.
 */
enum { B005D_SERIAL=0,B005D_READ16=1,B005D_WRITE12=2 };
static inline bool b005d_timing(uint32_t sys,uint32_t request,unsigned kind,unsigned bits,uint32_t *divider){
    if(!divider || sys<120000000u || sys>150000000u || request<5000000u || request>18750000u)return false;
    uint32_t denom=4u*request;
    uint32_t div=(sys+denom-1u)/denom;
    uint32_t cycles;
    if(kind==B005D_SERIAL){if(bits!=8&&bits!=96)return false;cycles=4u*bits+8u;}
    else if(kind==B005D_READ16)cycles=224u;
    else if(kind==B005D_WRITE12)cycles=164u;
    else return false;
    if((uint64_t)cycles*div*1000000u>(uint64_t)sys*6u)return false;
    *divider=div;
    return true;
}
static inline bool b005d_id(const uint8_t id[8]){
    return id && id[0]==0x0du && id[1]==0x5du && (id[2]>>5)==2u;
}
#endif
