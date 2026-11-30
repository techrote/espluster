#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/regs/addressmap.h"
#include "hardware/regs/pads_bank0.h"
#include "ram_spi.h"

#if RAMSERVER_ENABLE_DESTRUCTIVE_DIAG
static void pattern(uint8_t *buf, unsigned bank, unsigned region) {
    for (unsigned i = 0; i < 12; i++) buf[i] = (uint8_t)(17 + 43 * bank + 19 * region + 7 * i);
}
static bool diagnostic(void) {
    // Do not change QSPI pad thresholds while executing from XIP.
    // Boot2/ROM/flash qualification is a separate prerequisite.
    *(volatile uint32_t *)(PADS_BANK0_BASE + PADS_BANK0_VOLTAGE_SELECT_OFFSET) =
        PADS_BANK0_VOLTAGE_SELECT_VALUE_1V8;
    // Wait with CE held by the board pull-ups; require a real cold start.
    sleep_us(200);
    ram_bus_t buses[2];
    if (!ram_bus_init(&buses[0], 0) || !ram_bus_init(&buses[1], 1)) return false;
    uint8_t id[3];
    for (unsigned b = 0; b < 4; b++) {
        memset(id, 0, sizeof id);
        bool good = ram_reset_and_identify(&buses[b / 2], b % 2, id);
        printf("bank=%u id=%02x %02x %02x status=%s\n", b, id[0], id[1], id[2], good ? "match" : "HOLD");
        if (!good) return false;
    }
    const uint32_t offsets[] = {0, 1020, RAM_DEVICE_BYTES - 12};
    uint8_t expected[12], observed[12];
    // Write all four devices before reading any, to expose select/address alias.
    for (unsigned b = 0; b < 4; b++) for (unsigned r = 0; r < 3; r++) {
        pattern(expected, b, r);
        if (!ram_write(&buses[b / 2], b % 2, offsets[r], expected, sizeof expected)) return false;
    }
    for (unsigned b = 0; b < 4; b++) for (unsigned r = 0; r < 3; r++) {
        pattern(expected, b, r);
        if (!ram_read(&buses[b / 2], b % 2, offsets[r], observed, sizeof observed)) return false;
        if (memcmp(expected, observed, sizeof expected)) {
            printf("mismatch bank=%u offset=%lu\n", b, (unsigned long)offsets[r]);
            return false;
        }
    }
    printf("diagnostic spot-check complete: 4 x 3 x 12 B; NOT capacity, QPI, concurrent or electrical qualification\n");
    return true;
}
#endif
int main(void) {
    stdio_init_all();
    sleep_ms(1500);
#if RAMSERVER_ENABLE_DESTRUCTIVE_DIAG
    printf("A0 1.8 V DESTRUCTIVE diagnostic. Verify rails, CE/CLK reset defaults, exact chip, flash and scope; disconnect clients. Cold power cycle, then type T.\n");
    for (;;) { if (getchar_timeout_us(100000) == 'T') break; }
    printf("diagnostic result=%s; remove power before any retry\n", diagnostic() ? "SPOT_CHECK_ONLY" : "HOLD");
#else
    printf("A0 safe idle: no user GPIO driven by application; destructive diagnostic disabled.\n");
#endif
    for (;;) sleep_ms(1000);
}
