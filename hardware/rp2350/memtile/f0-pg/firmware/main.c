#include "pico/stdlib.h"
#include "hardware/adc.h"
#include "hardware/structs/io_qspi.h"
#include "hardware/structs/pads_qspi.h"
#include "hardware/regs/io_qspi.h"
#include "hardware/regs/pads_qspi.h"
#include "rail.h"
#include <stdio.h>
#define ENABLE_PIN 2u
#define SENSE_PIN 26u
static pg_machine p;
static void drive(void) {
#if PG_EXPERIMENTAL
    gpio_put(ENABLE_PIN,pg_enable(&p));
#else
    gpio_put(ENABLE_PIN,0);
#endif
}
#if PG_EXPERIMENTAL
/* Do not enable QMI or touch mapped memory. Register readback only confirms
 * requested configuration, never pad voltages or safety with supply off. */
static bool prepare_pads(void) {
    const uint32_t ctrl=IO_QSPI_GPIO_QSPI_SCLK_CTRL_FUNCSEL_VALUE_NULL |
        (IO_QSPI_GPIO_QSPI_SCLK_CTRL_OEOVER_VALUE_DISABLE << IO_QSPI_GPIO_QSPI_SCLK_CTRL_OEOVER_LSB);
    const uint32_t mask=IO_QSPI_GPIO_QSPI_SCLK_CTRL_FUNCSEL_BITS |
        IO_QSPI_GPIO_QSPI_SCLK_CTRL_OEOVER_BITS;
    const uint32_t quiet=PADS_QSPI_GPIO_QSPI_SCLK_ISO_BITS | PADS_QSPI_GPIO_QSPI_SCLK_OD_BITS;
    const uint32_t check=quiet|PADS_QSPI_GPIO_QSPI_SCLK_IE_BITS |
        PADS_QSPI_GPIO_QSPI_SCLK_PUE_BITS|PADS_QSPI_GPIO_QSPI_SCLK_PDE_BITS;
    for(unsigned i=0;i<6;i++) io_qspi_hw->io[i].ctrl=ctrl;
    for(unsigned i=0;i<6;i++) pads_qspi_hw->io[i]=quiet;
    pads_qspi_hw->voltage_select=1u;
    for(unsigned i=0;i<6;i++) {
        if((io_qspi_hw->io[i].ctrl&mask)!=ctrl ||
           (pads_qspi_hw->io[i]&check)!=quiet) return false;
    }
    return (pads_qspi_hw->voltage_select&1u)!=0;
}
#endif
static void status(void) {
    printf("F0-PG state=%u result=%u adc=%u min=%u max=%u dwell=%u discharge_fail=%u\n",
           (unsigned)p.state,(unsigned)p.result,(unsigned)p.last_adc,(unsigned)p.minimum,
           (unsigned)p.maximum,(unsigned)p.saw_stable,(unsigned)p.discharge_failed);
}
int main(void) {
    /* The physical link is normally open; external fixture is required
     * before any experiment. Never use this binary on MT-A0. */
    gpio_init(ENABLE_PIN);gpio_put(ENABLE_PIN,0);gpio_set_dir(ENABLE_PIN,GPIO_OUT);
    adc_init();adc_gpio_init(SENSE_PIN);adc_select_input(0);
    pg_init(&p);
    stdio_init_all();
    printf("MT-B0 F0-PG DRAFT/HOLD experimental=%d; no QMI commands\n",PG_EXPERIMENTAL);
    char line[32];size_t n=0;bool overflow=false;
    pg_state previous=p.state;
    while(true) {
        uint16_t sample=adc_read();
        uint32_t now=time_us_32();
        pg_step(&p,now,sample);drive();
        if(p.state==PG_LOCKED && previous!=PG_LOCKED) status();
        previous=p.state;
        int ch=getchar_timeout_us(50);
        if(ch<0) continue;
        if(ch=='\r'||ch=='\n') {
            if(n==0&&!overflow) continue;
            pg_command cmd=overflow?PG_INVALID:pg_parse(line,n);
            n=0;overflow=false;
            if(cmd==PG_STOP) {pg_stop(&p,time_us_32(),PG_ABORT);drive();continue;}
            /* Never print or perform blocking console output while enable
             * requested or while discharging; ignore unrelated input. */
            if(pg_enable(&p)||p.state==PG_DISCHARGE) continue;
            if(cmd==PG_STATUS) {status();continue;}
#if PG_EXPERIMENTAL
            if(cmd==PG_PULSE && p.state==PG_IDLE) {
                uint16_t off=adc_read();
                if(off>PG_OFF_MAX) {pg_begin(&p,time_us_32(),off);drive();continue;}
                if(!prepare_pads()) {pg_stop(&p,time_us_32(),PG_PREP_FAIL);drive();continue;}
                off=adc_read();
                pg_begin(&p,time_us_32(),off);drive();continue;
            }
#endif
            puts("REFUSED");
        } else if(!overflow&&n<sizeof line) line[n++]=(char)ch;
        else overflow=true;
    }
}
