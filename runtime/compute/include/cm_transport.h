#ifndef CM_TRANSPORT_H
#define CM_TRANSPORT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define CM_LINK_SLOT_BYTES 1024u
#define CM_LINK_BUFFERS 2u
#define CM_LINK_MAX_PORTS 3u
typedef enum { CM_BUFFER_FREE,CM_BUFFER_CPU,CM_BUFFER_QUEUED,CM_BUFFER_DMA,CM_BUFFER_RELEASE,CM_BUFFER_COMPLETE,CM_BUFFER_QUARANTINED } cm_buffer_state;
typedef enum { CM_LINK_OK=0,CM_LINK_BUSY,CM_LINK_NOT_ARMED,CM_LINK_BAD_TICKET,CM_LINK_BAD_ARGUMENT,CM_LINK_DEADLINE,CM_LINK_CANCELLED,CM_LINK_CANCEL_UNCERTAIN,CM_LINK_IO_ERROR,CM_LINK_BAD_LENGTH,CM_LINK_QUARANTINED,CM_LINK_EXHAUSTED } cm_link_status;
typedef struct { uint32_t generation;uint8_t index; } cm_link_ticket;
typedef struct {
 _Alignas(4) uint8_t tx[CM_LINK_SLOT_BYTES],rx[CM_LINK_SLOT_BYTES];
 uint64_t deadline_us,submitted_us,dma_started_us,dma_finished_us;
 uint32_t generation,order;cm_buffer_state state;cm_link_status result;bool cancel_requested;
} cm_descriptor;
typedef struct {
 uint64_t submitted,completed,bytes_tx,bytes_rx,queued_cancel,in_flight_cancel,expired,faults;
 uint64_t queue_wait_us,dma_wait_us,release_wait_us;uint32_t peak_queued;
} cm_link_counters;
typedef struct {
 cm_descriptor buffers[CM_LINK_BUFFERS];cm_link_counters counters;
 uint32_t local_epoch,remote_epoch,next_generation,next_order;uint8_t port_id;int8_t active;
 bool armed,armed_once,quarantined,exhausted;
} cm_link;
/* Single owner. After submit, caller may not touch buffers until result.
 * DMA/RELEASE timeout retains DMA ownership; no autonomous rearm. */
void cm_link_init(cm_link *,uint8_t);
cm_link_status cm_link_arm(cm_link *,uint32_t,uint32_t);
cm_link_status cm_link_claim(cm_link *,cm_link_ticket *,uint8_t **,uint8_t **);
cm_link_status cm_link_submit(cm_link *,cm_link_ticket,uint64_t,uint64_t);
cm_link_status cm_link_cancel(cm_link *,cm_link_ticket);
cm_link_status cm_link_next(cm_link *,uint64_t,cm_link_ticket *,const uint8_t **,uint8_t **);
cm_link_status cm_link_dma_complete(cm_link *,cm_link_ticket,size_t,size_t,bool,uint64_t);
cm_link_status cm_link_released(cm_link *,cm_link_ticket,uint64_t);
cm_link_status cm_link_result(const cm_link *,cm_link_ticket,const uint8_t **);
cm_link_status cm_link_recycle(cm_link *,cm_link_ticket);
void cm_link_fault(cm_link *,cm_link_status);
void cm_link_tick(cm_link *,uint64_t);
bool cm_link_has_queued(const cm_link *);
int cm_links_round_robin(cm_link *const *,size_t,uint8_t *);
const char *cm_link_status_name(cm_link_status);
#endif
