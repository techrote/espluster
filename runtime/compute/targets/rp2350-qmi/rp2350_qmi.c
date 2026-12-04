#include "rp2350_qmi.h"
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/flash.h"
#include "hardware/gpio.h"
#include "hardware/sync.h"
#include "hardware/structs/qmi.h"
#include "hardware/structs/pads_qspi.h"
#include "hardware/structs/io_qspi.h"
#include "hardware/structs/io_bank0.h"
#include "hardware/regs/io_bank0.h"
#include "hardware/structs/xip.h"
#include "hardware/regs/qmi.h"
#include "hardware/regs/xip.h"
#include "hardware/regs/addressmap.h"
/* ISO005B: direct CS1 and uncached M1 byte accesses under independent
 * transaction windows. Build-only candidate: not electrically admitted. */
volatile cm_iso005b_diag iso005b_diag;
static uint32_t iso_seq;
static b05_inputs inputs(const cm_qmi_target *t){
    return (b05_inputs){.fixture=gpio_get(ISO005_GPIO_FIXTURE),.pg=gpio_get(ISO005_GPIO_PG),
        .gate=gpio_get(ISO005_GPIO_GATE),.cycle=gpio_get(ISO005B_GPIO_CYCLE),
        .window=gpio_get(ISO005B_GPIO_WINDOW),.fault=gpio_get(ISO005B_GPIO_FAULT),
        .done=gpio_get(ISO005B_GPIO_DONE),.selected=gpio_get(ISO005B_GPIO_CS1),.abort=t->abort_requested&&*t->abort_requested};
}
static void isolate(cm_qmi_target *t){
    gpio_put(ISO005_GPIO_REQUEST,0);
    gpio_put(ISO005B_GPIO_TICKET,0);
    if(t&&!t->gpio_initialized){
        const uint outputs[]={ISO005_GPIO_REQUEST,ISO005B_GPIO_TICKET};
        for(unsigned i=0;i<2;i++){gpio_init(outputs[i]);gpio_put(outputs[i],0);gpio_set_dir(outputs[i],GPIO_OUT);}
        const uint pins[]={ISO005_GPIO_FIXTURE,ISO005_GPIO_PG,ISO005_GPIO_GATE,ISO005B_GPIO_FAULT,ISO005B_GPIO_CYCLE,ISO005B_GPIO_WINDOW,ISO005B_GPIO_DONE};
        for(unsigned i=0;i<sizeof(pins)/sizeof(pins[0]);i++){gpio_init(pins[i]);gpio_disable_pulls(pins[i]);}
        gpio_init(ISO005B_GPIO_CS1);gpio_pull_down(ISO005B_GPIO_CS1);
        t->gpio_initialized=true;
    }
    __dmb();
}
void cm_qmi_report_iso(const cm_qmi_target *t){
    b05_inputs s=inputs(t);
    iso005b_diag.begin=++iso_seq;__dmb();
    iso005b_diag.magic=0x49303542u;iso005b_diag.version=3;
    iso005b_diag.state=t->iso.state;iso005b_diag.reason=t->iso.reason;
    iso005b_diag.request=t->iso.request;iso005b_diag.fixture=s.fixture;
    iso005b_diag.pg=s.pg;iso005b_diag.gate=s.gate;
    iso005b_diag.dwell_us=t->iso.dwell_us;iso005b_diag.requests=t->iso.requests;
    iso005b_diag.build_enable=CM_QMI_ISO005B_ENABLE;
    iso005b_diag.fault=s.fault;iso005b_diag.cycle=s.cycle;iso005b_diag.window=s.window;
    iso005b_diag.selected=s.selected;iso005b_diag.done=s.done;iso005b_diag.completed=t->iso.completed;
    iso005b_diag.grade_ce_ns=8000u;iso005b_diag.profile_hz=B05_MAPPED_HZ;
    __dmb();iso005b_diag.end=++iso_seq;__dmb();iso005b_diag.begin=iso_seq;
}
void cm_qmi_safe_idle(cm_qmi_target *t){
    isolate(t); /* disconnect before controller or pin changes */
    if(t){t->mapped=false;if(t->iso.state!=B05_OFF)b05_stop(&t->iso);}
    gpio_set_oeover(ISO005B_GPIO_CS1,GPIO_OVERRIDE_LOW);
    gpio_set_dir(ISO005B_GPIO_CS1,GPIO_IN);
    gpio_put(ISO005B_GPIO_CS1,0);
    io_bank0_hw->io[ISO005B_GPIO_CS1].ctrl =
        (GPIO_FUNC_SIO<<IO_BANK0_GPIO0_CTRL_FUNCSEL_LSB) |
        (GPIO_OVERRIDE_LOW<<IO_BANK0_GPIO0_CTRL_OEOVER_LSB);
    gpio_pull_down(ISO005B_GPIO_CS1);
    qmi_hw->direct_csr=0;
    xip_ctrl_hw->ctrl&=~(XIP_CTRL_WRITABLE_M0_BITS|XIP_CTRL_WRITABLE_M1_BITS);
    for(unsigned i=0;i<6;i++)pads_qspi_hw->io[i]=
        PADS_QSPI_GPIO_QSPI_SCLK_ISO_BITS|PADS_QSPI_GPIO_QSPI_SCLK_OD_BITS;
    __dmb();
}
static void stop(void *ctx){cm_qmi_target *t=(cm_qmi_target *)ctx;if(t)b05_stop(&t->iso);cm_qmi_safe_idle(t);}
bool cm_qmi_poll(cm_qmi_target *t){
    if(t&&b05_ready(&t->iso,inputs(t)))return true;
    if(t)cm_qmi_safe_idle(t);
    return false;
}
#if CM_QMI_EXPERIMENTAL
static bool before(uint32_t deadline){return (int32_t)(time_us_32()-deadline)<0;}
static bool wait_csr(uint32_t mask,bool set,uint32_t deadline){
    while(!!(qmi_hw->direct_csr&mask)!=set)if(!before(deadline))return false;
    return before(deadline);
}
static bool fail(cm_qmi_target *t,unsigned reason){b05_fail(&t->iso,reason);cm_qmi_safe_idle(t);return false;}
static bool window_open(cm_qmi_target *t){
    uint32_t deadline=time_us_32()+B05_WAIT_US;
    b05_inputs s=inputs(t);
    while(s.cycle||s.window||s.gate||s.done){
        /* Normal previous window can finish; only a completed transaction is
         * allowed to reach READY. No new ticket during independent cooldown. */
        if(!b05_valid(s)||s.selected||!before(deadline))return fail(t,B05_LOST);
        s=inputs(t);
    }
    if(!b05_ticket(&t->iso,s,time_us_32()))return fail(t,B05_PROTOCOL);
    gpio_put(ISO005B_GPIO_TICKET,1);__dmb();
    while(t->iso.state==B05_WAIT){
        if(!b05_wait(&t->iso,inputs(t),time_us_32()))return fail(t,B05_TIMEOUT);
    }
    gpio_put(ISO005B_GPIO_TICKET,0);__dmb();
    /* Gate GPIO high does not prove switch conduction. Reserve 32 sys cycles
     * as a candidate settling interval; actual delay must be qualified. */
    busy_wait_at_least_cycles(32);
    return b05_live(&t->iso,inputs(t))||fail(t,B05_LOST);
}
static bool window_done(cm_qmi_target *t){
    /* Ensure completion is witnessed before deadline; fail if window fell
     * even when the CPU eventually returns from a stalled access. */
    uint32_t deadline=time_us_32()+2u;
    for(;;){
        b05_inputs s=inputs(t);
        if(!b05_valid(s)||!s.cycle||!s.window||!before(deadline))return fail(t,B05_LOST);
        if(s.done&&!s.gate&&!s.selected)return b05_complete(&t->iso,s);
    }
}
static bool finish(cm_qmi_target *t,uint32_t csr,uint32_t deadline){
    bool ok=wait_csr(QMI_DIRECT_CSR_TXEMPTY_BITS,true,deadline)&&
        wait_csr(QMI_DIRECT_CSR_BUSY_BITS,false,deadline)&&b05_live(&t->iso,inputs(t));
    if(!ok)return fail(t,B05_TIMEOUT);
    qmi_hw->direct_csr=csr;__dmb();
    /* The external completion latch witnesses the select release. */
    return window_done(t);
}
static bool command(cm_qmi_target *t,uint32_t csr,uint8_t cmd){
    uint32_t irq=save_and_disable_interrupts();
    bool ok=window_open(t);
    if(ok){
        uint32_t deadline=time_us_32()+6u;
        qmi_hw->direct_csr=csr|QMI_DIRECT_CSR_ASSERT_CS1N_BITS;
        busy_wait_at_least_cycles(8);
        qmi_hw->direct_tx=QMI_DIRECT_TX_NOPUSH_BITS|cmd;
        ok=finish(t,csr,deadline);
    }
    restore_interrupts(irq);return ok;
}
static bool identify(cm_qmi_target *t,uint32_t csr,uint8_t id[8]){
    uint32_t irq=save_and_disable_interrupts();
    bool ok=window_open(t);
    if(ok){
        uint32_t deadline=time_us_32()+6u;
        qmi_hw->direct_csr=csr|QMI_DIRECT_CSR_ASSERT_CS1N_BITS;
        busy_wait_at_least_cycles(8);
        for(unsigned i=0;i<6&&ok;i++){
            ok=wait_csr(QMI_DIRECT_CSR_TXFULL_BITS,false,deadline);
            if(ok)qmi_hw->direct_tx=QMI_DIRECT_TX_DWIDTH_BITS|(i?0u:0x9fu)|
                (i<2?QMI_DIRECT_TX_NOPUSH_BITS:0u);
        }
        for(unsigned i=0;i<4&&ok;i++){
            ok=wait_csr(QMI_DIRECT_CSR_RXEMPTY_BITS,false,deadline);
            if(ok){uint32_t w=qmi_hw->direct_rx;id[2*i]=(uint8_t)w;id[2*i+1]=(uint8_t)(w>>8);}
        }
        if(ok)ok=finish(t,csr,deadline);else fail(t,B05_TIMEOUT);
    }
    restore_interrupts(irq);return ok;
}
static bool probe(void *ctx,const cm_psram_profile *p,uint8_t id[8]){
    cm_qmi_target *t=(cm_qmi_target *)ctx;
    if(!t||t->mapped||clock_get_hz(clk_sys)!=p->sys_hz||
       (t->abort_requested&&*t->abort_requested))return false;
    t->sys_hz=p->sys_hz;
    /* Direct ID clock ceiling 30 MHz (<33 MHz); full 96 clock transaction.
     * The host profile retains the prior generic direct divisor; this
     * target-specific divisor is deliberate and reported as an estimate. */
    uint32_t div=(p->sys_hz+29999999u)/30000000u;
    uint32_t csr=QMI_DIRECT_CSR_EN_BITS|(div<<QMI_DIRECT_CSR_CLKDIV_LSB);
    cm_qmi_safe_idle(t);
    if(flash_devinfo_get_cs_size(1)!=FLASH_DEVINFO_SIZE_NONE)goto bad;
    if(!b05_begin(&t->iso,CM_QMI_ISO005B_ENABLE&&p->requested_hz==B05_MAPPED_HZ,
         inputs(t),time_us_32()))goto bad;
    while(t->iso.state==B05_DWELL){if(!b05_dwell(&t->iso,inputs(t),time_us_32()))goto bad;}
    pads_qspi_hw->voltage_select=PADS_QSPI_VOLTAGE_SELECT_VALUE_1V8;
    qmi_hw->direct_csr=csr;
    if(!wait_csr(QMI_DIRECT_CSR_BUSY_BITS,false,time_us_32()+20u))goto bad;
    for(unsigned i=0;i<6;i++){
        io_qspi_hw->io[i].ctrl=0;
        pads_qspi_hw->io[i]=PADS_QSPI_GPIO_QSPI_SCLK_IE_BITS|
            (PADS_QSPI_GPIO_QSPI_SCLK_DRIVE_VALUE_4MA<<PADS_QSPI_GPIO_QSPI_SCLK_DRIVE_LSB);
    }
    /* GPIO0 active high external select; default low is memory CE high.
     * Keep pad output disabled while switching function and inversion. */
    /* SDK gpio_set_function resets override fields. Set function, polarity
     * and disabled OE together; only then enable the physical output. */
    io_bank0_hw->io[ISO005B_GPIO_CS1].ctrl =
        (GPIO_FUNC_XIP_CS1<<IO_BANK0_GPIO0_CTRL_FUNCSEL_LSB) |
        (GPIO_OVERRIDE_INVERT<<IO_BANK0_GPIO0_CTRL_OUTOVER_LSB) |
        (GPIO_OVERRIDE_LOW<<IO_BANK0_GPIO0_CTRL_OEOVER_LSB);
    __dmb();
    gpio_set_oeover(ISO005B_GPIO_CS1,GPIO_OVERRIDE_NORMAL);
    __dmb();
    if(!b05_ready(&t->iso,inputs(t)))goto bad;
    gpio_put(ISO005_GPIO_REQUEST,1);__dmb();
    if(!command(t,csr,0x66)||!command(t,csr,0x99)||!identify(t,csr,id))goto bad;
    if(id[1]!=0x5du||(id[2]>>5)!=2u)goto bad;
    qmi_hw->direct_csr=0;
    qmi_hw->m[1].timing=
        (QMI_M1_TIMING_PAGEBREAK_VALUE_1024<<QMI_M1_TIMING_PAGEBREAK_LSB)|
        (1u<<QMI_M1_TIMING_SELECT_SETUP_LSB)|(3u<<QMI_M1_TIMING_SELECT_HOLD_LSB)|
        ((uint32_t)p->max_select<<QMI_M1_TIMING_MAX_SELECT_LSB)|
        ((uint32_t)p->min_deselect<<QMI_M1_TIMING_MIN_DESELECT_LSB)|p->memory_div;
    qmi_hw->m[1].rfmt=(QMI_M1_RFMT_PREFIX_LEN_VALUE_8<<QMI_M1_RFMT_PREFIX_LEN_LSB)|
        (QMI_M1_RFMT_ADDR_WIDTH_VALUE_Q<<QMI_M1_RFMT_ADDR_WIDTH_LSB)|
        (QMI_M1_RFMT_DUMMY_WIDTH_VALUE_Q<<QMI_M1_RFMT_DUMMY_WIDTH_LSB)|
        (QMI_M1_RFMT_DUMMY_LEN_VALUE_24<<QMI_M1_RFMT_DUMMY_LEN_LSB)|
        (QMI_M1_RFMT_DATA_WIDTH_VALUE_Q<<QMI_M1_RFMT_DATA_WIDTH_LSB);
    qmi_hw->m[1].rcmd=0xebu;
    qmi_hw->m[1].wfmt=(QMI_M1_WFMT_PREFIX_LEN_VALUE_8<<QMI_M1_WFMT_PREFIX_LEN_LSB)|
        (QMI_M1_WFMT_ADDR_WIDTH_VALUE_Q<<QMI_M1_WFMT_ADDR_WIDTH_LSB)|
        (QMI_M1_WFMT_DATA_WIDTH_VALUE_Q<<QMI_M1_WFMT_DATA_WIDTH_LSB);
    qmi_hw->m[1].wcmd=0x38u;
    xip_ctrl_hw->ctrl|=XIP_CTRL_WRITABLE_M1_BITS;__dmb();t->mapped=true;return true;
bad:
    return fail(t,B05_PROTOCOL);
}
static bool access_ok(cm_qmi_target *t,uint32_t off,uint32_t n){
    return t&&t->mapped&&cm_qmi_poll(t)&&n&&n<=FR_BLOCK&&off<=CM_PSRAM_BYTES&&n<=CM_PSRAM_BYTES-off&&
        clock_get_hz(clk_sys)==t->sys_hz;
}
static bool read_bytes(void *ctx,uint32_t off,uint8_t *out,uint32_t n){
    cm_qmi_target *t=(cm_qmi_target *)ctx;
    if(!out||!access_ok(t,off,n))return false;
    volatile const uint8_t *ram=(volatile const uint8_t *)(uintptr_t)(XIP_NOCACHE_NOALLOC_NOTRANSLATE_BASE+0x01000000u);
    for(uint32_t i=0;i<n;i++){
        uint32_t irq=save_and_disable_interrupts();bool ok=window_open(t);uint8_t v=0;
        if(ok){v=ram[off+i];__dsb();ok=window_done(t);}
        restore_interrupts(irq);if(!ok)return false;out[i]=v;
    }
    return true;
}
static bool write_bytes(void *ctx,uint32_t off,const uint8_t *in,uint32_t n){
    cm_qmi_target *t=(cm_qmi_target *)ctx;
    if(!in||!access_ok(t,off,n))return false;
    volatile uint8_t *ram=(volatile uint8_t *)(uintptr_t)(XIP_NOCACHE_NOALLOC_NOTRANSLATE_BASE+0x01000000u);
    for(uint32_t i=0;i<n;i++){
        uint32_t irq=save_and_disable_interrupts();bool ok=window_open(t);
        if(ok){ram[off+i]=in[i];__dsb();ok=window_done(t);}
        restore_interrupts(irq);if(!ok)return false;
    }
    return true;
}
#else
static bool probe(void *ctx,const cm_psram_profile *p,uint8_t id[8]){(void)ctx;(void)p;(void)id;return false;}
static bool read_bytes(void *ctx,uint32_t off,uint8_t *out,uint32_t n){(void)ctx;(void)off;(void)out;(void)n;return false;}
static bool write_bytes(void *ctx,uint32_t off,const uint8_t *in,uint32_t n){(void)ctx;(void)off;(void)in;(void)n;return false;}
#endif
cm_psram_io cm_qmi_io(cm_qmi_target *t){cm_psram_io io={t,probe,read_bytes,write_bytes,stop};return io;}
