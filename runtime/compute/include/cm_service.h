#ifndef ESPL_CM_SERVICE_H
#define ESPL_CM_SERVICE_H
#include "fabric.h"
#include "espl_kernels.h"
/* Static ESPL v0 extension, sharing bank sequence/replay/epoch semantics. */
enum cm_kind { CM_CAPS=0x89, CM_SUBMIT=0x8a, CM_POLL=0x8b, CM_CANCEL=0x8c, CM_RELEASE=0x8d };
enum cm_kernel { CM_FILL=0, CM_COPY=1, CM_CRC=2, CM_FIR_Q15=3, CM_DELAY_Q15=4,
                 CM_CA_STEP=5, CM_DIFFUSION=6, CM_FFT=7, CM_KERNEL_COUNT=8,
                 CM_CA_WORLD=8, CM_DIFFUSION_WORLD=9, CM_SPECTRUM256=10,
                 CM_FIR_DECIMATE=11, CM_SYNTH_DELAY_Q15=12, CM_FIELD_OBSERVE=13,
                 CM_RESIDENT_KERNEL_COUNT=14,
                 CM_GFX_PALETTE_EXPAND=14, CM_GFX_BYTESWAP=15, CM_GFX_XOR=16,
                 CM_GFX_BLEND=17, CM_GFX_SCALE_NEAREST=18, CM_GFX_COMPARE=19,
                 CM_GFX_PUBLISH=20, CM_GRAPHICS_KERNEL_COUNT=21 };
/* Nonempty CM_CAPS query selects the additive resident ABI; empty retains v1. */
#define CM_RESIDENT_SELECTOR UINT32_C(0x32304352)
/* RG01 is an additive capability selector; no new ESPL wire frame types. */
#define CM_GRAPHICS_SELECTOR UINT32_C(0x31304752)
enum { CM_GRAPHICS_VERSION=3, CM_GRAPHICS_QUANTUM_PIXELS=240,
       CM_GRAPHICS_SCALE_SOURCE_WIDTH=512 };
enum { CM_RESIDENT_VERSION=2, CM_WORLD_ZERO=0, CM_WORLD_PERIODIC=1,
 CM_WORLD_CLAMP=2, CM_SPECTRUM_STATE_BYTES=1032, CM_DECIMATE_STATE_BYTES=140,
 CM_SPECTRUM_BANDS=16, CM_SPECTRUM_MAX_FRAMES=64,
 CM_SPECTRUM_MAX_ACCUMULATED_FRAMES=1048576,
 CM_SYNTH_HEADER_BYTES=24, CM_SYNTH_VOICE_BYTES=12, CM_OBSERVE_EDGE=32 };
enum cm_job_state { CM_FREE=0, CM_QUEUED=1, CM_RUNNING=2, CM_DONE=3, CM_CANCELLED=4, CM_FAILED=5 };
enum cm_failure { CM_FAILURE_NONE=0, CM_FAILURE_CANCEL=1, CM_FAILURE_DEADLINE=2,
 CM_FAILURE_BANK_RESET=3, CM_FAILURE_CLIENT_RESET=4, CM_FAILURE_STORAGE=5, CM_FAILURE_KERNEL=6 };
enum { CM_VERSION=1, CM_JOBS=4, CM_SUBMIT_BYTES=64, CM_POLL_BYTES=64, CM_CAPS_BYTES=32,
 CM_CHUNK_SAMPLES=240, CM_MAX_UNITS=1048576, CM_MAX_DEADLINE_US=60000000,
 CM_FIR_STATE_BYTES=136, CM_DELAY_HEADER_BYTES=16 };
enum { CM_CAP_ARMED=1, CM_CAP_STORAGE_HEALTHY=2, CM_OUTPUT_VALID=1,
 CM_OUTPUT_DROPPED=2, CM_STATE_DROPPED=4 };
typedef struct { uint32_t id,generation; } cm_ticket;
typedef struct {
 uint16_t kernel,flags;
 fr_handle source,destination,state,auxiliary;
 uint32_t source_offset,destination_offset,state_offset;
 uint32_t count,param0,param1,deadline_us;
} cm_submission;
typedef struct {
 enum cm_job_state state;
 enum cm_failure failure;
 uint32_t generation,bank_epoch,client_epoch,progress,result,flags;
 uint16_t owner;
 uint64_t deadline,read_bytes,write_bytes;
 bool touched_state,prepared;
 cm_submission request;
 ec_fir_q15_state fir;
 int16_t coefficients[EC_MAX_FIR_TAPS];
 uint32_t delay_cursor;
 uint32_t observe_sum[CM_OBSERVE_EDGE],observe_count[CM_OBSERVE_EDGE];
 ec_metrics metrics;
} cm_job;
typedef struct {
 uint64_t submitted,completed,cancelled,expired,failed,steps,bad_clock;
 uint32_t queue_high_water;
} cm_service_stats;
typedef struct {
 fr_bank *bank;
 uint32_t bank_epoch;
 uint64_t now;
 uint8_t cursor;
 bool armed;
 uint32_t resident_client_epoch[FR_PEERS];
 uint32_t graphics_client_epoch[FR_PEERS];
 cm_job jobs[CM_JOBS];
 cm_service_stats stats;
 /* One foreground owner; no concurrent use of this shared SRAM staging. */
 uint8_t bytes[2048];
 int16_t input[CM_CHUNK_SAMPLES],old[CM_CHUNK_SAMPLES];
 int16_t output[CM_CHUNK_SAMPLES],update[CM_CHUNK_SAMPLES];
 uint16_t field[3*(EC_MAX_TILE_WIDTH+2)],field_out[EC_MAX_TILE_WIDTH];
 ec_complex32 fft[256];
} cm_service;
bool cm_service_init(cm_service *service,fr_bank *bank);
bool cm_service_arm(cm_service *service,bool arm);
/* Trusted foreground owner: retire a disconnected client's active work only.
 * No DMA/storage ownership may be changed concurrently with this call. */
uint32_t cm_service_cancel_owner(cm_service *service,uint16_t owner);
bool cm_service_time(cm_service *service,uint64_t now_us);
/* One bounded scheduling quantum, false when idle or on backward clock. */
bool cm_service_step(cm_service *service,uint64_t now_us);
bool cm_service_exchange(cm_service *service,uint16_t ingress,
 const uint8_t request[FR_SLOT],uint8_t reply[FR_SLOT],uint64_t now_us);
void cm_submission_encode(uint8_t out[CM_SUBMIT_BYTES],const cm_submission *job);
bool cm_submission_decode(cm_submission *job,const uint8_t *body,size_t bytes);
/* fr_client_begin constructs requests; use this validator for extension replies. */
bool cm_client_accept(fr_client *client,const uint8_t *reply,size_t bytes,fr_frame *decoded);
#endif
