#ifndef ESPL_GFX_FLASH_BANK_H
#define ESPL_GFX_FLASH_BANK_H
#include "fabric.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    void *context;
    uint32_t bytes;
    bool (*read_flash)(void *,uint32_t,uint8_t *,uint32_t);
} gfx_flash_source;
/* Trusted boot-time immutable object import. New/drained bank only; backing
 * source remains immutable and live for entire bank session. Returns one sealed
 * owner-bound handle. Mutation opcodes are explicitly denied. The legacy v0
 * HELLO still describes generic fabric facilities; role_features below is the
 * actual admitted subset and MUST be checked by an appliance client.
 */
#define GFX_FLASH_ROLE_FEATURES (FR_FEATURE_RW|FR_FEATURE_CRC|FR_FEATURE_STATUS|FR_FEATURE_REPLAY)
bool gfx_flash_bank_init(fr_bank *bank,uint16_t bank_id,uint32_t bank_epoch,
    uint16_t owner,uint32_t owner_epoch,gfx_flash_source *source,fr_handle *handle);
#ifdef __cplusplus
}
#endif
#endif
