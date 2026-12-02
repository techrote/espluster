#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/sync.h"
#include "hardware/structs/qmi.h"
#include "hardware/structs/pads_qspi.h"
#include "hardware/structs/io_qspi.h"
#include "hardware/structs/xip.h"
#include "hardware/regs/qmi.h"
#include "hardware/regs/xip.h"
#include "diag.h"
#include <stdio.h>
#include <stdbool.h>
#define ENABLE_PIN 2u
#define ARM_PIN 3u
#define NWORDS (0x800000u/4u)
static bool ready, locked;
static void isolate(void) {
    gpio_put(ENABLE_PIN,0);
    ready=false;
}
#if MEMTILE_EXPERIMENTAL
/* SRAM-only ELF. Direct mode is not protected by MAX_SELECT; timing, rail and
 * scope qualification required. Never halt/step when coupled. */
static bool before(uint32_t deadline) {
    return (int32_t)(time_us_32()-deadline)<0;
}
static bool wait_csr(uint32_t mask, bool set, uint32_t deadline) {
    while (!!(qmi_hw->direct_csr & mask) != set) {
        if (!before(deadline)) return false;
    }
    return before(deadline);
}
static bool finish(uint32_t csr, uint32_t deadline) {
    bool ok=wait_csr(QMI_DIRECT_CSR_TXEMPTY_BITS,true,deadline) &&
            wait_csr(QMI_DIRECT_CSR_BUSY_BITS,false,deadline);
    if(!ok) isolate();
    qmi_hw->direct_csr=csr;
    return ok;
}
static bool reset_command(uint32_t csr, uint8_t cmd) {
    uint32_t irq=save_and_disable_interrupts();
    uint32_t deadline=time_us_32()+6u;
    qmi_hw->direct_csr=csr|QMI_DIRECT_CSR_ASSERT_CS0N_BITS;
    qmi_hw->direct_tx=QMI_DIRECT_TX_NOPUSH_BITS|cmd;
    bool ok=finish(csr,deadline);
    restore_interrupts(irq);
    busy_wait_us_32(1);
    return ok;
}
static bool id_read(uint32_t csr, uint16_t eid[4]) {
    /* command 9f, 24 address bits, eight ID bytes, low byte first in each
     * 16-bit FIFO entry; no RX pushes for command/address. */
    uint32_t irq=save_and_disable_interrupts(), deadline=time_us_32()+6u;
    qmi_hw->direct_csr=csr|QMI_DIRECT_CSR_ASSERT_CS0N_BITS;
    bool ok=true;
    for(unsigned i=0;i<6 && ok;i++) {
        ok=wait_csr(QMI_DIRECT_CSR_TXFULL_BITS,false,deadline);
        if(ok) qmi_hw->direct_tx=QMI_DIRECT_TX_DWIDTH_BITS|(i==0?0x9fu:0u)|(i<2?QMI_DIRECT_TX_NOPUSH_BITS:0);
    }
    /* Drain as soon as available: no RX FIFO stall. */
    for(unsigned i=0;i<4 && ok;i++) {
        ok=wait_csr(QMI_DIRECT_CSR_RXEMPTY_BITS,false,deadline);
        if(ok) eid[i]=(uint16_t)qmi_hw->direct_rx;
    }
    if(ok) ok=finish(csr,deadline);
    else { isolate(); qmi_hw->direct_csr=csr; }
    restore_interrupts(irq);
    busy_wait_us_32(1);
    return ok;
}
static bool init_mem(void) {
    if (locked || ready || !gpio_get(ARM_PIN)) return false;
    locked=true;
    uint32_t sys=clock_get_hz(clk_sys);
    if(sys<120000000u || sys>150000000u) return false;
    uint32_t div=(sys+24999999u)/25000000u;
    uint32_t csr=QMI_DIRECT_CSR_EN_BITS|(div<<QMI_DIRECT_CSR_CLKDIV_LSB);
    qmi_hw->direct_csr=0;
    pads_qspi_hw->voltage_select=1;
    for(unsigned i=0;i<6;i++) {
        io_qspi_hw->io[i].ctrl=0; /* XIP function */
        pads_qspi_hw->io[i]=0x50u; /* IE, nominal 4mA, no pulls, deisolated */
    }
    qmi_hw->direct_csr=csr;
    busy_wait_us_32(1000);
    if(!gpio_get(ARM_PIN)) goto fail;
    gpio_put(ENABLE_PIN,1);
    busy_wait_us_32(10);
    if(!reset_command(csr,0x66) || !reset_command(csr,0x99)) goto fail;
    uint16_t eid[4]={0};
    if(!id_read(csr,eid)) goto fail;
    printf("EID %04x %04x %04x %04x\n",(unsigned)eid[0],(unsigned)eid[1],(unsigned)eid[2],(unsigned)eid[3]);
    if((eid[0]>>8)!=0x5du || ((eid[1]&0xffu)>>5)!=2u) goto fail;
    qmi_hw->direct_csr=0;
    /* Retain SPI mode: serial prefix, quad address/dummy/data. No QPI toggle. */
    qmi_hw->m[0].timing=(2u<<QMI_M0_TIMING_PAGEBREAK_LSB)|
        (1u<<QMI_M0_TIMING_SELECT_SETUP_LSB)|(3u<<QMI_M0_TIMING_SELECT_HOLD_LSB)|
        (4u<<QMI_M0_TIMING_MAX_SELECT_LSB)|(8u<<QMI_M0_TIMING_MIN_DESELECT_LSB)|div;
    qmi_hw->m[0].rfmt=(1u<<QMI_M0_RFMT_PREFIX_LEN_LSB)|(2u<<QMI_M0_RFMT_ADDR_WIDTH_LSB)|
        (2u<<QMI_M0_RFMT_DUMMY_WIDTH_LSB)|(6u<<QMI_M0_RFMT_DUMMY_LEN_LSB)|(2u<<QMI_M0_RFMT_DATA_WIDTH_LSB);
    qmi_hw->m[0].rcmd=0xebu;
    qmi_hw->m[0].wfmt=(1u<<QMI_M0_WFMT_PREFIX_LEN_LSB)|(2u<<QMI_M0_WFMT_ADDR_WIDTH_LSB)|
        (2u<<QMI_M0_WFMT_DATA_WIDTH_LSB);
    qmi_hw->m[0].wcmd=0x38u;
    xip_ctrl_hw->ctrl |= XIP_CTRL_WRITABLE_M0_BITS;
    ready=true;
    printf("INIT candidate sys=%lu div=%lu\n",(unsigned long)sys,(unsigned long)div);
    return true;
fail:
    isolate(); qmi_hw->direct_csr=0; return false;
}
static bool verify_all(void) {
    if(!ready || !gpio_get(ARM_PIN) || !mt_span_valid(0,0x800000u)) return false;
    /* Secure no-cache/no-allocate/untranslated window. Verify physical alias
     * and security/translation policy before use; no cache or DMA claims. */
    volatile uint32_t *m=(volatile uint32_t *)0x1c000000u;
    uint64_t start=time_us_64();
    for(unsigned pass=0;pass<2;pass++) {
        for(uint32_t i=0;i<NWORDS;i++) {
            if((i&255u)==0 && !gpio_get(ARM_PIN)) goto fail;
            m[i]=mt_pattern(i,pass);
        }
        __dmb();
        for(uint32_t i=0;i<NWORDS;i++) {
            if((i&255u)==0 && !gpio_get(ARM_PIN)) goto fail;
            uint32_t expected=mt_pattern(i,pass),got=m[i];
            if(got!=expected) {
                printf("MISMATCH pass=%u offset=%08lx got=%08lx expected=%08lx\n",pass,(unsigned long)(i*4u),(unsigned long)got,(unsigned long)expected);
                goto fail;
            }
        }
    }
    isolate();
    printf("PATTERN_OK bytes=33554432 elapsed_us=%llu (not physical gate by itself)\n",(unsigned long long)(time_us_64()-start));
    return true;
fail:
    isolate(); return false;
}
#endif
int main(void) {
    gpio_init(ENABLE_PIN); gpio_put(ENABLE_PIN,0); gpio_set_dir(ENABLE_PIN,GPIO_OUT);
    gpio_init(ARM_PIN); gpio_set_dir(ARM_PIN,GPIO_IN); gpio_pull_down(ARM_PIN);
    stdio_init_all();
    printf("MEMTILE MT-A0 DRAFT/HOLD experimental=%d; STATUS, STOP\n",MEMTILE_EXPERIMENTAL);
    char line[32]; size_t n=0; bool overflow=false;
    while(true) {
        int ch=getchar_timeout_us(10000);
        if(ready && !gpio_get(ARM_PIN)) { isolate(); puts("ARM_LOST; cold cycle required"); }
        if(ch<0) continue;
        if(ch=='\r' || ch=='\n') {
            if(n==0 && !overflow) continue;
            enum mt_command cmd=overflow?MT_INVALID:mt_parse(line,n);
            n=0; overflow=false;
            if(cmd==MT_STATUS) printf("STATUS ready=%d locked=%d arm=%d\n",ready,locked,gpio_get(ARM_PIN));
            else if(cmd==MT_STOP) { isolate(); locked=true; puts("ISOLATED"); }
#if MEMTILE_EXPERIMENTAL
            else if(cmd==MT_INIT) { if(init_mem()) puts("INIT_OK candidate"); else { isolate(); locked=true; puts("INIT_REFUSED_OR_FAIL"); } }
            else if(cmd==MT_VERIFY) { if(verify_all()) puts("VERIFY_COMPLETE; isolated"); else { isolate(); locked=true; puts("VERIFY_REFUSED_OR_FAIL"); } }
#endif
            else puts("REFUSED");
        } else if(n<sizeof line && !overflow) line[n++]=(char)ch;
        else overflow=true;
    }
}
