#include "gfx_resident.h"
#include <string.h>
static uint32_t crc_update(uint32_t crc,const uint8_t *p,uint32_t n){
 for(uint32_t i=0;i<n;i++){crc^=p[i];for(unsigned b=0;b<8;b++)crc=(crc>>1)^((0u-(crc&1u))&UINT32_C(0xedb88320));}
 return crc;
}
static gr_status status(enum fr_status st){
 switch(st){case FR_OK:return GR_OK;case FR_NO_SPACE:return GR_CAPACITY;
 case FR_BAD_HANDLE:return GR_HANDLE;case FR_BOUNDS:return GR_BOUNDS;
 case FR_IO_ERROR:return GR_IO;case FR_DENIED:return GR_STATE;default:return GR_ARGUMENT;}
}
static bool live(const gr_store *s){
 if(!s||!s->bank||!s->initialized||s->bank->id!=s->bank_id||s->bank->epoch!=s->bank_epoch)return false;
 for(unsigned i=0;i<FR_PEERS;i++)if(s->bank->peers[i].id==s->owner)
  return s->bank->peers[i].epoch==s->client_epoch;
 return false;
}
static bool scoped(const gr_store *s,gr_frame_handle h){
 return h.bank_id==s->bank_id&&h.owner==s->owner&&h.bank_epoch==s->bank_epoch&&h.client_epoch==s->client_epoch;
}
static bool same_handle(gr_frame_handle a,gr_frame_handle b){
 return a.bank_id==b.bank_id&&a.owner==b.owner&&a.bank_epoch==b.bank_epoch&&a.client_epoch==b.client_epoch&&
  a.object.id==b.object.id&&a.object.generation==b.object.generation;
}
static gr_frame *lookup(gr_store *s,gr_frame_handle h){
 if(!scoped(s,h)||!h.object.id||h.object.id>GR_FRAMES)return NULL;
 gr_frame *f=&s->frames[h.object.id-1];
 return f->state!=GR_EMPTY&&same_handle(f->handle,h)?f:NULL;
}
bool gr_store_init(gr_store *s,fr_bank *b,uint16_t owner){
 if(!s||!b||!owner||b->io_failed)return false;
 uint32_t epoch=0;
 for(unsigned i=0;i<FR_PEERS;i++)if(b->peers[i].id==owner)epoch=b->peers[i].epoch;
 if(!epoch)return false;
 if(s->initialized){
  if(s->bank_id==b->id&&s->bank_epoch==b->epoch&&s->owner==owner&&s->client_epoch==epoch)return false;
  for(unsigned i=0;i<GR_BORROWS;i++)if(s->borrows[i].active)return false;
  for(unsigned i=0;i<GR_SEQUENCES;i++)if(s->sequences[i].live)return false;
  /* A new bank/client epoch retires old bank objects. Changing to a different
   * live bank/owner is not itself retirement of this store's allocations. */
  if(s->bank!=b||live(s))for(unsigned i=0;i<GR_FRAMES;i++)if(s->frames[i].state!=GR_EMPTY)return false;
 }
 for(unsigned i=0;i<FR_OBJECTS;i++)if(b->objects[i].live&&b->objects[i].owner==owner)return false;
 memset(s,0,sizeof *s);s->bank=b;s->owner=owner;s->bank_id=b->id;
 s->bank_epoch=b->epoch;s->client_epoch=epoch;s->initialized=true;return true;
}
gr_status gr_frame_alloc(gr_store *s,const gfx_frame_description *d,uint32_t bytes,uint32_t crc,gr_frame_handle *out){
 if(!live(s))return GR_STALE;
 if(!out||!gfx_frame_description_valid(d)||!bytes||bytes>s->bank->capacity||d->codec>5u||
    (d->codec==0u&&bytes!=d->decoded_bytes))return GR_ARGUMENT;
 if(d->codec==0u&&d->pixel_format==GFX_RGB565_BE&&crc!=d->reference_crc32)return GR_INTEGRITY;
 fr_handle h;enum fr_status st=fr_bank_local_alloc(s->bank,s->owner,s->bank_epoch,bytes,FR_PAGE,&h);
 if(st!=FR_OK)return status(st);
 gr_frame *f=&s->frames[h.id-1];memset(f,0,sizeof *f);f->handle=(gr_frame_handle){h,s->bank_epoch,s->client_epoch,s->bank_id,s->owner};f->description=*d;
 f->state=GR_WRITING;f->stored_bytes=bytes;f->stored_crc32=crc;*out=f->handle;return GR_OK;
}
gr_status gr_frame_write(gr_store *s,gr_frame_handle h,uint32_t off,const uint8_t *p,uint32_t n){
 if(!live(s)||!scoped(s,h))return GR_STALE;
 gr_frame *f=lookup(s,h);if(!f)return GR_HANDLE;
 if(f->state!=GR_WRITING)return GR_STATE;
 if(!p||!n||n>FR_BLOCK||off>f->stored_bytes||n>f->stored_bytes-off)return GR_BOUNDS;
 if(off<f->written){
  if(n>f->written-off)return GR_BOUNDS;
  gr_status st=status(fr_bank_local_read(s->bank,s->owner,s->bank_epoch,h.object,off,s->scratch,n));
  if(st!=GR_OK)return st;
  return memcmp(s->scratch,p,n)?GR_INTEGRITY:GR_OK;
 }
 if(off!=f->written)return GR_BOUNDS;
 gr_status st=status(fr_bank_local_write(s->bank,s->owner,s->bank_epoch,h.object,off,p,n));
 if(st==GR_OK)f->written+=n;else if(st==GR_IO)f->state=GR_FAILED;
 return st;
}
gr_status gr_frame_publish_begin(gr_store *s,gr_frame_handle h){
 if(!live(s)||!scoped(s,h))return GR_STALE;
 gr_frame *f=lookup(s,h);if(!f)return GR_HANDLE;
 if(f->state!=GR_WRITING||f->written!=f->stored_bytes)return GR_STATE;
 gr_status st=status(fr_bank_local_seal(s->bank,s->owner,s->bank_epoch,h.object));if(st!=GR_OK)return st;
 f->state=GR_VERIFYING;f->verified=0;f->crc=UINT32_MAX;return GR_OK;
}
gr_status gr_frame_publish_step(gr_store *s,gr_frame_handle h){
 if(!live(s)||!scoped(s,h))return GR_STALE;
 gr_frame *f=lookup(s,h);if(!f)return GR_HANDLE;
 if(f->state==GR_PUBLISHED){
  uint32_t size=0;gr_status st=status(fr_bank_local_info(s->bank,s->owner,s->bank_epoch,h.object,&size));
  return st!=GR_OK?st:(size==f->stored_bytes?GR_OK:GR_INTEGRITY);
 }
 if(f->state!=GR_VERIFYING)return GR_STATE;
 uint32_t n=f->stored_bytes-f->verified;if(n>FR_BLOCK)n=FR_BLOCK;
 gr_status st=status(fr_bank_local_read(s->bank,s->owner,s->bank_epoch,h.object,f->verified,s->scratch,n));
 if(st!=GR_OK){f->state=GR_FAILED;return st;}
 f->crc=crc_update(f->crc,s->scratch,n);f->verified+=n;
 if(f->verified<f->stored_bytes)return GR_BUSY;
 if((~f->crc)!=f->stored_crc32){f->state=GR_FAILED;return GR_INTEGRITY;}
 f->state=GR_PUBLISHED;return GR_OK;
}
gr_status gr_frame_read(gr_store *s,gr_frame_handle h,uint32_t off,uint8_t *p,uint32_t n){
 if(!live(s)||!scoped(s,h))return GR_STALE;
 gr_frame *f=lookup(s,h);if(!f)return GR_HANDLE;
 if(f->state!=GR_PUBLISHED)return GR_STATE;
 return status(fr_bank_local_read(s->bank,s->owner,s->bank_epoch,h.object,off,p,n));
}
gr_status gr_frame_free(gr_store *s,gr_frame_handle h){
 if(!live(s)||!scoped(s,h))return GR_STALE;
 gr_frame *f=lookup(s,h);if(!f)return GR_HANDLE;
 gr_status st=status(fr_bank_local_drop(s->bank,s->owner,s->bank_epoch,h.object));
 if(st==GR_OK)f->state=GR_EMPTY;
 return st;
}
gr_status gr_frame_info(gr_store *s,gr_frame_handle h,gr_frame *out){
 if(!live(s)||!scoped(s,h))return GR_STALE;
 gr_frame *f=lookup(s,h);if(!f)return GR_HANDLE;
 if(!out)return GR_ARGUMENT;
 uint32_t size=0;gr_status st=status(fr_bank_local_info(s->bank,s->owner,s->bank_epoch,h.object,&size));
 if(st!=GR_OK)return st;
 if(size!=f->stored_bytes)return GR_INTEGRITY;
 *out=*f;return GR_OK;
}
gr_status gr_frame_acquire(gr_store *s,gr_frame_handle h,gr_borrow_ticket *out){
 if(!live(s)||!scoped(s,h))return GR_STALE;
 gr_frame *f=lookup(s,h);if(!f)return GR_HANDLE;
 if(!out)return GR_ARGUMENT;
 if(f->state!=GR_PUBLISHED)return GR_STATE;
 for(unsigned i=0;i<GR_BORROWS;i++)if(!s->borrows[i].active&&s->borrows[i].generation!=UINT32_MAX){
  gr_status st=status(fr_bank_local_acquire(s->bank,s->owner,s->bank_epoch,h.object));if(st!=GR_OK)return st;
  gr_borrow *b=&s->borrows[i];b->generation++;b->active=true;b->quarantined=false;b->frame=h;
  out->id=i+1;out->generation=b->generation;out->frame=h;return GR_OK;
 }
 return GR_CAPACITY;
}
static gr_borrow *borrow(gr_store *s,gr_borrow_ticket t){
 if(!t.id||t.id>GR_BORROWS)return NULL;
 gr_borrow *b=&s->borrows[t.id-1];return b->active&&b->generation==t.generation&&same_handle(b->frame,t.frame)?b:NULL;
}
gr_status gr_frame_quarantine(gr_store *s,gr_borrow_ticket t){
 if(!live(s)||!scoped(s,t.frame))return GR_STALE;
 gr_borrow *b=borrow(s,t);if(!b)return GR_HANDLE;
 b->quarantined=true;return GR_QUARANTINED;
}
gr_status gr_frame_retire(gr_store *s,gr_borrow_ticket t,bool retired){
 if(!live(s)||!scoped(s,t.frame))return GR_STALE;
 gr_borrow *b=borrow(s,t);if(!b)return GR_HANDLE;
 if(!retired){b->quarantined=true;return GR_QUARANTINED;}
 gr_status st=status(fr_bank_local_retire(s->bank,s->owner,s->bank_epoch,b->frame.object));
 if(st==GR_OK)b->active=false;
 return st;
}
static bool compatible(const gfx_frame_description *a,const gfx_frame_description *b){
 return a->scene_generation==b->scene_generation&&a->palette_generation==b->palette_generation&&
 a->cancellation_generation==b->cancellation_generation&&a->width==b->width&&a->height==b->height&&
 a->stride_bytes==b->stride_bytes&&a->pixel_format==b->pixel_format;
}
gr_status gr_sequence_create(gr_store *s,const gr_frame_handle *frames,uint32_t n,gr_sequence_ticket *out){
 if(!live(s))return GR_STALE;
 if(!frames||!out||!n||n>GR_FRAMES)return GR_ARGUMENT;
 unsigned slot=0;for(;slot<GR_SEQUENCES;slot++)if(!s->sequences[slot].live&&s->sequences[slot].generation!=UINT32_MAX)break;
 if(slot==GR_SEQUENCES)return GR_CAPACITY;
 gr_frame *first=NULL;uint64_t last_time=0;
 for(uint32_t i=0;i<n;i++){
  if(!scoped(s,frames[i]))return GR_STALE;
  gr_frame *f=lookup(s,frames[i]);if(!f)return GR_HANDLE;
  if(f->state!=GR_PUBLISHED||f->description.frame_index!=i)return GR_STATE;
  if(i==0)first=f;else if(!compatible(&first->description,&f->description)||f->description.timestamp_us<=last_time)return GR_STATE;
  last_time=f->description.timestamp_us;
 }
 uint32_t acquired=0;
 for(;acquired<n;acquired++){
  enum fr_status st=fr_bank_local_acquire(s->bank,s->owner,s->bank_epoch,frames[acquired].object);
  if(st!=FR_OK){
   for(uint32_t j=0;j<acquired;j++)(void)fr_bank_local_retire(s->bank,s->owner,s->bank_epoch,frames[j].object);
   return status(st);
  }
 }
 gr_sequence *q=&s->sequences[slot];q->generation++;q->count=n;q->released=0;q->cancelling=false;q->live=true;
 memcpy(q->frames,frames,n*sizeof *frames);out->id=slot+1;out->generation=q->generation;out->first=frames[0];return GR_OK;
}
static gr_sequence *sequence(gr_store *s,gr_sequence_ticket t){
 if(!t.id||t.id>GR_SEQUENCES)return NULL;
 gr_sequence *q=&s->sequences[t.id-1];return q->live&&q->generation==t.generation&&same_handle(q->frames[0],t.first)?q:NULL;
}
gr_status gr_sequence_frame(gr_store *s,gr_sequence_ticket t,uint32_t i,gr_frame_handle *out){
 if(!live(s)||!scoped(s,t.first))return GR_STALE;
 gr_sequence *q=sequence(s,t);if(!q)return GR_HANDLE;
 if(q->cancelling)return GR_STATE;
 if(!out||i>=q->count)return GR_BOUNDS;
 *out=q->frames[i];return GR_OK;
}
gr_status gr_sequence_cancel(gr_store *s,gr_sequence_ticket t){
 if(!live(s)||!scoped(s,t.first))return GR_STALE;
 gr_sequence *q=sequence(s,t);if(!q)return GR_HANDLE;
 q->cancelling=true;
 for(uint32_t i=q->released;i<q->count;i++){
  enum fr_status st=fr_bank_local_retire(s->bank,s->owner,s->bank_epoch,q->frames[i].object);
  if(st!=FR_OK)return status(st);
  q->released++;
 }
 q->live=false;return GR_OK;
}
