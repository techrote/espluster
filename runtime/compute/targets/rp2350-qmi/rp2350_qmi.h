#ifndef ESPL_RP2350_QMI_H
#define ESPL_RP2350_QMI_H
#include "psram_guard.h"
typedef struct {
    uint32_t sys_hz;
    bool mapped;
    volatile uint32_t *abort_requested;
    uint32_t timeouts,aborts;
} cm_qmi_target;
/* SRAM-only, single-core owner, no QMI DMA and no code/consts in XIP. */
void cm_qmi_safe_idle(cm_qmi_target *target);
cm_psram_io cm_qmi_io(cm_qmi_target *target);
#endif
