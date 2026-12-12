/* Actual ESPL encoded-RPC worker over reliable stdin/stdout pipes. Each process
 * owns a separate bank and service. This is host execution, not target emulation.
 * The controller polls bounded work and enforces its own finite process timeout. */
#include "cm_service.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef GFX_SOURCE_SHA
#define GFX_SOURCE_SHA "unverified-host-build"
#endif
#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#endif
static fr_bank bank;static cm_service service;
static uint8_t request[FR_SLOT],response[FR_SLOT];
static int number(const char *p,unsigned long low,unsigned long high,unsigned long *out){
 if(p[0]<'0'||p[0]>'9')return 0;
 char *end=NULL;errno=0;unsigned long v=strtoul(p,&end,10);if(errno||!p[0]||*end||v<low||v>high)return 0;*out=v;return 1;
}
int main(int argc,char **argv){
 if(argc==2&&!strcmp(argv[1],"--build-identity")){
  printf("{\"source_commit\":\"%s\",\"measurement_class\":\"compiled-host\",\"protocol\":\"ESPLv0/RG01\",\"physical_measurements\":false}\n",GFX_SOURCE_SHA);return 0;
 }
 unsigned long bank_id=101,owner=1,client_epoch=1,bank_epoch=1,capacity=2u*1024u*1024u;
 for(int i=1;i<argc;i+=2){
  unsigned long *destination=NULL,low=1,high=UINT32_MAX;
  if(!strcmp(argv[i],"--bank-id")){destination=&bank_id;high=65535;}
  else if(!strcmp(argv[i],"--owner-id")){destination=&owner;high=65535;}
  else if(!strcmp(argv[i],"--client-epoch"))destination=&client_epoch;
  else if(!strcmp(argv[i],"--bank-epoch"))destination=&bank_epoch;
  else if(!strcmp(argv[i],"--capacity")){destination=&capacity;low=65536;high=FR_CAPACITY;}
  if(!destination||i+1>=argc||!number(argv[i+1],low,high,destination)){
   fprintf(stderr,"usage: graphics_native_worker [--bank-id 101] [--owner-id 1] [--client-epoch 1] [--bank-epoch 1] [--capacity 2097152]\n");return 2;
  }
 }
 if(owner==bank_id)return 2;
#if defined(_WIN32)
 if(_setmode(_fileno(stdin),_O_BINARY)<0||_setmode(_fileno(stdout),_O_BINARY)<0)return 3;
#endif
 uint8_t *memory=calloc(1,capacity);if(!memory)return 4;
 if(!fr_bank_init(&bank,(uint16_t)bank_id,(uint32_t)bank_epoch,memory,(uint32_t)capacity)||
    !fr_bank_bind(&bank,(uint16_t)owner,(uint32_t)client_epoch)||!cm_service_init(&service,&bank)||!cm_service_arm(&service,true)){free(memory);return 5;}
 fprintf(stderr,"graphics_native_worker class=host-functional bank=%lu owner=%lu client_epoch=%lu bank_epoch=%lu capacity=%lu abi=RG01 slots=1024\n",bank_id,owner,client_epoch,bank_epoch,capacity);
 uint64_t logical_now=1;unsigned long requests=0;
 for(;;){
  size_t received=fread(request,1,FR_SLOT,stdin);
  if(!received&&feof(stdin))break;
  if(received!=FR_SLOT){fprintf(stderr,"truncated slot bytes=%zu\n",received);free(memory);return 6;}
  fr_frame decoded;if(!fr_decode(request,FR_SLOT,&decoded)||decoded.src!=owner||decoded.dst!=bank_id){fprintf(stderr,"invalid slot\n");free(memory);return 7;}
  if(!cm_service_exchange(&service,(uint16_t)owner,request,response,logical_now++)){fprintf(stderr,"exchange rejected\n");free(memory);return 8;}
  if(fwrite(response,1,FR_SLOT,stdout)!=FR_SLOT||fflush(stdout)){free(memory);return 9;}
  /* Logical scheduler clock intentionally is not a host performance clock.
   * Four fair service quanta per request; callers also measure wall time. */
  for(unsigned step=0;step<4;step++)if(!cm_service_step(&service,logical_now++))break;
  requests++;
 }
 cm_service_cancel_owner(&service,(uint16_t)owner);fprintf(stderr,"graphics_native_worker closed requests=%lu completed=%llu\n",requests,(unsigned long long)service.stats.completed);free(memory);return 0;
}
