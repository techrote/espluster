#ifndef ESPL_FABRIC_H
#define ESPL_FABRIC_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif

/* ESPL v0 header, fixed 1024-byte slot, memory-service namespace 0x80–0x8f.
 * No native struct on wire. Static bounded resources, single owner/task.
 * No hardware I/O, DMA or cache coherency assumptions in this library. */
enum { FR_SLOT=1024, FR_HEADER=40, FR_PAYLOAD=984, FR_BLOCK=960,
       FR_PAGE=256, FR_CAPACITY=8*1024*1024, FR_PAGES=FR_CAPACITY/FR_PAGE,
       FR_OBJECTS=32, FR_PEERS=8, FR_BANKS=4 };
enum fr_kind { FR_HELLO=0x80, FR_ALLOC=0x81, FR_FREE=0x82, FR_READ=0x83,
    FR_WRITE=0x84, FR_FILL=0x85, FR_COPY=0x86, FR_CRC=0x87,
    FR_STATUS=0x88, FR_IDLE=0x8e, FR_REPLY=0x8f };
enum fr_status { FR_OK=0, FR_BAD_REQUEST=1, FR_NO_SPACE=2,
    FR_BAD_HANDLE=3, FR_BOUNDS=4, FR_DENIED=5, FR_UNSUPPORTED=6,
    FR_IO_ERROR=7 };
enum { FR_FEATURE_ALLOC=1, FR_FEATURE_RW=2, FR_FEATURE_FILL=4,
       FR_FEATURE_COPY=8, FR_FEATURE_CRC=16, FR_FEATURE_STATUS=32,
       FR_FEATURE_LAZY_ZERO=64, FR_FEATURE_REPLAY=128,
       FR_FEATURES=255 };
typedef struct {
    uint8_t type;
    uint16_t src,dst,credit,len;
    uint32_t epoch,seq,ack,job;
    const uint8_t *payload;
} fr_frame;
uint16_t fr_get16(const uint8_t *p);
uint32_t fr_get32(const uint8_t *p);
void fr_put16(uint8_t *p,uint16_t v);
void fr_put32(uint8_t *p,uint32_t v);
uint32_t fr_crc32(const void *p,size_t n);
/* Encode/decode validate v0 version, flags, ids, fragments, lengths,
 * credit <=1, CRC and zero padding. Caller owns slot lifetime. */
bool fr_encode(uint8_t out[FR_SLOT],const fr_frame *f);
bool fr_decode(const uint8_t *slot,size_t n,fr_frame *f);
typedef struct { uint32_t id,generation; } fr_handle;
typedef struct {
    uint32_t base,size,pages,generation;
    uint16_t owner;
    bool live;
    /* Optional resident-graphics protection. Existing objects start mutable.
     * A borrow is a real consumer ownership obligation, never a timeout lease. */
    bool sealed;
    uint32_t borrows;
} fr_object;
typedef struct {
    uint16_t id;
    uint32_t epoch,last;
    uint8_t request[FR_SLOT],reply[FR_SLOT];
} fr_peer;
typedef struct {
    uint64_t accepted,replayed,rejected,read_bytes,write_bytes;
    uint32_t live_objects,used_pages;
} fr_stats;
/* Bounded storage callbacks; partial failure quarantines this local bank.
 * No PSRAM/MMIO pointer crosses into the bank or a kernel. */
typedef struct {
    void *ctx;
    bool (*read)(void *ctx,uint32_t address,uint8_t *out,uint32_t count);
    bool (*write)(void *ctx,uint32_t address,const uint8_t *in,uint32_t count);
} fr_storage;
typedef enum fr_status (*fr_bank_extension_fn)(void *ctx,const fr_frame *request,
                                               uint8_t *out,uint16_t *body);
typedef enum fr_status (*fr_bank_admission_fn)(void *ctx,const fr_frame *request);
typedef struct {
    uint8_t *memory; /* caller-owned admitted ordinary RAM; never MMIO */
    fr_storage storage;
    bool io_failed;
    uint64_t io_failures;
    void *extension_ctx;
    fr_bank_extension_fn extension;
    fr_bank_admission_fn admission;
    uint32_t capacity,epoch;
    uint16_t id;
    fr_object objects[FR_OBJECTS];
    fr_peer peers[FR_PEERS];
    uint8_t initialized[FR_PAGES/8];
    uint8_t scratch[FR_BLOCK];
    fr_stats stats;
} fr_bank;
/* Initial epoch provided by trusted supervisor; monotonically increasing,
 * nonzero epochs across physical reboot require persistent external authority.
 * Init/reset must only be called by the owner when transport/DMA is drained. */
