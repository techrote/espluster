#ifndef ESPL_GFX_RESIDENT_H
#define ESPL_GFX_RESIDENT_H
#include "fabric.h"
#include "gfx_contract.h"
#ifdef __cplusplus
extern "C" {
#endif
enum { GR_FRAMES=FR_OBJECTS, GR_SEQUENCES=4, GR_BORROWS=8 };
typedef enum { GR_OK=0, GR_BUSY, GR_ARGUMENT, GR_HANDLE, GR_STATE, GR_BOUNDS,
 GR_CAPACITY, GR_INTEGRITY, GR_IO, GR_STALE, GR_QUARANTINED } gr_status;
typedef enum { GR_EMPTY=0, GR_WRITING, GR_VERIFYING, GR_PUBLISHED, GR_FAILED } gr_state;
/* A bare fr_handle is scoped by the wire's outer bank/client epoch. Local
 * frame APIs must carry that scope explicitly across store reinitialization. */
typedef struct {
 fr_handle object;
 uint32_t bank_epoch,client_epoch;
 uint16_t bank_id,owner;
} gr_frame_handle;
typedef struct {
 gr_frame_handle handle;
 gfx_frame_description description;
 gr_state state;
 uint32_t stored_bytes, stored_crc32, written, verified, crc;
} gr_frame;
typedef struct { uint32_t id,generation; gr_frame_handle first; } gr_sequence_ticket;
typedef struct { uint32_t id,generation; gr_frame_handle frame; } gr_borrow_ticket;
typedef struct {
 uint32_t generation, count, released;
 bool live, cancelling;
 gr_frame_handle frames[GR_FRAMES];
} gr_sequence;
typedef struct {
 uint32_t generation;
 bool active, quarantined;
 gr_frame_handle frame;
} gr_borrow;
typedef struct {
 fr_bank *bank;
 uint16_t owner,bank_id;
 uint32_t bank_epoch,client_epoch;
 bool initialized;
 gr_frame frames[GR_FRAMES];
 gr_sequence sequences[GR_SEQUENCES];
 gr_borrow borrows[GR_BORROWS];
 uint8_t scratch[FR_BLOCK];
} gr_store;
/* Single foreground owner. No locks, allocation, hidden wait or peripheral I/O.
 * The existing storage callback contract must itself be bounded. Zero-initialize
 * gr_store before its first init. Reinit requires a new bank/client identity,
 * no outstanding local borrows/sequences and no existing owner objects in the
 * selected bank. Never memset a live store to bypass these retirement guards. */
bool gr_store_init(gr_store *s,fr_bank *bank,uint16_t owner);
gr_status gr_frame_alloc(gr_store *s,const gfx_frame_description *description,
 uint32_t stored_bytes,uint32_t stored_crc32,gr_frame_handle *out);
/* Append-only blocks; exact previously written duplicates are accepted.
 * Reordered new blocks return GR_BOUNDS and never advance coverage. */
gr_status gr_frame_write(gr_store *s,gr_frame_handle frame,uint32_t offset,
 const uint8_t *bytes,uint32_t count);
gr_status gr_frame_publish_begin(gr_store *s,gr_frame_handle frame);
/* At most FR_BLOCK source bytes per call; GR_BUSY until complete. */
gr_status gr_frame_publish_step(gr_store *s,gr_frame_handle frame);
gr_status gr_frame_read(gr_store *s,gr_frame_handle frame,uint32_t offset,
 uint8_t *bytes,uint32_t count);
gr_status gr_frame_free(gr_store *s,gr_frame_handle frame);
gr_status gr_frame_info(gr_store *s,gr_frame_handle frame,gr_frame *out);
gr_status gr_frame_acquire(gr_store *s,gr_frame_handle frame,gr_borrow_ticket *out);
/* Timeout only marks a borrow quarantined; it never decrements bank ownership. */
gr_status gr_frame_quarantine(gr_store *s,gr_borrow_ticket ticket);
gr_status gr_frame_retire(gr_store *s,gr_borrow_ticket ticket,bool driver_retired);
/* All frames must be published, same scene/palette/cancellation generation,
 * dimensions and representation, unique and ordered indices0..count-1 with
 * increasing timestamps. Creation pins them transactionally. */
gr_status gr_sequence_create(gr_store *s,const gr_frame_handle *frames,uint32_t count,
 gr_sequence_ticket *out);
gr_status gr_sequence_frame(gr_store *s,gr_sequence_ticket sequence,uint32_t index,
 gr_frame_handle *out);
/* Releases sequence pins only; active display borrows remain protected. */
gr_status gr_sequence_cancel(gr_store *s,gr_sequence_ticket sequence);
#ifdef __cplusplus
}
#endif
#endif
