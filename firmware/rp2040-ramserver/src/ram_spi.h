#ifndef RAM_SPI_H
#define RAM_SPI_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "hardware/pio.h"
#define RAM_DEVICE_BYTES (8u * 1024u * 1024u)
#define RAM_PAGE_BYTES 1024u
#define RAM_DIAG_BURST 7u
#define RAM_SPI_MAX_FRAME 11u
typedef struct {
    PIO pio;
    uint sm, offset, tx_dma, rx_dma;
    uint dq0, dq1, clk, ce[2];
    bool failed;
} ram_bus_t;
// Must be called only on verified A0 wiring and voltage. Single caller per bus.
bool ram_bus_init(ram_bus_t *bus, unsigned channel);
bool ram_reset_and_identify(ram_bus_t *bus, unsigned device, uint8_t id[3]);
bool ram_read(ram_bus_t *bus, unsigned device, uint32_t offset, uint8_t *out, size_t bytes);
bool ram_write(ram_bus_t *bus, unsigned device, uint32_t offset, const uint8_t *in, size_t bytes);
#endif
