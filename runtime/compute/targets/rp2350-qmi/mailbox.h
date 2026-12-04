#ifndef ESPL_QMI_MAILBOX_H
#define ESPL_QMI_MAILBOX_H
#include <stdint.h>
enum cm_qmi_command { CM_QMI_STATUS=1,CM_QMI_ARM=2,CM_QMI_PROBE=3,
                      CM_QMI_VERIFY=4,CM_QMI_STOP=5 };
#define CM_QMI_A_MEM_KEY UINT32_C(0x49303542) /* ISO005B standard-grade only; legacy keys rejected */
typedef struct {
    /* Write arguments/command then command_seq LAST. */
    uint32_t command_seq,command,arm_key,population_key,requested_hz,test_bytes,seed,abort_requested;
    /* Read snapshot_begin/fields/snapshot_end; require equal even values. */
    uint32_t snapshot_begin,result,state,experimental,completed_seq,nominal_hz,system_hz;
    uint32_t verified_bytes,first_bad_address,expected,observed,errors,timeouts,aborts;
    uint32_t id[2],read_bytes_low,read_bytes_high,write_bytes_low,write_bytes_high;
    uint32_t transactions_low,transactions_high,snapshot_end;
} cm_qmi_mailbox;
extern volatile cm_qmi_mailbox qmi_mailbox;
#endif
