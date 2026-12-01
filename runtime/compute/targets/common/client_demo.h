#ifndef CM_CLIENT_DEMO_H
#define CM_CLIENT_DEMO_H
#include "cm_service.h"
enum { CD_RESIDENT_BYTES=4096,CD_REPEATS=8,CD_MAX_REPEATS=512 };
typedef enum { CD_HELLO,CD_CAPS,CD_ALLOC,CD_WRITE,CD_SUBMIT,CD_POLL,CD_RELEASE,CD_READ,CD_FREE,CD_STATUS,CD_DONE,CD_FAILED } cd_phase;
typedef struct {
 fr_client client;fr_handle object;cm_ticket job;cd_phase phase;
 uint32_t offset,repetitions,target_repetitions,polls,expected_crc,observed_crc,slots,operations,retries,op_slots;
 uint64_t now,operation_deadline;uint8_t request_kind;bool prepared,has_reply;
 uint8_t tx[FR_SLOT],last_reply[FR_SLOT],body[FR_PAYLOAD],pattern[CD_RESIDENT_BYTES];
 const char *failure;
} cd_client;
bool cd_init(cd_client *,uint16_t,uint16_t,uint32_t,uint32_t,uint64_t);
bool cd_init_repeats(cd_client *,uint16_t,uint16_t,uint32_t,uint32_t,uint32_t,uint64_t);
bool cd_prepare(cd_client *,uint64_t,const uint8_t **);
bool cd_complete(cd_client *,const uint8_t *,size_t,uint64_t);
bool cd_finished(const cd_client *);
bool cd_success(const cd_client *);
#endif
