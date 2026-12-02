#ifndef CM_FIR_CLIENT_H
#define CM_FIR_CLIENT_H
#include "cm_service.h"
/* Fixed first-article workload; no dynamic code/allocation or variable job count. */
enum { FF_SAMPLES=3840, FF_TAPS=64, FF_JOBS=8, FF_SAMPLE_BYTES=7680,
 FF_STATE_BYTES=136, FF_COEFFICIENT_BYTES=128, FF_RESIDENT_PAGE_BYTES=15872,
 FF_OBJECTS=4, FF_SOURCE=0, FF_DESTINATION=1, FF_STATE=2, FF_COEFFICIENTS=3 };
typedef enum { FF_HELLO,FF_CAPS,FF_ALLOC,FF_WRITE_INPUT,FF_WRITE_COEFFICIENTS,
 FF_ZERO_STATE,FF_SUBMIT,FF_POLL,FF_READ_OUTPUT,FF_READ_STATE,FF_RELEASE,
 FF_FREE,FF_STATUS,FF_DONE,FF_FAILED } ff_phase;
typedef struct {
 fr_client client; fr_handle objects[FF_OBJECTS]; cm_ticket job; ff_phase phase;
 uint32_t allocations,frees,repetitions,jobs_completed,outputs_verified;
 uint32_t offset,pending_count,polls,crc_accumulator,final_state_crc,output_crc[FF_JOBS];
 uint32_t slots,operations,retries,op_slots;
 uint64_t now,operation_deadline,kernel_macs,kernel_reads,kernel_writes;
 uint8_t request_kind; bool prepared,has_reply,state_verified;
 uint8_t tx[FR_SLOT],last_reply[FR_SLOT],body[FR_PAYLOAD];
 const char *failure;
} ff_client;
extern const uint32_t ff_expected_output_crc[FF_JOBS];
#define FF_EXPECTED_STATE_CRC UINT32_C(0x5f23ec37)
uint8_t ff_input_byte(uint32_t);
uint8_t ff_expected_state_byte(uint32_t);
bool ff_init(ff_client *,uint16_t,uint16_t,uint32_t,uint32_t,uint64_t);
bool ff_prepare(ff_client *,uint64_t,const uint8_t **);
bool ff_complete(ff_client *,const uint8_t *,size_t,uint64_t);
bool ff_finished(const ff_client *);
bool ff_success(const ff_client *);
#endif
