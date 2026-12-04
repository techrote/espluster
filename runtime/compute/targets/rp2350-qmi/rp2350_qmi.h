#ifndef ESPL_RP2350_QMI_H
#define ESPL_RP2350_QMI_H
#include "psram_guard.h"
#include "interlock005b.h"
#define ISO005_GPIO_REQUEST 2u
#define ISO005_GPIO_FIXTURE 3u
#define ISO005_GPIO_PG 24u
#define ISO005_GPIO_GATE 25u
#define ISO005B_GPIO_CS1 0u
#define ISO005B_GPIO_DONE 1u
#define ISO005B_GPIO_TICKET 26u
#define ISO005B_GPIO_FAULT 27u
#define ISO005B_GPIO_CYCLE 28u
#define ISO005B_GPIO_WINDOW 29u
#ifndef CM_QMI_ISO005B_ENABLE
#define CM_QMI_ISO005B_ENABLE 0
#endif
typedef struct {
    uint32_t sys_hz;
    bool mapped;
    volatile uint32_t *abort_requested;
    uint32_t timeouts,aborts;
    b05_guard iso;
    bool gpio_initialized;
} cm_qmi_target;
void cm_qmi_safe_idle(cm_qmi_target *target);
/* Version 3, independent diagnostic object. The original command mailboxes
 * retain their layouts. Digital inputs are not analogue rail/CE measurements. */
typedef struct { uint32_t begin,magic,version,state,reason,request,fixture,pg,gate,
 dwell_us,requests,build_enable,fault,cycle,window,selected,completed,grade_ce_ns,profile_hz,done,end; } cm_iso005b_diag;
extern volatile cm_iso005b_diag iso005b_diag;
bool cm_qmi_poll(cm_qmi_target *target);
void cm_qmi_report_iso(const cm_qmi_target *target);
cm_psram_io cm_qmi_io(cm_qmi_target *target);
#endif
