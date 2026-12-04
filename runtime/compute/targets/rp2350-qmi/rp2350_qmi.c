#include "rp2350_qmi.h"
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/sync.h"
#include "hardware/structs/qmi.h"
#include "hardware/structs/pads_qspi.h"
#include "hardware/structs/io_qspi.h"
#include "hardware/structs/xip.h"
#include "hardware/regs/qmi.h"
#include "hardware/regs/xip.h"
#include "hardware/regs/addressmap.h"
/* ISO005 candidate. Gate and PG are digital observations only. The external
 * fixture must be fail-low and independently revoke before reset/debug loss.
 * Until hardware admission the separate build opt-in remains OFF. */
volatile cm_iso005_diag iso005_diag;
static uint32_t iso_seq;
static void isolate(cm_qmi_target *t){
    gpio_put(ISO005_GPIO_REQUEST,0);
    if(t&&!t->gpio_initialized){
        gpio_init(ISO005_GPIO_REQUEST);
        gpio_put(ISO005_GPIO_REQUEST,0);
        gpio_set_dir(ISO005_GPIO_REQUEST,GPIO_OUT);
        const uint pins[]={ISO005_GPIO_FIXTURE,ISO005_GPIO_PG,ISO005_GPIO_GATE};
        for(unsigned i=0;i<3;i++){gpio_init(pins[i]);gpio_pull_down(pins[i]);}
        t->gpio_initialized=true;
    }
    __dmb();
}
void cm_qmi_report_iso(const cm_qmi_target *t){
    iso005_diag.begin=++iso_seq;__dmb();
    iso005_diag.magic=0x49534f35u;iso005_diag.version=1;
    iso005_diag.state=(uint32_t)t->iso.state;iso005_diag.reason=(uint32_t)t->iso.reason;
    iso005_diag.request=t->iso.request;iso005_diag.fixture=gpio_get(ISO005_GPIO_FIXTURE);
    iso005_diag.pg=gpio_get(ISO005_GPIO_PG);iso005_diag.gate=gpio_get(ISO005_GPIO_GATE);
    iso005_diag.dwell_us=t->iso.dwell_us;iso005_diag.requests=t->iso.requests;
    iso005_diag.build_enable=CM_QMI_ISO005_ENABLE;
    __dmb();iso005_diag.end=++iso_seq;__dmb();iso005_diag.begin=iso_seq;
}
static bool sample(cm_qmi_target *t){
    bool ok=iso005_sample(&t->iso,gpio_get(ISO005_GPIO_FIXTURE),gpio_get(ISO005_GPIO_PG),
        gpio_get(ISO005_GPIO_GATE),t->abort_requested&&*t->abort_requested,time_us_32());
    if(!ok)gpio_put(ISO005_GPIO_REQUEST,0);
    return ok;
}
bool cm_qmi_poll(cm_qmi_target *t){
    if(!t||t->iso.state!=ISO005_ACTIVE)return false;
    if(sample(t))return true;
    cm_qmi_safe_idle(t);return false;
}
void cm_qmi_safe_idle(cm_qmi_target *t){
    isolate(t); /* disconnect before changing QMI registers/pads */
    if(t){t->mapped=false;if(t->iso.state!=ISO005_OFF)iso005_stop(&t->iso);}
    qmi_hw->direct_csr=0;
    xip_ctrl_hw->ctrl&=~XIP_CTRL_WRITABLE_M0_BITS;
    for(unsigned i=0;i<6;i++)pads_qspi_hw->io[i]=
        PADS_QSPI_GPIO_QSPI_SCLK_ISO_BITS|PADS_QSPI_GPIO_QSPI_SCLK_OD_BITS;
    __dmb();
}
static void stop(void *ctx){cm_qmi_target *t=(cm_qmi_target *)ctx;if(t)iso005_stop(&t->iso);cm_qmi_safe_idle(t);}
#if CM_QMI_EXPERIMENTAL
static bool before(uint32_t deadline){return (int32_t)(time_us_32()-deadline)<0;}
static bool wait_csr(uint32_t mask,bool set,uint32_t deadline){
    while(!!(qmi_hw->direct_csr&mask)!=set)if(!before(deadline))return false;
    return before(deadline);
}
static bool finish(uint32_t csr,uint32_t deadline){
    bool ok=wait_csr(QMI_DIRECT_CSR_TXEMPTY_BITS,true,deadline)&&
        wait_csr(QMI_DIRECT_CSR_BUSY_BITS,false,deadline);
    qmi_hw->direct_csr=csr;return ok;
}
static bool command(uint32_t csr,uint8_t cmd){
    uint32_t irq=save_and_disable_interrupts(),deadline=time_us_32()+6u;
    qmi_hw->direct_csr=csr|QMI_DIRECT_CSR_ASSERT_CS0N_BITS;
    qmi_hw->direct_tx=QMI_DIRECT_TX_NOPUSH_BITS|cmd;
    bool ok=finish(csr,deadline);restore_interrupts(irq);busy_wait_us_32(1);return ok;
}
static bool identify(uint32_t csr,uint8_t id[8]){
    uint32_t irq=save_and_disable_interrupts(),deadline=time_us_32()+6u;
    qmi_hw->direct_csr=csr|QMI_DIRECT_CSR_ASSERT_CS0N_BITS;
    bool ok=true;
    for(unsigned i=0;i<6&&ok;i++){
        ok=wait_csr(QMI_DIRECT_CSR_TXFULL_BITS,false,deadline);
        if(ok)qmi_hw->direct_tx=QMI_DIRECT_TX_DWIDTH_BITS|(i?0u:0x9fu)|
            (i<2?QMI_DIRECT_TX_NOPUSH_BITS:0u);
    }
    for(unsigned i=0;i<4&&ok;i++){
        ok=wait_csr(QMI_DIRECT_CSR_RXEMPTY_BITS,false,deadline);
        if(ok){uint32_t w=qmi_hw->direct_rx;id[2*i]=(uint8_t)w;id[2*i+1]=(uint8_t)(w>>8);}
    }
    if(ok)ok=finish(csr,deadline);else qmi_hw->direct_csr=csr;
    restore_interrupts(irq);busy_wait_us_32(1);return ok;
}
static bool probe(void *ctx,const cm_psram_profile *p,uint8_t id[8]){
    cm_qmi_target *t=(cm_qmi_target *)ctx;
    if(!t||t->mapped||clock_get_hz(clk_sys)!=p->sys_hz||
       (t->abort_requested&&*t->abort_requested))return false;
    t->sys_hz=p->sys_hz;
    uint32_t csr=QMI_DIRECT_CSR_EN_BITS|((uint32_t)p->direct_div<<QMI_DIRECT_CSR_CLKDIV_LSB);
    cm_qmi_safe_idle(t);
    if(!iso005_begin(&t->iso,CM_QMI_ISO005_ENABLE&&p->requested_hz==5000000u,
        gpio_get(ISO005_GPIO_FIXTURE),gpio_get(ISO005_GPIO_PG),gpio_get(ISO005_GPIO_GATE),time_us_32()))goto fail;
    while(t->iso.state==ISO005_DWELL){if(!sample(t))goto fail;tight_loop_contents();}
    pads_qspi_hw->voltage_select=PADS_QSPI_VOLTAGE_SELECT_VALUE_1V8;
    qmi_hw->direct_csr=csr;
    if(!wait_csr(QMI_DIRECT_CSR_BUSY_BITS,false,time_us_32()+20u)){t->timeouts++;goto fail;}
    for(unsigned i=0;i<6;i++){
        io_qspi_hw->io[i].ctrl=0;
        pads_qspi_hw->io[i]=PADS_QSPI_GPIO_QSPI_SCLK_IE_BITS|
            (PADS_QSPI_GPIO_QSPI_SCLK_DRIVE_VALUE_4MA<<PADS_QSPI_GPIO_QSPI_SCLK_DRIVE_LSB);
    }
    if(!sample(t)||!iso005_request(&t->iso,time_us_32()))goto fail;
    gpio_put(ISO005_GPIO_REQUEST,1);__dmb();
    while(t->iso.state==ISO005_WAIT_GATE){if(!sample(t))goto fail;tight_loop_contents();}
    busy_wait_us_32(1);
    if(!sample(t))goto fail;
    if(!command(csr,0x66)||!command(csr,0x99)||!identify(csr,id)){t->timeouts++;goto fail;}
    if(!sample(t)||id[1]!=0x5du||(id[2]>>5)!=2u)goto fail;
    qmi_hw->direct_csr=0;
    qmi_hw->m[0].timing=
        (QMI_M0_TIMING_PAGEBREAK_VALUE_1024<<QMI_M0_TIMING_PAGEBREAK_LSB)|
        (1u<<QMI_M0_TIMING_SELECT_SETUP_LSB)|(3u<<QMI_M0_TIMING_SELECT_HOLD_LSB)|
        ((uint32_t)p->max_select<<QMI_M0_TIMING_MAX_SELECT_LSB)|
        ((uint32_t)p->min_deselect<<QMI_M0_TIMING_MIN_DESELECT_LSB)|p->memory_div;
    /* COOLDOWN=0; no cache/burst merging. SPI prefix, quad address/data. */
    qmi_hw->m[0].rfmt=(QMI_M0_RFMT_PREFIX_LEN_VALUE_8<<QMI_M0_RFMT_PREFIX_LEN_LSB)|
        (QMI_M0_RFMT_ADDR_WIDTH_VALUE_Q<<QMI_M0_RFMT_ADDR_WIDTH_LSB)|
        (QMI_M0_RFMT_DUMMY_WIDTH_VALUE_Q<<QMI_M0_RFMT_DUMMY_WIDTH_LSB)|
        (QMI_M0_RFMT_DUMMY_LEN_VALUE_24<<QMI_M0_RFMT_DUMMY_LEN_LSB)|
        (QMI_M0_RFMT_DATA_WIDTH_VALUE_Q<<QMI_M0_RFMT_DATA_WIDTH_LSB);
    qmi_hw->m[0].rcmd=0xebu;
    qmi_hw->m[0].wfmt=(QMI_M0_WFMT_PREFIX_LEN_VALUE_8<<QMI_M0_WFMT_PREFIX_LEN_LSB)|
        (QMI_M0_WFMT_ADDR_WIDTH_VALUE_Q<<QMI_M0_WFMT_ADDR_WIDTH_LSB)|
        (QMI_M0_WFMT_DATA_WIDTH_VALUE_Q<<QMI_M0_WFMT_DATA_WIDTH_LSB);
    qmi_hw->m[0].wcmd=0x38u;
    xip_ctrl_hw->ctrl|=XIP_CTRL_WRITABLE_M0_BITS;__dmb();t->mapped=true;return true;
fail:
    if(t->iso.state!=ISO005_FAULT)iso005_fail(&t->iso,ISO005_PROTOCOL);
    cm_qmi_safe_idle(t);return false;
}
static bool access_ok(cm_qmi_target *t,uint32_t off,uint32_t n){
    return t&&t->mapped&&cm_qmi_poll(t)&&n&&n<=FR_BLOCK&&off<=CM_PSRAM_BYTES&&n<=CM_PSRAM_BYTES-off&&
        clock_get_hz(clk_sys)==t->sys_hz;
}
static bool cancelled(cm_qmi_target *t,uint32_t deadline){
    if(t->abort_requested&&*t->abort_requested){t->aborts++;return true;}
    if(!before(deadline)){t->timeouts++;return true;}
    return !cm_qmi_poll(t);
}
static bool read_bytes(void *ctx,uint32_t off,uint8_t *out,uint32_t n){
    cm_qmi_target *t=(cm_qmi_target *)ctx;
    if(!out||!access_ok(t,off,n))return false;
    volatile const uint8_t *ram=(volatile const uint8_t *)(uintptr_t)XIP_NOCACHE_NOALLOC_NOTRANSLATE_BASE;
    uint32_t deadline=time_us_32()+10000u;
    for(uint32_t i=0;i<n;i++){
        if(cancelled(t,deadline)){cm_qmi_safe_idle(t);return false;}
        out[i]=ram[off+i];
    }
    return true;
}
static bool write_bytes(void *ctx,uint32_t off,const uint8_t *in,uint32_t n){
    cm_qmi_target *t=(cm_qmi_target *)ctx;
    if(!in||!access_ok(t,off,n))return false;
    volatile uint8_t *ram=(volatile uint8_t *)(uintptr_t)XIP_NOCACHE_NOALLOC_NOTRANSLATE_BASE;
    uint32_t deadline=time_us_32()+10000u;
    for(uint32_t i=0;i<n;i++){
        if(cancelled(t,deadline)){cm_qmi_safe_idle(t);return false;}
        ram[off+i]=in[i];
    }
    __dmb();return true;
}
#else
static bool probe(void *ctx,const cm_psram_profile *p,uint8_t id[8]){(void)ctx;(void)p;(void)id;return false;}
static bool read_bytes(void *ctx,uint32_t off,uint8_t *out,uint32_t n){(void)ctx;(void)off;(void)out;(void)n;return false;}
static bool write_bytes(void *ctx,uint32_t off,const uint8_t *in,uint32_t n){(void)ctx;(void)off;(void)in;(void)n;return false;}
#endif
cm_psram_io cm_qmi_io(cm_qmi_target *t){cm_psram_io io={t,probe,read_bytes,write_bytes,stop};return io;}