bool fr_bank_init(fr_bank *b,uint16_t id,uint32_t epoch,uint8_t *mem,uint32_t cap);
bool fr_bank_init_backend(fr_bank *b,uint16_t id,uint32_t epoch,
                          const fr_storage *storage,uint32_t cap);
bool fr_bank_bind(fr_bank *b,uint16_t client,uint32_t epoch);
bool fr_bank_reset(fr_bank *b,uint32_t new_epoch);
/* Reset preserves quarantine. Recovery requires a strictly higher bank epoch,
 * drained DMA/transport and independent backend re-admission by the supervisor. */
bool fr_bank_recover(fr_bank *b,uint32_t new_epoch,bool drained,bool admitted);
void fr_bank_quarantine(fr_bank *b);
void fr_bank_set_extension(fr_bank *b,void *ctx,fr_bank_extension_fn extension,
                           fr_bank_admission_fn admission);
bool fr_bank_exchange(fr_bank *b,uint16_t ingress,const uint8_t *req,size_t n,
                      uint8_t reply[FR_SLOT]);
void fr_bank_health(const fr_bank *b,fr_stats *out);
/* Trusted serialized local kernel bridge. Same ownership/generation/lazy-zero
 * semantics as wire access, 1..FR_BLOCK bytes. Does not consume a wire sequence. */
enum fr_status fr_bank_local_info(fr_bank *b,uint16_t owner,uint32_t bank_epoch,
                                  fr_handle handle,uint32_t *size);
enum fr_status fr_bank_local_drop(fr_bank *b,uint16_t owner,uint32_t bank_epoch,
                                  fr_handle handle);
enum fr_status fr_bank_local_read(fr_bank *b,uint16_t owner,uint32_t bank_epoch,
                                  fr_handle handle,uint32_t offset,uint8_t *out,
                                  uint32_t count);
enum fr_status fr_bank_local_write(fr_bank *b,uint16_t owner,uint32_t bank_epoch,
                                   fr_handle handle,uint32_t offset,
                                   const uint8_t *in,uint32_t count);
/* Trusted serialized coordinator helpers; no additional wire opcode.
 * Sealed objects reject all writes, including legacy wire WRITE/FILL/COPY.
 * Acquired objects cannot be freed, rebound or reset until matching retire.
 * Only a caller with proof of actual DMA retirement may retire its borrow. */
enum fr_status fr_bank_local_alloc(fr_bank *b,uint16_t owner,uint32_t bank_epoch,
                                  uint32_t size,uint32_t alignment,fr_handle *out);
enum fr_status fr_bank_local_writable(fr_bank *b,uint16_t owner,uint32_t bank_epoch,
                                     fr_handle handle,uint32_t *size);
enum fr_status fr_bank_local_seal(fr_bank *b,uint16_t owner,uint32_t bank_epoch,
                                 fr_handle handle);
enum fr_status fr_bank_local_acquire(fr_bank *b,uint16_t owner,uint32_t bank_epoch,
                                    fr_handle handle);
enum fr_status fr_bank_local_retire(fr_bank *b,uint16_t owner,uint32_t bank_epoch,
                                   fr_handle handle);

/* Stop-and-wait client. No silent abandonment or sequence reuse. Call
 * init only with a newly authorized client epoch or new bank epoch. */
typedef struct {
    uint16_t id,bank;
    uint32_t epoch,bank_epoch,next;
    bool pending,exhausted;
    uint8_t request[FR_SLOT];
} fr_client;
bool fr_client_init(fr_client *c,uint16_t id,uint16_t bank,uint32_t epoch,uint32_t bank_epoch);
bool fr_client_hello(const fr_client *c,uint8_t out[FR_SLOT]);
bool fr_client_caps(const fr_client *c,const uint8_t *slot,size_t n,fr_frame *f);
bool fr_client_begin(fr_client *c,uint8_t kind,const uint8_t *body,size_t n,uint32_t job);
bool fr_client_accept(fr_client *c,const uint8_t *reply,size_t n,fr_frame *f);
const uint8_t *fr_client_retry(const fr_client *c);
/* Model router: one cell per provisioned client, fair round robin. No
 * hidden dynamic queues. Caller controls time; expires queued work only. */
