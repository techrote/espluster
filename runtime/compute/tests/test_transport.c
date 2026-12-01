#include "cm_transport.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
static cm_link_ticket queue(cm_link *l,uint64_t now,uint64_t deadline,unsigned tag){
 cm_link_ticket t;uint8_t *tx,*rx;CHECK(cm_link_claim(l,&t,&tx,&rx)==CM_LINK_OK);
 CHECK(!((uintptr_t)tx&3u)&&!((uintptr_t)rx&3u));
 for(unsigned i=0;i<CM_LINK_SLOT_BYTES;i++)tx[i]=(uint8_t)(tag+i*17u);
 CHECK(cm_link_submit(l,t,now,deadline)==CM_LINK_OK);return t;
}
static void finish(cm_link *l,cm_link_ticket expected,uint64_t now){
 cm_link_ticket t;const uint8_t *tx,*result;uint8_t *rx;
 CHECK(cm_link_next(l,now,&t,&tx,&rx)==CM_LINK_OK);
 CHECK(t.index==expected.index&&t.generation==expected.generation);
 CHECK(cm_link_recycle(l,t)==CM_LINK_BUSY);
 CHECK(cm_link_result(l,t,&result)==CM_LINK_BUSY&&!result);
 memcpy(rx,tx,CM_LINK_SLOT_BYTES);
 CHECK(cm_link_dma_complete(l,t,1024,1024,true,now+10)==CM_LINK_OK);
 CHECK(cm_link_result(l,t,&result)==CM_LINK_BUSY&&!result);
 CHECK(cm_link_released(l,t,now+12)==CM_LINK_OK);
 CHECK(cm_link_result(l,t,&result)==CM_LINK_OK&&result==rx);
 CHECK(!memcmp(tx,result,1024));CHECK(cm_link_recycle(l,t)==CM_LINK_OK);
 CHECK(cm_link_recycle(l,t)==CM_LINK_BAD_TICKET);
}
static void lifecycle(void){
 cm_link l;cm_link_ticket t;uint8_t *tx,*rx;const uint8_t *result;
 cm_link_init(&l,0);CHECK(cm_link_claim(&l,&t,&tx,&rx)==CM_LINK_NOT_ARMED);
 CHECK(cm_link_arm(&l,0,2)==CM_LINK_BAD_ARGUMENT);CHECK(cm_link_arm(&l,1,2)==CM_LINK_OK);
 CHECK(cm_link_arm(&l,1,2)==CM_LINK_BUSY);
 cm_link_ticket a=queue(&l,10,100,3),b=queue(&l,11,110,7);
 CHECK(cm_link_claim(&l,&t,&tx,&rx)==CM_LINK_BUSY);CHECK(l.counters.peak_queued==2);
 finish(&l,a,20);finish(&l,b,40);
 CHECK(l.counters.completed==2&&l.counters.bytes_rx==2048);
 CHECK(l.counters.queue_wait_us==39&&l.counters.dma_wait_us==20&&l.counters.release_wait_us==4);
 CHECK(cm_link_result(&l,a,&result)==CM_LINK_BAD_TICKET);
 cm_link_ticket c=queue(&l,60,110,9);CHECK(c.generation!=a.generation);
 CHECK(cm_link_cancel(&l,a)==CM_LINK_BAD_TICKET);CHECK(cm_link_cancel(&l,c)==CM_LINK_CANCELLED);
 CHECK(cm_link_result(&l,c,&result)==CM_LINK_CANCELLED&&!result);CHECK(cm_link_recycle(&l,c)==CM_LINK_OK);
}
static void deadlines(void){
 cm_link l;cm_link_ticket t;const uint8_t *tx,*result;uint8_t *rx;
 cm_link_init(&l,0);CHECK(cm_link_arm(&l,1,2)==CM_LINK_OK);
 cm_link_ticket a=queue(&l,0,20,0);cm_link_tick(&l,20);
 CHECK(cm_link_result(&l,a,&result)==CM_LINK_DEADLINE&&!result);
 CHECK(!l.quarantined&&l.counters.expired==1);CHECK(cm_link_recycle(&l,a)==CM_LINK_OK);
 a=queue(&l,20,100,0);CHECK(cm_link_next(&l,30,&t,&tx,&rx)==CM_LINK_OK);
 CHECK(cm_link_cancel(&l,a)==CM_LINK_CANCEL_UNCERTAIN);CHECK(cm_link_cancel(&l,a)==CM_LINK_CANCEL_UNCERTAIN);
 CHECK(l.counters.in_flight_cancel==1);
 CHECK(cm_link_dma_complete(&l,a,1024,1024,true,50)==CM_LINK_OK);
 CHECK(cm_link_released(&l,a,55)==CM_LINK_CANCEL_UNCERTAIN);
 CHECK(cm_link_result(&l,a,&result)==CM_LINK_CANCEL_UNCERTAIN&&result==rx);
 CHECK(cm_link_recycle(&l,a)==CM_LINK_OK);
 a=queue(&l,60,100,0);cm_link_ticket b=queue(&l,61,110,0);
 CHECK(cm_link_next(&l,70,&t,&tx,&rx)==CM_LINK_OK);memset(rx,0xa5,1024);cm_link_tick(&l,100);
 CHECK(l.quarantined&&l.active==(int8_t)a.index);
 CHECK(cm_link_result(&l,a,&result)==CM_LINK_QUARANTINED&&!result);
 CHECK(cm_link_recycle(&l,a)==CM_LINK_QUARANTINED);
 CHECK(cm_link_result(&l,b,&result)==CM_LINK_QUARANTINED&&!result);CHECK(cm_link_recycle(&l,b)==CM_LINK_OK);
 CHECK(cm_link_arm(&l,3,4)==CM_LINK_QUARANTINED);
 CHECK(cm_link_dma_complete(&l,a,1024,1024,true,102)==CM_LINK_QUARANTINED);
 for(unsigned i=0;i<1024;i++)CHECK(rx[i]==0xa5);
}
static void faults(void){
 for(unsigned fault=0;fault<6;fault++){
  cm_link l[2];cm_link_ticket t;const uint8_t *tx;uint8_t *rx;
  for(unsigned p=0;p<2;p++){cm_link_init(&l[p],(uint8_t)p);CHECK(cm_link_arm(&l[p],p+1,p+3)==CM_LINK_OK);}
  cm_link_ticket a=queue(&l[0],10,100,0),b=queue(&l[1],10,100,1);
  if(fault==5)CHECK(cm_link_next(&l[0],9,&t,&tx,&rx)==CM_LINK_IO_ERROR);
  else{
   CHECK(cm_link_next(&l[0],10,&t,&tx,&rx)==CM_LINK_OK);
   if(fault<3)CHECK(cm_link_dma_complete(&l[0],a,fault==0?1023:1024,fault==1?1025:1024,fault!=2,20)!=CM_LINK_OK);
   if(fault==3){CHECK(cm_link_dma_complete(&l[0],a,1024,1024,true,20)==CM_LINK_OK);cm_link_tick(&l[0],100);}
   if(fault==4)CHECK(cm_link_dma_complete(&l[0],a,1024,1024,true,9)==CM_LINK_IO_ERROR);
  }
  CHECK(l[0].quarantined&&!l[1].quarantined);
  if(fault<5)CHECK(cm_link_recycle(&l[0],a)==CM_LINK_QUARANTINED);
  finish(&l[1],b,30);
 }
}
static void fairness(void){
 cm_link l[3];cm_link *p[3]={&l[0],&l[1],&l[2]};cm_link_ticket t[3];uint8_t cursor=0;unsigned done[3]={0};
 for(unsigned i=0;i<3;i++){cm_link_init(&l[i],(uint8_t)i);CHECK(cm_link_arm(&l[i],i+10,i+20)==CM_LINK_OK);}
 for(unsigned round=0;round<250;round++){
  uint64_t now=(uint64_t)round*100;
  for(unsigned i=0;i<3;i++)t[i]=queue(&l[i],now,now+90,round+i);
  for(unsigned i=0;i<3;i++){int n=cm_links_round_robin(p,3,&cursor);CHECK(n==(int)i);done[n]++;finish(&l[n],t[n],now+20+i*15);}
  CHECK(cm_links_round_robin(p,3,&cursor)==-1);
 }
 CHECK(done[0]==250&&done[1]==250&&done[2]==250);CHECK(cm_links_round_robin(p,4,&cursor)==-1);
}
static void exhaustion(void){
 cm_link l;cm_link_ticket t;uint8_t *tx,*rx;
 cm_link_init(&l,0);CHECK(cm_link_arm(&l,1,2)==CM_LINK_OK);CHECK(cm_link_claim(&l,&t,&tx,&rx)==CM_LINK_OK);
 CHECK(cm_link_submit(&l,t,10,10)==CM_LINK_BAD_ARGUMENT);
 l.next_order=UINT32_MAX;CHECK(cm_link_submit(&l,t,10,20)==CM_LINK_EXHAUSTED);
 CHECK(cm_link_recycle(&l,t)==CM_LINK_OK);CHECK(cm_link_claim(&l,&t,&tx,&rx)==CM_LINK_EXHAUSTED);
 cm_link_init(&l,0);CHECK(cm_link_arm(&l,1,2)==CM_LINK_OK);l.next_generation=UINT32_MAX;
 CHECK(cm_link_claim(&l,&t,&tx,&rx)==CM_LINK_EXHAUSTED);
 CHECK(cm_link_arm(NULL,1,2)==CM_LINK_BAD_ARGUMENT);CHECK(!strcmp(cm_link_status_name((cm_link_status)999),"unknown"));
}
int main(void){lifecycle();deadlines();faults();fairness();exhaustion();
 printf("transport ownership PASS: %u assertions; link=%zu bytes; 750 fair completions; software only\n",checks,sizeof(cm_link));return 0;}
