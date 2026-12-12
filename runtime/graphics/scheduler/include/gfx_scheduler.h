#ifndef ESPL_GFX_SCHEDULER_H
#define ESPL_GFX_SCHEDULER_H
/* Bounded coordinator state, never a transport or memory owner. There are no
 * malloc/free, DMA retirement or wire-opcode assumptions in this module. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#ifndef GXS_MAX_JOBS
#define GXS_MAX_JOBS 512
#endif
#ifndef GXS_MAX_FRAMES
#define GXS_MAX_FRAMES 512
#endif
enum { GXS_MAX_WORKERS=8, GXS_MAX_ATTEMPTS=8, GXS_MAX_LEASE_US=60000000 };
typedef enum { GXS_OK=0,GXS_ARGUMENT,GXS_CAPACITY,GXS_DUPLICATE,GXS_STALE,GXS_BUSY,
 GXS_NOT_READY,GXS_CORRUPT,GXS_CLOCK,GXS_CANCELLED,GXS_FAILED,GXS_EXHAUSTED } gxs_status;
typedef enum { GXS_FRAME=0,GXS_STRIP,GXS_TILE,GXS_COMPRESS,GXS_PALETTE_CONVERT } gxs_kind;
typedef enum { GXS_PENDING=0,GXS_ACTIVE,GXS_READY,GXS_COMPLETE,GXS_ABORTED,GXS_BROKEN } gxs_phase;
typedef enum { GXS_JOB_QUEUED=0,GXS_JOB_RUNNING,GXS_JOB_DONE,GXS_JOB_CANCELLED,GXS_JOB_FAILED } gxs_job_phase;
typedef struct {
 uint16_t bank_id,owner;
 uint32_t bank_epoch,handle_id,handle_generation;
} gxs_output;
typedef struct {
 uint32_t job_id,frame_index;
 uint16_t kind,pixel_format,encoding,priority;
 uint16_t x,y,width,height;
 uint32_t expected_bytes,expected_crc32;
 /* x/y/z/heading/pitch Q16 fixture state; actual renderer may additionally use
  * a source-pinned camera payload identified by job_id in the corpus manifest. */
 int32_t camera_q16[5];
} gxs_task;
typedef struct {
 uint64_t sequence_id;
 uint32_t job_id,scene_generation,palette_generation,cancellation_generation;
 uint32_t attempt,worker_epoch;
 uint16_t worker_id;
} gxs_ticket;
typedef struct {
 gxs_ticket ticket;gxs_output output;
 uint32_t decoded_crc32,bytes;
 bool immutable;
} gxs_result;
typedef struct {
 gxs_task task;gxs_ticket ticket;gxs_output output;
 uint64_t dispatched_us,deadline_us;
 uint32_t attempts;
 gxs_job_phase phase;
} gxs_job;
typedef struct {
 uint16_t id;uint32_t epoch;
 int32_t job_index;
 bool used,quarantined;
 uint64_t busy_us,completed_jobs;
} gxs_worker;
typedef struct {
 uint64_t dispatched,accepted,duplicates,stale,corrupt,retries,expired,worker_losses,bad_clock;
} gxs_stats;
typedef struct {
 uint64_t sequence_id,now_us;
 uint32_t scene_generation,palette_generation,cancellation_generation;
 uint32_t job_count,frame_count,completed_jobs,committed_frames,max_attempts;
 uint16_t width,height;
 gxs_phase phase;
 gxs_job jobs[GXS_MAX_JOBS];
 gxs_worker workers[GXS_MAX_WORKERS];
 uint32_t frame_crc32[GXS_MAX_FRAMES];
 gxs_output frames[GXS_MAX_FRAMES];
 uint8_t frame_committed[GXS_MAX_FRAMES];
 gxs_stats stats;
} gxs_sequence;
/* Checks non-overlap and exact full output coverage for every frame before
 * mutating sequence storage. Call only for previously retired state. */
gxs_status gxs_init(gxs_sequence *sequence,uint64_t sequence_id,uint32_t scene_generation,uint32_t palette_generation,uint32_t cancellation_generation,uint16_t width,uint16_t height,const uint32_t *frame_crc32,uint32_t frames,const gxs_task *tasks,uint32_t jobs,uint32_t max_attempts);
gxs_status gxs_add_worker(gxs_sequence *sequence,uint16_t worker_id,uint32_t epoch);
gxs_status gxs_dispatch(gxs_sequence *sequence,uint16_t worker_id,uint64_t now_us,uint32_t lease_us,gxs_ticket *ticket,gxs_task *task);
gxs_status gxs_complete_job(gxs_sequence *sequence,const gxs_result *result,uint64_t now_us);
gxs_status gxs_expire(gxs_sequence *sequence,uint64_t now_us);
/* Explicit loss invalidates that worker's completed resident outputs too,
 * including previously assembled frame publication. No persistence is assumed.
 * Consumers must fence the sequence and retain any live DMA borrows separately. */
gxs_status gxs_lose_worker(gxs_sequence *sequence,uint16_t worker_id,uint64_t now_us);
/* Worker quarantine cannot be cleared by a timeout alone. Caller must have
 * independently retired/cancelled its old work and supply a strictly newer
 * worker epoch. This function itself does not retire any memory/DMA resource. */
gxs_status gxs_recover_worker(gxs_sequence *sequence,uint16_t worker_id,uint32_t newer_epoch,bool old_work_retired);
/* Tile/strip plans become READY only after all parts pass. Assembly must be
 * performed and CRC-verified externally before committing its immutable handle.
 * Whole-frame plans commit automatically after their independently checked result. */
gxs_status gxs_commit_frame(gxs_sequence *sequence,uint32_t frame_index,gxs_output output,uint32_t decoded_crc32);
gxs_status gxs_ordered_frame(const gxs_sequence *sequence,uint32_t frame_index,gxs_output *output);
gxs_status gxs_cancel(gxs_sequence *sequence);
uint32_t gxs_missing_frames(const gxs_sequence *sequence);
#ifdef __cplusplus
}
#endif
#endif
