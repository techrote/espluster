#include "rp2350_qmi.h"
#include "mailbox.h"
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/sync.h"
volatile cm_qmi_mailbox qmi_mailbox={.requested_hz=B05_MAPPED_HZ,.test_bytes=4096,.seed=0x2350a};
static cm_psram memory;
static cm_qmi_target target;
static uint32_t snapshot;
static void report(uint32_t result,uint32_t completed){
    cm_qmi_report_iso(&target);
    qmi_mailbox.snapshot_begin=++snapshot;__dmb();
    qmi_mailbox.result=result;qmi_mailbox.state=(uint32_t)memory.state;
    qmi_mailbox.experimental=CM_QMI_EXPERIMENTAL;qmi_mailbox.completed_seq=completed;
    qmi_mailbox.nominal_hz=memory.profile.nominal_hz;qmi_mailbox.system_hz=memory.profile.sys_hz;
    qmi_mailbox.verified_bytes=memory.verified_bytes;qmi_mailbox.first_bad_address=memory.first_bad_address;
    qmi_mailbox.expected=memory.expected;qmi_mailbox.observed=memory.observed;
    qmi_mailbox.errors=(uint32_t)memory.errors;qmi_mailbox.timeouts=target.timeouts;qmi_mailbox.aborts=target.aborts;
    qmi_mailbox.id[0]=(uint32_t)memory.id[0]|((uint32_t)memory.id[1]<<8)|((uint32_t)memory.id[2]<<16)|((uint32_t)memory.id[3]<<24);
    qmi_mailbox.id[1]=(uint32_t)memory.id[4]|((uint32_t)memory.id[5]<<8)|((uint32_t)memory.id[6]<<16)|((uint32_t)memory.id[7]<<24);
    qmi_mailbox.read_bytes_low=(uint32_t)memory.read_bytes;qmi_mailbox.read_bytes_high=(uint32_t)(memory.read_bytes>>32);
    qmi_mailbox.write_bytes_low=(uint32_t)memory.write_bytes;qmi_mailbox.write_bytes_high=(uint32_t)(memory.write_bytes>>32);
    qmi_mailbox.transactions_low=(uint32_t)memory.transactions;qmi_mailbox.transactions_high=(uint32_t)(memory.transactions>>32);
    __dmb();qmi_mailbox.snapshot_end=++snapshot;__dmb();qmi_mailbox.snapshot_begin=snapshot;
}
int main(void){
    target.abort_requested=&qmi_mailbox.abort_requested;
    cm_qmi_safe_idle(&target);
    cm_psram_profile profile;cm_psram_io io=cm_qmi_io(&target);
    bool initialized=cm_psram_make_profile(clock_get_hz(clk_sys),B05_MAPPED_HZ,&profile)&&cm_psram_init(&memory,&io,&profile);
    if(!initialized){qmi_mailbox.result=3;for(;;)tight_loop_contents();}
    uint32_t last=0;report(0,last);
    for(;;){
        if(target.mapped&&!cm_qmi_poll(&target)){cm_psram_quarantine(&memory);report(2,last);}
        if(qmi_mailbox.abort_requested&&memory.state!=CM_PSRAM_STOPPED&&memory.state!=CM_PSRAM_QUARANTINED){
            cm_psram_stop(&memory);report(2,last);
        }
        uint32_t seq=qmi_mailbox.command_seq;
        if(seq==last){tight_loop_contents();continue;}
        __dmb();uint32_t cmd=qmi_mailbox.command;
        if(last==UINT32_MAX||seq!=last+1u){
            qmi_mailbox.arm_key=0;qmi_mailbox.population_key=0;
            cm_psram_quarantine(&memory);report(2,last);continue;
        }
        bool ok=false;
        if(cmd==CM_QMI_STATUS)ok=true;
        else if(cmd==CM_QMI_STOP){cm_psram_stop(&memory);ok=true;}
#if CM_QMI_EXPERIMENTAL
        else if(cmd==CM_QMI_ARM&&memory.state==CM_PSRAM_IDLE){
            if(cm_psram_make_profile(clock_get_hz(clk_sys),qmi_mailbox.requested_hz,&profile)){
                memory.profile=profile;
                ok=cm_psram_arm(&memory,qmi_mailbox.arm_key,qmi_mailbox.population_key==CM_QMI_A_MEM_KEY);
            }
            qmi_mailbox.arm_key=0;qmi_mailbox.population_key=0;
        }else if(cmd==CM_QMI_PROBE)ok=cm_psram_probe(&memory);
        else if(cmd==CM_QMI_VERIFY)ok=cm_psram_verify(&memory,qmi_mailbox.test_bytes,qmi_mailbox.seed);
#endif
        last=seq;report(ok?0u:1u,last);
    }
}
