#ifndef ESPL_PSRAM_GUARD_H
#define ESPL_PSRAM_GUARD_H
#include "fabric.h"
/* Electrical admission is external; this module controls software state only. */
enum { CM_PSRAM_BYTES=8*1024*1024, CM_PSRAM_TEST_BLOCK=256 };
#define CM_PSRAM_ARM_KEY UINT32_C(0x41524d31)
enum cm_psram_state { CM_PSRAM_IDLE, CM_PSRAM_ARMED, CM_PSRAM_IDENTIFIED,
                       CM_PSRAM_READY, CM_PSRAM_QUARANTINED, CM_PSRAM_STOPPED };
typedef struct {
    uint32_t sys_hz,requested_hz,nominal_hz;
    uint16_t memory_div,direct_div;
    uint8_t max_select,min_deselect;
} cm_psram_profile;
typedef struct {
    void *ctx;
    bool (*probe)(void *ctx,const cm_psram_profile *profile,uint8_t id[8]);
    bool (*read)(void *ctx,uint32_t offset,uint8_t *out,uint32_t count);
    bool (*write)(void *ctx,uint32_t offset,const uint8_t *in,uint32_t count);
    void (*stop)(void *ctx);
} cm_psram_io;
typedef struct {
    cm_psram_io io;
    cm_psram_profile profile;
    enum cm_psram_state state;
    uint8_t id[8];
    uint32_t verified_bytes,first_bad_address;
    uint64_t read_bytes,write_bytes,transactions,errors,verified_words;
    uint8_t expected,observed;
} cm_psram;
bool cm_psram_make_profile(uint32_t sys_hz,uint32_t requested_hz,cm_psram_profile *out);
bool cm_psram_init(cm_psram *m,const cm_psram_io *io,const cm_psram_profile *profile);
bool cm_psram_arm(cm_psram *m,uint32_t key,bool static_a_mem_admitted);
bool cm_psram_probe(cm_psram *m);
bool cm_psram_verify(cm_psram *m,uint32_t bytes,uint32_t seed);
void cm_psram_stop(cm_psram *m);
void cm_psram_quarantine(cm_psram *m);
bool cm_psram_storage(cm_psram *m,fr_storage *out,uint32_t *capacity);
uint8_t cm_psram_pattern(uint32_t address,uint32_t seed,unsigned pass);
#endif
