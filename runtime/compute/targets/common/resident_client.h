#ifndef CM_RESIDENT_CLIENT_H
#define CM_RESIDENT_CLIENT_H
#include "cm_service.h"
/* Fixed offline/first-article-candidate workload, with inherited slot ownership. */
enum { RW_WIDTH=64, RW_HEIGHT=64, RW_BYTES=4096, RW_STEPS=8, RW_JOBS=2,
 RW_OBJECTS=3, RW_RESIDENT_PAGE_BYTES=12288 };
typedef enum { RW_HELLO,RW_CAPS,RW_ALLOC,RW_UPLOAD,RW_SUBMIT,RW_POLL,
 RW_READ,RW_RELEASE,RW_FREE,RW_STATUS,RW_DONE,RW_FAILED } rw_phase;
typedef struct {
 fr_client client;fr_handle objects[RW_OBJECTS];cm_ticket job;rw_phase phase;
 uint32_t allocations,frees,repetitions,jobs_completed,observations_verified;
 uint32_t offset,pending_count,polls,crc_accumulator,output_crc[RW_JOBS];
 uint32_t slots,operations,retries,op_slots;
 uint64_t now,operation_deadline,kernel_reads,kernel_writes;
 bool prepared,has_reply,final_verified;uint8_t request_kind;
 uint8_t tx[FR_SLOT],last_reply[FR_SLOT],body[FR_PAYLOAD];
 const char *failure;
} rw_client;
extern const uint32_t rw_expected_crc[RW_JOBS];
uint8_t rw_input_byte(uint32_t offset);
bool rw_init(rw_client *,uint16_t,uint16_t,uint32_t,uint32_t,uint64_t);
bool rw_prepare(rw_client *,uint64_t,const uint8_t **);
bool rw_complete(rw_client *,const uint8_t *,size_t,uint64_t);
bool rw_finished(const rw_client *);
bool rw_success(const rw_client *);
#endif
