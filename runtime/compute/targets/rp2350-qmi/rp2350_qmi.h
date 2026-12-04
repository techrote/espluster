#ifndef ESPL_RP2350_QMI_H
#define ESPL_RP2350_QMI_H
#include "psram_guard.h"
#include "iso005_guard.h"
#define ISO005_GPIO_REQUEST 2u
#define ISO005_GPIO_FIXTURE 3u
#define ISO005_GPIO_PG 24u
#define ISO005_GPIO_GATE 25u
#ifndef CM_QMI_ISO005_ENABLE
#define CM_QMI_ISO005_ENABLE 0
#endif
typedef struct {
    uint32_t sys_hz;
    bool mapped;
    volatile uint32_t *abort_requested;
    uint32_t timeouts,aborts;
    iso005_guard iso;
    bool gpio_initialized;
} cm_qmi_target;
/* SRAM-only, single-core owner, no QMI DMA and no code/consts in XIP. */
void cm_qmi_safe_idle(cm_qmi_target *target);
/* Separate diagnostic ABI; original QMI and machine mailbox layouts unchanged.
 * Digital GPIO observations, never analogue measurements. */
typedef struct { uint32_t begin,magic,version,state,reason,request,fixture,pg,gate,
 dwell_us,requests,build_enable,end; } cm_iso005_diag;
extern volatile cm_iso005_diag iso005_diag;
bool cm_qmi_poll(cm_qmi_target *target);
void cm_qmi_report_iso(const cm_qmi_target *target);
cm_psram_io cm_qmi_io(cm_qmi_target *target);
#endif
