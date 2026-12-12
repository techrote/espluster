#include "gfx_scheduler.h"
#include <limits.h>
#include <string.h>
static int output_valid(gxs_output o){return o.bank_id&&o.owner&&o.bank_id!=o.owner&&o.bank_epoch&&o.handle_id&&o.handle_generation;}
static int ticket_equal(const gxs_ticket *a,const gxs_ticket *b){
 return a->sequence_id==b->sequence_id&&a->job_id==b->job_id&&a->scene_generation==b->scene_generation&&a->palette_generation==b->palette_generation&&a->cancellation_generation==b->cancellation_generation&&a->attempt==b->attempt&&a->worker_epoch==b->worker_epoch&&a->worker_id==b->worker_id;
}
static gxs_worker *worker(gxs_sequence *s,uint16_t id){for(unsigned i=0;i<GXS_MAX_WORKERS;i++)if(s->workers[i].used&&s->workers[i].id==id)return &s->workers[i];return NULL;}
static gxs_status clock_update(gxs_sequence *s,uint64_t now){if(now<s->now_us){s->stats.bad_clock++;return GXS_CLOCK;}s->now_us=now;return GXS_OK;}
static int intersects(const gxs_task *a,const gxs_task *b){return a->x<(uint32_t)b->x+b->width&&b->x<(uint32_t)a->x+a->width&&a->y<(uint32_t)b->y+b->height&&b->y<(uint32_t)a->y+a->height;}
gxs_status gxs_init(gxs_sequence *s,uint64_t id,uint32_t scene,uint32_t palette,uint32_t cancellation,uint16_t w,uint16_t h,const uint32_t *crcs,uint32_t frames,const gxs_task *tasks,uint32_t jobs,uint32_t attempts){
 if(!s||!id||!scene||!palette||!cancellation||!w||!h||w>1024||h>1024||!crcs||!tasks||!jobs||!frames||!attempts||attempts>GXS_MAX_ATTEMPTS)return GXS_ARGUMENT;
 if(jobs>GXS_MAX_JOBS||frames>GXS_MAX_FRAMES)return GXS_CAPACITY;
 for(uint32_t i=0;i<jobs;i++){
  const gxs_task *a=&tasks[i];
  if(!a->job_id||a->frame_index>=frames||a->kind>GXS_PALETTE_CONVERT||!a->pixel_format||a->pixel_format>3||a->encoding>5||!a->width||!a->height||a->x>=w||a->y>=h||a->width>w-a->x||a->height>h-a->y||!a->expected_bytes||a->expected_bytes>2097152u)return GXS_ARGUMENT;
  if(!a->encoding&&a->expected_bytes!=(uint32_t)a->width*a->height*(a->pixel_format==2?1u:2u))return GXS_ARGUMENT;
  if(a->kind!=GXS_TILE&&(a->x||a->width!=w))return GXS_ARGUMENT;
  if(a->kind!=GXS_TILE&&a->kind!=GXS_STRIP&&(a->y||a->height!=h||a->expected_crc32!=crcs[a->frame_index]))return GXS_ARGUMENT;
  for(uint32_t j=0;j<i;j++){if(tasks[j].job_id==a->job_id)return GXS_DUPLICATE;
 if(tasks[j].frame_index==a->frame_index&&intersects(a,&tasks[j]))return GXS_ARGUMENT;}
 }
 for(uint32_t f=0;f<frames;f++){
  uint32_t area=0;for(uint32_t j=0;j<jobs;j++)if(tasks[j].frame_index==f)area+=(uint32_t)tasks[j].width*tasks[j].height;
  if(area!=(uint32_t)w*h)return GXS_ARGUMENT;
 }
 memset(s,0,sizeof *s);s->sequence_id=id;s->scene_generation=scene;s->palette_generation=palette;s->cancellation_generation=cancellation;s->width=w;s->height=h;s->frame_count=frames;s->job_count=jobs;s->max_attempts=attempts;s->phase=GXS_PENDING;
 memcpy(s->frame_crc32,crcs,frames*sizeof *crcs);
 for(uint32_t i=0;i<jobs;i++)s->jobs[i].task=tasks[i];
 for(unsigned i=0;i<GXS_MAX_WORKERS;i++)s->workers[i].job_index=-1;
 return GXS_OK;
}
gxs_status gxs_add_worker(gxs_sequence *s,uint16_t id,uint32_t epoch){
 if(!s||!id||!epoch)return GXS_ARGUMENT;
 if(worker(s,id))return GXS_DUPLICATE;
 for(unsigned i=0;i<GXS_MAX_WORKERS;i++)if(!s->workers[i].used){s->workers[i]=(gxs_worker){.id=id,.epoch=epoch,.job_index=-1,.used=true};return GXS_OK;}
 return GXS_CAPACITY;
}
gxs_status gxs_dispatch(gxs_sequence *s,uint16_t id,uint64_t now,uint32_t lease,gxs_ticket *ticket,gxs_task *task){
 if(!s||!ticket||!task||!lease||lease>GXS_MAX_LEASE_US||now>UINT64_MAX-lease)return GXS_ARGUMENT;
 if(clock_update(s,now)!=GXS_OK)return GXS_CLOCK;
 if(s->phase==GXS_ABORTED)return GXS_CANCELLED;
 if(s->phase==GXS_BROKEN)return GXS_FAILED;
 gxs_worker *w=worker(s,id);
 if(!w)return GXS_ARGUMENT;
 if(w->quarantined||w->job_index>=0)return GXS_BUSY;
 uint32_t selected=UINT32_MAX;
 for(uint32_t i=0;i<s->job_count;i++)if(s->jobs[i].phase==GXS_JOB_QUEUED){
  if(selected==UINT32_MAX||s->jobs[i].task.priority>s->jobs[selected].task.priority||(s->jobs[i].task.priority==s->jobs[selected].task.priority&&s->jobs[i].task.frame_index<s->jobs[selected].task.frame_index))selected=i;
 }
 if(selected==UINT32_MAX)return GXS_NOT_READY;
 gxs_job *j=&s->jobs[selected];
 if(j->attempts>=s->max_attempts){s->phase=GXS_BROKEN;j->phase=GXS_JOB_FAILED;return GXS_EXHAUSTED;}
 j->attempts++;j->phase=GXS_JOB_RUNNING;j->dispatched_us=now;j->deadline_us=now+lease;
 j->ticket=(gxs_ticket){s->sequence_id,j->task.job_id,s->scene_generation,s->palette_generation,s->cancellation_generation,j->attempts,w->epoch,w->id};
 w->job_index=(int32_t)selected;s->phase=GXS_ACTIVE;s->stats.dispatched++;*ticket=j->ticket;*task=j->task;return GXS_OK;
}
static void lose(gxs_sequence *s,gxs_worker *w,uint64_t now){
 if(w->job_index>=0){
  gxs_job *j=&s->jobs[(uint32_t)w->job_index];uint64_t stop=now<j->deadline_us?now:j->deadline_us;
  w->busy_us+=stop-j->dispatched_us;
  if(j->attempts<s->max_attempts){j->phase=GXS_JOB_QUEUED;s->stats.retries++;}
  else {j->phase=GXS_JOB_FAILED;s->phase=GXS_BROKEN;}
  w->job_index=-1;
 }
 w->quarantined=true;
}
static void refresh_phase(gxs_sequence *s){
 if(s->phase==GXS_ABORTED||s->phase==GXS_BROKEN)return;
 if(s->committed_frames==s->frame_count)s->phase=GXS_COMPLETE;
 else if(s->completed_jobs==s->job_count)s->phase=GXS_READY;
}
gxs_status gxs_complete_job(gxs_sequence *s,const gxs_result *r,uint64_t now){
 if(!s||!r)return GXS_ARGUMENT;
 if(clock_update(s,now)!=GXS_OK)return GXS_CLOCK;
 if(s->phase==GXS_ABORTED)return GXS_CANCELLED;
 if(r->ticket.sequence_id!=s->sequence_id||r->ticket.scene_generation!=s->scene_generation||r->ticket.palette_generation!=s->palette_generation||r->ticket.cancellation_generation!=s->cancellation_generation){s->stats.stale++;return GXS_STALE;}
 uint32_t index=0;while(index<s->job_count&&s->jobs[index].task.job_id!=r->ticket.job_id)index++;
 if(index==s->job_count){s->stats.stale++;return GXS_STALE;}
 gxs_job *j=&s->jobs[index];
 if(j->phase==GXS_JOB_DONE&&ticket_equal(&j->ticket,&r->ticket)){s->stats.duplicates++;return GXS_DUPLICATE;}
 if(s->phase==GXS_BROKEN)return GXS_FAILED;
 gxs_worker *w=worker(s,r->ticket.worker_id);
 if(!w||w->quarantined||w->job_index!=(int32_t)index||j->phase!=GXS_JOB_RUNNING||!ticket_equal(&j->ticket,&r->ticket)){s->stats.stale++;return GXS_STALE;}
 if(now>=j->deadline_us){s->stats.expired++;lose(s,w,now);return GXS_STALE;}
 if(!r->immutable||!output_valid(r->output)||r->bytes!=j->task.expected_bytes||r->decoded_crc32!=j->task.expected_crc32){s->stats.corrupt++;lose(s,w,now);return GXS_CORRUPT;}
 j->output=r->output;j->phase=GXS_JOB_DONE;s->completed_jobs++;s->stats.accepted++;
 w->busy_us+=now-j->dispatched_us;w->completed_jobs++;w->job_index=-1;
 if(j->task.x==0&&j->task.y==0&&j->task.width==s->width&&j->task.height==s->height){
  uint32_t f=j->task.frame_index;s->frames[f]=r->output;s->frame_committed[f]=1;s->committed_frames++;
 }
 refresh_phase(s);return GXS_OK;
}
gxs_status gxs_expire(gxs_sequence *s,uint64_t now){
 if(!s)return GXS_ARGUMENT;
 if(clock_update(s,now)!=GXS_OK)return GXS_CLOCK;
 if(s->phase==GXS_ABORTED)return GXS_CANCELLED;
 for(unsigned i=0;i<GXS_MAX_WORKERS;i++){gxs_worker *w=&s->workers[i];
 if(w->used&&w->job_index>=0&&s->jobs[w->job_index].deadline_us<=now){s->stats.expired++;lose(s,w,now);}}
 return s->phase==GXS_BROKEN?GXS_FAILED:GXS_OK;
}
gxs_status gxs_lose_worker(gxs_sequence *s,uint16_t id,uint64_t now){
 if(!s)return GXS_ARGUMENT;
 if(clock_update(s,now)!=GXS_OK)return GXS_CLOCK;
 gxs_worker *w=worker(s,id);
 if(!w)return GXS_ARGUMENT;
 if(s->phase==GXS_ABORTED)return GXS_CANCELLED;
 /* Explicit worker loss also loses its resident completed outputs. Revoking
  * only an active lease would incorrectly publish a sequence containing a
  * dead bank's handles. External copied/persisted results can be resubmitted
  * under a separately verified surviving worker; no implicit persistence. */
 for(uint32_t i=0;i<s->job_count;i++){
  gxs_job *j=&s->jobs[i];
  if(j->phase!=GXS_JOB_DONE||j->ticket.worker_id!=id)continue;
  uint32_t f=j->task.frame_index;
  s->completed_jobs--;
  if(s->frame_committed[f]){s->frame_committed[f]=0;s->committed_frames--;memset(&s->frames[f],0,sizeof s->frames[f]);}
  memset(&j->output,0,sizeof j->output);
  if(j->attempts<s->max_attempts){j->phase=GXS_JOB_QUEUED;s->stats.retries++;if(s->phase!=GXS_BROKEN)s->phase=GXS_ACTIVE;}
  else{j->phase=GXS_JOB_FAILED;s->phase=GXS_BROKEN;}
 }
 s->stats.worker_losses++;lose(s,w,now);return s->phase==GXS_BROKEN?GXS_FAILED:GXS_OK;
}
gxs_status gxs_recover_worker(gxs_sequence *s,uint16_t id,uint32_t epoch,bool retired){
 if(!s)return GXS_ARGUMENT;
 gxs_worker *w=worker(s,id);
 if(!w||!epoch)return GXS_ARGUMENT;
 if(!retired||w->job_index>=0)return GXS_BUSY;
 if(epoch<=w->epoch)return GXS_STALE;
 w->epoch=epoch;w->quarantined=false;return GXS_OK;
}
gxs_status gxs_commit_frame(gxs_sequence *s,uint32_t f,gxs_output output,uint32_t crc){
 if(!s||f>=s->frame_count||!output_valid(output))return GXS_ARGUMENT;
 if(s->phase==GXS_ABORTED)return GXS_CANCELLED;
 if(s->phase==GXS_BROKEN)return GXS_FAILED;
 if(s->frame_committed[f])return GXS_DUPLICATE;
 for(uint32_t i=0;i<s->job_count;i++)if(s->jobs[i].task.frame_index==f&&s->jobs[i].phase!=GXS_JOB_DONE)return GXS_NOT_READY;
 if(crc!=s->frame_crc32[f]){s->stats.corrupt++;return GXS_CORRUPT;}
 s->frames[f]=output;s->frame_committed[f]=1;s->committed_frames++;refresh_phase(s);return GXS_OK;
}
gxs_status gxs_ordered_frame(const gxs_sequence *s,uint32_t f,gxs_output *output){
 if(!s||!output||f>=s->frame_count)return GXS_ARGUMENT;
 if(s->phase==GXS_ABORTED)return GXS_CANCELLED;
 if(s->phase!=GXS_COMPLETE)return GXS_NOT_READY;
 *output=s->frames[f];return GXS_OK;
}
gxs_status gxs_cancel(gxs_sequence *s){
 if(!s)return GXS_ARGUMENT;
 if(s->phase==GXS_ABORTED)return GXS_CANCELLED;
 if(s->cancellation_generation!=UINT32_MAX)s->cancellation_generation++;
 s->phase=GXS_ABORTED;
 for(uint32_t i=0;i<s->job_count;i++)if(s->jobs[i].phase!=GXS_JOB_DONE)s->jobs[i].phase=GXS_JOB_CANCELLED;
 for(unsigned i=0;i<GXS_MAX_WORKERS;i++)if(s->workers[i].used&&s->workers[i].job_index>=0){s->workers[i].quarantined=true;s->workers[i].job_index=-1;}
 return GXS_OK;
}
uint32_t gxs_missing_frames(const gxs_sequence *s){return s?s->frame_count-s->committed_frames:0;}
