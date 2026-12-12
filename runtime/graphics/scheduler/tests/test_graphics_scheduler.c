#include "gfx_scheduler.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL %s:%d %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
static gxs_sequence seq;static gxs_task plan[GXS_MAX_JOBS];static uint32_t frame_crc[GXS_MAX_FRAMES];
static void setup(unsigned frames,unsigned attempts){
 for(unsigned i=0;i<frames;i++){
  frame_crc[i]=0x9e370000u+i*193u;
  plan[i]=(gxs_task){.job_id=i+1,.frame_index=i,.kind=GXS_FRAME,.pixel_format=1,.width=320,.height=240,.expected_bytes=153600,.expected_crc32=frame_crc[i]};
 }
 CHECK(gxs_init(&seq,UINT64_C(0x1234567887654321),31,41,51,320,240,frame_crc,frames,plan,frames,attempts)==GXS_OK);
}
static gxs_result result(gxs_ticket ticket,gxs_task task){
 gxs_result r={.ticket=ticket,.output={.bank_id=(uint16_t)(100+ticket.worker_id),.owner=1,.bank_epoch=ticket.worker_epoch,.handle_id=task.job_id,.handle_generation=ticket.attempt},.decoded_crc32=task.expected_crc32,.bytes=task.expected_bytes,.immutable=true};return r;
}
static void out_of_order(void){
 setup(8,3);gxs_ticket tickets[8];gxs_task tasks[8];gxs_output output;
 for(unsigned i=0;i<8;i++){CHECK(gxs_add_worker(&seq,(uint16_t)(i+1),100+i)==GXS_OK);CHECK(gxs_dispatch(&seq,(uint16_t)(i+1),100,1000,&tickets[i],&tasks[i])==GXS_OK);CHECK(tasks[i].frame_index==i);}
 CHECK(gxs_missing_frames(&seq)==8);CHECK(gxs_ordered_frame(&seq,0,&output)==GXS_NOT_READY);
 const unsigned order[]={5,2,6,0,7,1,3,4};
 for(unsigned i=0;i<8;i++){
  unsigned j=order[i];gxs_result r=result(tickets[j],tasks[j]);CHECK(gxs_complete_job(&seq,&r,200+i)==GXS_OK);
  CHECK(gxs_complete_job(&seq,&r,200+i)==GXS_DUPLICATE);CHECK(seq.completed_jobs==i+1);
  if(i!=7)CHECK(gxs_ordered_frame(&seq,j,&output)==GXS_NOT_READY);
 }
 CHECK(seq.phase==GXS_COMPLETE);CHECK(seq.stats.accepted==8);CHECK(seq.stats.duplicates==8);CHECK(gxs_missing_frames(&seq)==0);
 for(unsigned i=0;i<8;i++){CHECK(gxs_ordered_frame(&seq,i,&output)==GXS_OK);CHECK(output.handle_id==i+1);CHECK(output.bank_id==101+i);}
}
static void losses_and_integrity(void){
 setup(2,2);CHECK(gxs_add_worker(&seq,1,10)==GXS_OK);CHECK(gxs_add_worker(&seq,2,20)==GXS_OK);
 gxs_ticket old,newer;gxs_task task,again;CHECK(gxs_dispatch(&seq,1,10,100,&old,&task)==GXS_OK);
 CHECK(gxs_lose_worker(&seq,1,20)==GXS_OK);CHECK(gxs_dispatch(&seq,1,21,100,&newer,&again)==GXS_BUSY);
 CHECK(gxs_recover_worker(&seq,1,11,false)==GXS_BUSY);CHECK(gxs_recover_worker(&seq,1,10,true)==GXS_STALE);
 CHECK(gxs_dispatch(&seq,2,22,100,&newer,&again)==GXS_OK);CHECK(again.job_id==task.job_id);CHECK(newer.attempt==2);
 gxs_result stale=result(old,task);CHECK(gxs_complete_job(&seq,&stale,23)==GXS_STALE);CHECK(seq.completed_jobs==0);
 gxs_result good=result(newer,again);CHECK(gxs_complete_job(&seq,&good,24)==GXS_OK);
 CHECK(gxs_recover_worker(&seq,1,11,true)==GXS_OK);CHECK(gxs_dispatch(&seq,1,25,100,&newer,&again)==GXS_OK);
 gxs_result bad=result(newer,again);bad.decoded_crc32^=1;CHECK(gxs_complete_job(&seq,&bad,26)==GXS_CORRUPT);CHECK(seq.completed_jobs==1);CHECK(seq.workers[0].quarantined);
 CHECK(gxs_dispatch(&seq,2,27,100,&newer,&again)==GXS_OK);bad=result(newer,again);bad.bytes--;
 CHECK(gxs_complete_job(&seq,&bad,28)==GXS_CORRUPT);CHECK(seq.phase==GXS_BROKEN);CHECK(gxs_missing_frames(&seq)==1);
 CHECK(seq.stats.retries==2);CHECK(seq.stats.corrupt==2);CHECK(gxs_dispatch(&seq,2,29,100,&newer,&again)==GXS_FAILED);
}
static void deadlines_cancellation_identity(void){
 setup(1,3);CHECK(gxs_add_worker(&seq,1,1)==GXS_OK);gxs_ticket t;gxs_task task;
 CHECK(gxs_dispatch(&seq,1,100,100,&t,&task)==GXS_OK);gxs_result r=result(t,task);
 CHECK(gxs_expire(&seq,199)==GXS_OK);CHECK(seq.stats.expired==0);CHECK(gxs_expire(&seq,200)==GXS_OK);CHECK(seq.stats.expired==1);
 CHECK(gxs_complete_job(&seq,&r,200)==GXS_STALE);CHECK(gxs_recover_worker(&seq,1,2,true)==GXS_OK);CHECK(gxs_dispatch(&seq,1,201,100,&t,&task)==GXS_OK);r=result(t,task);
 r.ticket.palette_generation++;CHECK(gxs_complete_job(&seq,&r,202)==GXS_STALE);r.ticket.palette_generation--;
 r.ticket.scene_generation++;CHECK(gxs_complete_job(&seq,&r,202)==GXS_STALE);r.ticket.scene_generation--;
 r.ticket.cancellation_generation++;CHECK(gxs_complete_job(&seq,&r,202)==GXS_STALE);r.ticket.cancellation_generation--;
 CHECK(gxs_complete_job(&seq,&r,201)==GXS_CLOCK);CHECK(seq.stats.bad_clock==1);
 CHECK(gxs_cancel(&seq)==GXS_OK);CHECK(seq.phase==GXS_ABORTED);CHECK(seq.workers[0].quarantined);CHECK(seq.cancellation_generation==52);
 CHECK(gxs_complete_job(&seq,&r,203)==GXS_CANCELLED);CHECK(gxs_ordered_frame(&seq,0,&r.output)==GXS_CANCELLED);CHECK(gxs_cancel(&seq)==GXS_CANCELLED);
 setup(1,1);CHECK(gxs_add_worker(&seq,1,1)==GXS_OK);CHECK(gxs_dispatch(&seq,1,UINT64_MAX-10,11,&t,&task)==GXS_ARGUMENT);
 CHECK(gxs_dispatch(&seq,1,0,GXS_MAX_LEASE_US+1u,&t,&task)==GXS_ARGUMENT);
 CHECK(gxs_dispatch(&seq,1,0,1,&t,&task)==GXS_OK);CHECK(gxs_expire(&seq,1)==GXS_FAILED);CHECK(seq.phase==GXS_BROKEN);
}
static void tile_coverage_and_assembly(void){
 frame_crc[0]=0x12345678;
 for(unsigned i=0;i<6;i++)plan[i]=(gxs_task){.job_id=i+1,.kind=GXS_TILE,.pixel_format=1,.x=(uint16_t)((i%3)*100),.y=(uint16_t)((i/3)*120),.width=(uint16_t)(i%3==2?120:100),.height=120,.expected_bytes=(i%3==2?120u:100u)*120u*2u,.expected_crc32=0x7234u+i};
 CHECK(gxs_init(&seq,1,1,1,1,320,240,frame_crc,1,plan,6,3)==GXS_OK);
 plan[1].x=99;CHECK(gxs_init(&seq,2,1,1,1,320,240,frame_crc,1,plan,6,3)==GXS_ARGUMENT);CHECK(seq.sequence_id==1);plan[1].x=100;
 plan[5].width=119;CHECK(gxs_init(&seq,2,1,1,1,320,240,frame_crc,1,plan,6,3)==GXS_ARGUMENT);plan[5].width=120;
 plan[5].job_id=1;CHECK(gxs_init(&seq,2,1,1,1,320,240,frame_crc,1,plan,6,3)==GXS_DUPLICATE);plan[5].job_id=6;
 plan[5].pixel_format=4;CHECK(gxs_init(&seq,2,1,1,1,320,240,frame_crc,1,plan,6,3)==GXS_ARGUMENT);plan[5].pixel_format=1;
 plan[5].encoding=6;CHECK(gxs_init(&seq,2,1,1,1,320,240,frame_crc,1,plan,6,3)==GXS_ARGUMENT);plan[5].encoding=0;
 plan[5].expected_bytes--;CHECK(gxs_init(&seq,2,1,1,1,320,240,frame_crc,1,plan,6,3)==GXS_ARGUMENT);plan[5].expected_bytes++;
 CHECK(gxs_add_worker(&seq,1,1)==GXS_OK);CHECK(gxs_add_worker(&seq,1,1)==GXS_DUPLICATE);
 gxs_output assembled={101,1,1,100,7};CHECK(gxs_commit_frame(&seq,0,assembled,frame_crc[0])==GXS_NOT_READY);
 for(unsigned i=0;i<6;i++){gxs_ticket t;gxs_task task;CHECK(gxs_dispatch(&seq,1,i*10,100,&t,&task)==GXS_OK);gxs_result r=result(t,task);CHECK(gxs_complete_job(&seq,&r,i*10+1)==GXS_OK);}
 CHECK(seq.phase==GXS_READY);CHECK(gxs_missing_frames(&seq)==1);CHECK(gxs_ordered_frame(&seq,0,&assembled)==GXS_NOT_READY);
 CHECK(gxs_commit_frame(&seq,0,assembled,frame_crc[0]^1)==GXS_CORRUPT);CHECK(seq.phase==GXS_READY);
 CHECK(gxs_commit_frame(&seq,0,assembled,frame_crc[0])==GXS_OK);CHECK(seq.phase==GXS_COMPLETE);CHECK(gxs_ordered_frame(&seq,0,&assembled)==GXS_OK);CHECK(assembled.handle_id==100);
 CHECK(gxs_commit_frame(&seq,0,assembled,frame_crc[0])==GXS_DUPLICATE);
}
static void deterministic_scaling_model(void){
 uint64_t previous=UINT64_MAX;
 for(unsigned workers=1;workers<=8;workers*=2){
  setup(64,3);gxs_ticket tickets[8];gxs_task tasks[8];uint64_t ready[8]={0},now=1;unsigned completed=0;
  for(unsigned i=0;i<workers;i++)CHECK(gxs_add_worker(&seq,(uint16_t)(i+1),1)==GXS_OK);
  while(completed<64){
   for(unsigned i=0;i<workers;i++)if(!ready[i]){
    gxs_status e=gxs_dispatch(&seq,(uint16_t)(i+1),now,100000,&tickets[i],&tasks[i]);
    CHECK(e==GXS_OK||e==GXS_NOT_READY);
    if(e==GXS_OK)ready[i]=now+1000+(tasks[i].frame_index*137u)%1200;
   }
   unsigned selected=workers;uint64_t earliest=UINT64_MAX;for(unsigned i=0;i<workers;i++)if(ready[i]&&ready[i]<earliest){selected=i;earliest=ready[i];}
   CHECK(selected<workers);now=earliest;gxs_result r=result(tickets[selected],tasks[selected]);CHECK(gxs_complete_job(&seq,&r,now)==GXS_OK);ready[selected]=0;completed++;
  }
  CHECK(seq.phase==GXS_COMPLETE);CHECK(seq.stats.accepted==64);CHECK(now<previous);previous=now;
  printf("scheduler_model workers=%u jobs=64 modeled_makespan_us=%llu physical=false\n",workers,(unsigned long long)(now-1));
 }
}
static void completed_resident_loss(void){
 setup(2,3);CHECK(gxs_add_worker(&seq,1,1)==GXS_OK);CHECK(gxs_add_worker(&seq,2,1)==GXS_OK);CHECK(gxs_add_worker(&seq,3,1)==GXS_OK);
 gxs_ticket t0,t1,retry;gxs_task j0,j1,retried;gxs_output out;
 CHECK(gxs_dispatch(&seq,1,1,100,&t0,&j0)==GXS_OK);CHECK(gxs_dispatch(&seq,2,1,100,&t1,&j1)==GXS_OK);
 gxs_result r=result(t0,j0);CHECK(gxs_complete_job(&seq,&r,2)==GXS_OK);CHECK(seq.completed_jobs==1&&seq.committed_frames==1);
 CHECK(gxs_lose_worker(&seq,1,3)==GXS_OK);CHECK(seq.completed_jobs==0&&seq.committed_frames==0);CHECK(gxs_ordered_frame(&seq,0,&out)==GXS_NOT_READY);
 CHECK(gxs_dispatch(&seq,3,4,100,&retry,&retried)==GXS_OK);CHECK(retried.job_id==j0.job_id&&retry.attempt==2);r=result(retry,retried);CHECK(gxs_complete_job(&seq,&r,5)==GXS_OK);
 r=result(t1,j1);CHECK(gxs_complete_job(&seq,&r,6)==GXS_OK);CHECK(seq.phase==GXS_COMPLETE);
 CHECK(gxs_lose_worker(&seq,3,7)==GXS_OK);CHECK(seq.phase!=GXS_COMPLETE);CHECK(gxs_ordered_frame(&seq,1,&out)==GXS_NOT_READY);CHECK(gxs_missing_frames(&seq)==1);
}
int main(void){out_of_order();losses_and_integrity();deadlines_cancellation_identity();tile_coverage_and_assembly();completed_resident_loss();deterministic_scaling_model();printf("graphics scheduler PASS checks=%u class=host-functional state_bytes=%zu\n",checks,sizeof seq);return 0;}
