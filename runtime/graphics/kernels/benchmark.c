/* Actual local C timing control for the host encoded-worker crossover lab.
 * No target extrapolation, external device I/O or synthetic sleep costs. */
#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif
#include "gfx_kernels.h"
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <time.h>
#endif
static volatile uint32_t observed_crc;
static uint64_t now_ns(void){
#if defined(_WIN32)
 LARGE_INTEGER counter,frequency;
 if(!QueryPerformanceCounter(&counter)||!QueryPerformanceFrequency(&frequency))exit(10);
 return (uint64_t)((long double)counter.QuadPart*1000000000.0L/(long double)frequency.QuadPart);
#else
 struct timespec value;if(clock_gettime(CLOCK_MONOTONIC,&value))exit(10);
 return (uint64_t)value.tv_sec*UINT64_C(1000000000)+(uint64_t)value.tv_nsec;
#endif
}
static unsigned number(const char *s,unsigned maximum){
 if(s[0]<'0'||s[0]>'9')return 0;
 char *end=NULL;errno=0;unsigned long value=strtoul(s,&end,10);
 return errno||*end||!value||value>maximum?0:(unsigned)value;
}
static gxk_status operate(unsigned op,const uint8_t *a,const uint8_t *b,const uint8_t *indices,
 const uint8_t *palette,uint8_t *out,size_t pixels){
 if(op==0)return gxk_palette_expand(indices,palette,out,pixels);
 if(op==1)return gxk_copy(a,out,pixels*2);
 return gxk_xor(a,b,out,pixels*2);
}
int main(int argc,char **argv){
 if(argc!=6){fprintf(stderr,"usage: graphics_kernel_benchmark palette|copy|xor PIXELS ITERATIONS WARMUP kernel|kernel_crc\n");return 2;}
 unsigned op=!strcmp(argv[1],"palette")?0u:(!strcmp(argv[1],"copy")?1u:(!strcmp(argv[1],"xor")?2u:3u));
 unsigned pixels=number(argv[2],GXK_MAX_PIXELS),iterations=number(argv[3],1000000),warmup=number(argv[4],128);
 int with_crc=!strcmp(argv[5],"kernel_crc");
 if(op==3||!pixels||!iterations||!warmup||(!with_crc&&strcmp(argv[5],"kernel"))||
    (uint64_t)pixels*2u*iterations>UINT64_C(134217728))return 2;
 size_t bytes=(size_t)pixels*2;uint8_t *memory=malloc(bytes*4+pixels+512);if(!memory)return 3;
 uint8_t *a=memory,*b=a+bytes,*out=b+bytes,*reference=out+bytes,*indices=reference+bytes,*palette=indices+pixels;
 for(size_t i=0;i<bytes;i++){a[i]=(uint8_t)(i*79u+11u);b[i]=(uint8_t)(i*23u+7u);}
 for(size_t i=0;i<pixels;i++)indices[i]=(uint8_t)(i*11u+i/251u+19u);
 for(size_t i=0;i<512;i++)palette[i]=(uint8_t)(i*37u+i/17u);
 if(op==0)for(size_t i=0;i<pixels;i++){reference[2*i]=palette[2*indices[i]];reference[2*i+1]=palette[2*indices[i]+1];}
 else if(op==1)memcpy(reference,a,bytes);
 else for(size_t i=0;i<bytes;i++)reference[i]=a[i]^b[i];
 uint32_t expected=gxk_crc32_ref(reference,bytes);
 for(unsigned i=0;i<warmup;i++){
  if(operate(op,a,b,indices,palette,out,pixels)!=GXK_OK){free(memory);return 4;}
  if(with_crc)observed_crc=gxk_crc32_ref(out,bytes);
 }
 uint64_t begin=now_ns();
 for(unsigned i=0;i<iterations;i++){
  if(operate(op,a,b,indices,palette,out,pixels)!=GXK_OK){free(memory);return 4;}
  if(with_crc)observed_crc=gxk_crc32_ref(out,bytes);
 }
 uint64_t elapsed=now_ns()-begin;
 if(memcmp(reference,out,bytes)||gxk_crc32_ref(out,bytes)!=expected||(with_crc&&observed_crc!=expected)){free(memory);return 5;}
 printf("{\"measurement_class\":\"host-benchmark\",\"operation\":\"%s\",\"mode\":\"%s\",\"pixels\":%u,\"output_bytes\":%zu,\"iterations\":%u,\"warmup_calls\":%u,\"elapsed_ns\":%" PRIu64 ",\"ns_per_call\":%.6f,\"crc32\":\"%08" PRIx32 "\",\"exact\":true,\"verification_timed\":false,\"physical\":false}\n",argv[1],argv[5],pixels,bytes,iterations,warmup,elapsed,(double)elapsed/iterations,expected);
 free(memory);return 0;
}