enum fr_route_state { FR_ROUTE_FREE,FR_ROUTE_QUEUED,FR_ROUTE_REPLY,FR_ROUTE_FAILED,
                      FR_ROUTE_EXPIRED,FR_ROUTE_CANCELLED };
typedef struct {
    uint16_t client;
    enum fr_route_state state;
    uint64_t deadline;
    uint8_t slot[FR_SLOT];
} fr_route_cell;
typedef struct {
    fr_bank *banks[FR_BANKS];
    fr_route_cell cells[FR_PEERS];
    uint8_t cursor;
    uint64_t last_now;
    uint8_t reply[FR_SLOT];
    bool online;
} fr_router;
void fr_router_init(fr_router *r);
bool fr_router_add(fr_router *r,fr_bank *b);
bool fr_router_client(fr_router *r,uint16_t id);
bool fr_router_submit(fr_router *r,uint16_t ingress,const uint8_t *slot,size_t n,uint64_t deadline);
bool fr_router_cancel(fr_router *r,uint16_t ingress);
bool fr_router_step(fr_router *r,uint64_t now);
enum fr_route_state fr_router_take(fr_router *r,uint16_t ingress,uint8_t out[FR_SLOT]);

/* Transport-neutral FD SPI slot adapter. Driver must own hardware queue,
 * READY, CS/OE and DMA buffers, never call complete until actual DMA
 * ownership returns. One aligned pair per endpoint. No hardware enabled. */
enum fr_fd_state { FR_FD_FREE,FR_FD_PREPARED,FR_FD_QUEUED };
typedef struct {
    fr_bank *bank;
    uint16_t peer;
    enum fr_fd_state state;
    uint32_t ticket,bank_epoch,peer_epoch;
    /* naturally aligned arrays for a later qualified DMA driver */
    uint32_t tx[FR_SLOT/4],rx[FR_SLOT/4];
    uint64_t bad_slots;
} fr_fd;
bool fr_fd_init(fr_fd *d,fr_bank *b,uint16_t peer);
bool fr_fd_prepare(fr_fd *d,uint32_t *ticket,const uint8_t **tx,uint8_t **rx);
bool fr_fd_queued(fr_fd *d,uint32_t ticket);
bool fr_fd_ready(const fr_fd *d);
bool fr_fd_complete(fr_fd *d,uint32_t ticket,size_t bytes);
bool fr_fd_drain(fr_fd *d,uint32_t ticket,bool driver_confirmed);
/* Master-side ownership and retry pump for the same FD slot protocol.
 * The external driver alone owns actual CS, READY, DMA, and deadlines.
 * An unresolved terminal result leaves the original client request pending. */
enum fr_master_result { FR_MASTER_IDLE,FR_MASTER_RUNNING,FR_MASTER_DONE,FR_MASTER_UNKNOWN };
enum { FR_MASTER_SEND_LIMIT=3, FR_MASTER_POLL_LIMIT=2 };
typedef struct {
    fr_client *client;
    uint16_t local,remote;
    uint32_t client_epoch,bank_epoch,seq,ticket;
    uint64_t deadline,last_now;
    enum fr_fd_state state;
    enum fr_master_result result;
    uint8_t sends,polls;
    bool send_next,prepared_send;
    uint32_t tx[FR_SLOT/4],rx[FR_SLOT/4];
} fr_master;
bool fr_master_init(fr_master *m,fr_client *c);
bool fr_master_start(fr_master *m,uint64_t now,uint64_t deadline);
bool fr_master_prepare(fr_master *m,uint64_t now,uint32_t *ticket,const uint8_t **tx,uint8_t **rx);
bool fr_master_queued(fr_master *m,uint32_t ticket);
bool fr_master_complete(fr_master *m,uint32_t ticket,size_t bytes,uint64_t now);
/* Only call after a confirmed driver drain/no DMA ownership. */
bool fr_master_abort(fr_master *m,uint32_t ticket,bool driver_confirmed);
bool fr_master_reply(const fr_master *m,fr_frame *f);
#ifdef __cplusplus
}
#endif
#endif
