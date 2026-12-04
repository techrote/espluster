#ifndef ESPL_CYD_SLOT_BRIDGE_H
#define ESPL_CYD_SLOT_BRIDGE_H
#include "fabric.h"
/* Serialized transport-neutral relay, exact ESPL slots only.
 * Not a physical or wireless driver; no direct DMA access to bridge buffers.
 * All time arguments are monotonic microseconds from the bridge owner.
 * No reset/rearm of a live object. External session authority required. */
enum sb_state { SB_FRESH, SB_EMPTY, SB_QUEUED, SB_ACTIVE, SB_REPLY, SB_QUARANTINE };
typedef struct {
    enum sb_state state;
    uint16_t client, bank;
    uint32_t client_epoch, bank_epoch, ticket;
    uint64_t now, deadline;
    uint8_t tx[FR_SLOT], rx[FR_SLOT];
} slot_bridge;
bool sb_arm(slot_bridge *s,uint16_t client,uint16_t bank,uint32_t ce,uint32_t be,
            bool externally_admitted,uint64_t now);
bool sb_submit(slot_bridge *s,const uint8_t *slot,size_t n,uint64_t now,
               uint64_t deadline,uint32_t *ticket);
bool sb_take(slot_bridge *s,uint32_t ticket,uint8_t out[FR_SLOT],uint64_t now);
bool sb_complete(slot_bridge *s,uint32_t ticket,const uint8_t *slot,size_t n,
                 bool driver_drained,uint64_t now);
bool sb_collect(slot_bridge *s,uint32_t ticket,uint8_t out[FR_SLOT],uint64_t now);
void sb_tick(slot_bridge *s,uint64_t now);
void sb_fault(slot_bridge *s);
#endif
