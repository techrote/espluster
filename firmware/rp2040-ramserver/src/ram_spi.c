#include "ram_spi.h"
#include "ram_spi.pio.h"
#include <string.h>
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "pico/stdlib.h"

static void safe_pins(ram_bus_t *b) {
    // Set SIO latches before mux changes; CS rises before CLK is reassigned.
    for (unsigned i = 0; i < 2; i++) {
        gpio_put(b->ce[i], 1);
        gpio_set_function(b->ce[i], GPIO_FUNC_SIO);
        gpio_set_dir(b->ce[i], GPIO_OUT);
    }
    gpio_put(b->clk, 0);
    gpio_set_function(b->clk, GPIO_FUNC_SIO);
    gpio_set_dir(b->clk, GPIO_OUT);
    gpio_put(b->dq0, 0);
    gpio_set_function(b->dq0, GPIO_FUNC_SIO);
    gpio_set_dir(b->dq0, GPIO_OUT);
    gpio_set_function(b->dq1, GPIO_FUNC_SIO);
    gpio_set_dir(b->dq1, GPIO_IN);
#if RAMSERVER_TRANSLATED_B0
    // B0 AXC group 1 = DQ0/DQ2, group 2 = DQ1/DQ3.
    // SPI x1 has a fixed direction for each group. CE remains inactive.
    gpio_put(b->dq0 + 2, 0);
    gpio_set_function(b->dq0 + 2, GPIO_FUNC_SIO);
    gpio_set_dir(b->dq0 + 2, GPIO_OUT);
    gpio_set_function(b->dq0 + 3, GPIO_FUNC_SIO);
    gpio_set_dir(b->dq0 + 3, GPIO_IN);
    gpio_put(b->dq0 + 5, 1);
    gpio_set_function(b->dq0 + 5, GPIO_FUNC_SIO);
    gpio_set_dir(b->dq0 + 5, GPIO_OUT);
    gpio_put(b->dq0 + 6, 0);
    gpio_set_function(b->dq0 + 6, GPIO_FUNC_SIO);
    gpio_set_dir(b->dq0 + 6, GPIO_OUT);
#endif
}

bool ram_bus_init(ram_bus_t *b, unsigned channel) {
    if (!b || channel > 1 || clock_get_hz(clk_sys) != 125000000u) return false;
    *b = (ram_bus_t){.pio = channel ? pio1 : pio0,
#if RAMSERVER_TRANSLATED_B0
        .dq0 = channel ? 21u : 0u
#else
        .dq0 = channel ? 20u : 0u
#endif
    };
    b->dq1 = b->dq0 + 1; b->clk = b->dq0 + 4;
#if RAMSERVER_TRANSLATED_B0
    b->ce[0] = b->dq0 + 7; b->ce[1] = b->dq0 + 8;
#else
    b->ce[0] = b->dq0 + 5; b->ce[1] = b->dq0 + 6;
#endif
    // Do not gpio_init CE (would briefly clear output latch); reset defaults
    // require external pullups. Set high before making output.
    safe_pins(b);
#if !RAMSERVER_TRANSLATED_B0
    for (unsigned i = 2; i <= 3; i++) {
        gpio_init(b->dq0 + i);
        gpio_pull_down(b->dq0 + i);
    }
#endif
    if (!pio_can_add_program(b->pio, &ram_spi_program)) return false;
    int sm = pio_claim_unused_sm(b->pio, false);
    if (sm < 0) return false;
    int tx = dma_claim_unused_channel(false);
    if (tx < 0) { pio_sm_unclaim(b->pio, (uint)sm); return false; }
    int rx = dma_claim_unused_channel(false);
    if (rx < 0) {
        dma_channel_unclaim((uint)tx);
        pio_sm_unclaim(b->pio, (uint)sm);
        return false;
    }
    b->sm = (uint)sm; b->tx_dma = (uint)tx; b->rx_dma = (uint)rx;
    b->offset = pio_add_program(b->pio, &ram_spi_program);
    return true;
}

static bool timed_out(uint64_t deadline) { return time_us_64() >= deadline; }

static bool frame(ram_bus_t *b, unsigned device, const uint8_t *tx, uint8_t *rx, size_t n) {
    if (!b || b->failed || device > 1 || !tx || !rx || n == 0 || n > RAM_SPI_MAX_FRAME) return false;
    if (clock_get_hz(clk_sys) != 125000000u) return false;
    uint32_t tw[3] = {0}, rw[3] = {0};
    // Append an unused sentinel at exact word boundaries: no dependency on
    // implementation-specific autopull timing at the last transmitted bit.
    const size_t tx_words = n / 4 + 1, rx_words = n / 4 + 1;
    for (size_t i = 0; i < n; i++) tw[i / 4] |= (uint32_t)tx[i] << (24 - 8 * (i % 4));
    const uint cs = b->ce[device];
    const uint32_t pins = (1u << cs) | (1u << b->clk) | (1u << b->dq0);
    pio_sm_set_enabled(b->pio, b->sm, false);
    safe_pins(b);
    pio_interrupt_clear(b->pio, 0);
    pio_sm_config cfg = ram_spi_program_get_default_config(b->offset);
    sm_config_set_out_pins(&cfg, b->dq0, 1);
    sm_config_set_in_pins(&cfg, b->dq1);
    sm_config_set_set_pins(&cfg, cs, 1);
    sm_config_set_sideset_pins(&cfg, b->clk);
    sm_config_set_out_shift(&cfg, false, true, 32);
    sm_config_set_in_shift(&cfg, false, true, 32);
    sm_config_set_fifo_join(&cfg, PIO_FIFO_JOIN_NONE);
    sm_config_set_clkdiv(&cfg, 2.0f);
    pio_sm_init(b->pio, b->sm, b->offset, &cfg);
    pio_sm_set_pins_with_mask(b->pio, b->sm, 1u << cs, pins);
    pio_sm_set_consecutive_pindirs(b->pio, b->sm, b->dq0, 1, true);
    pio_sm_set_consecutive_pindirs(b->pio, b->sm, b->dq1, 1, false);
    pio_sm_set_consecutive_pindirs(b->pio, b->sm, b->clk, 1, true);
    pio_sm_set_consecutive_pindirs(b->pio, b->sm, cs, 1, true);
    pio_gpio_init(b->pio, b->dq0);
    pio_gpio_init(b->pio, b->dq1);
    pio_gpio_init(b->pio, b->clk);
    pio_gpio_init(b->pio, cs);
    // PIO output enables and latches are configured before mux transfer.
    pio_sm_put(b->pio, b->sm, (uint32_t)(n * 8 - 1));
    dma_channel_config dc = dma_channel_get_default_config(b->rx_dma);
    channel_config_set_transfer_data_size(&dc, DMA_SIZE_32);
    channel_config_set_read_increment(&dc, false);
    channel_config_set_write_increment(&dc, true);
    channel_config_set_dreq(&dc, pio_get_dreq(b->pio, b->sm, false));
    dma_channel_configure(b->rx_dma, &dc, rw, &b->pio->rxf[b->sm], (uint32_t)rx_words, true);
    dc = dma_channel_get_default_config(b->tx_dma);
    channel_config_set_transfer_data_size(&dc, DMA_SIZE_32);
    channel_config_set_read_increment(&dc, true);
    channel_config_set_write_increment(&dc, false);
    channel_config_set_dreq(&dc, pio_get_dreq(b->pio, b->sm, true));
    dma_channel_configure(b->tx_dma, &dc, &b->pio->txf[b->sm], tw, (uint32_t)tx_words, true);
    uint64_t deadline = time_us_64() + 1000;
    while (dma_channel_is_busy(b->tx_dma)) {
        if (timed_out(deadline)) goto fail;
        tight_loop_contents();
    }
    if (pio_sm_get_tx_fifo_level(b->pio, b->sm) != tx_words + 1) goto fail;
    // Every CE-low operation is now bounded by the PIO program and FIFO capacity,
    // not by a CPU interrupt or DMA request. Max 11 B = 5.632 us plus set overhead.
    pio_sm_set_enabled(b->pio, b->sm, true);
    deadline = time_us_64() + 1000;
    while (!pio_interrupt_get(b->pio, 0) || dma_channel_is_busy(b->rx_dma)) {
        if (timed_out(deadline)) goto fail;
        tight_loop_contents();
    }
    pio_sm_set_enabled(b->pio, b->sm, false);
    safe_pins(b);
    pio_interrupt_clear(b->pio, 0);
    for (size_t i = 0; i < n; i++) {
        const size_t full = n / 4;
        unsigned shift = i / 4 < full ? (unsigned)(24 - 8 * (i % 4)) :
            (unsigned)(8 * (n % 4 - 1 - i % 4));
        rx[i] = (uint8_t)(rw[i / 4] >> shift);
    }
    sleep_us(1);
    return true;
fail:
    pio_sm_set_enabled(b->pio, b->sm, false);
    safe_pins(b);
    dma_channel_abort(b->tx_dma);
    dma_channel_abort(b->rx_dma);
    pio_sm_clear_fifos(b->pio, b->sm);
    pio_interrupt_clear(b->pio, 0);
    b->failed = true;
    // Fault latch: do not retry after a possibly overlong CE pulse.
    return false;
}

bool ram_reset_and_identify(ram_bus_t *b, unsigned device, uint8_t id[3]) {
    if (!id) return false;
    uint8_t tx[7] = {0x66}, rx[7] = {0};
    if (!frame(b, device, tx, rx, 1)) return false;
    tx[0] = 0x99;
    if (!frame(b, device, tx, rx, 1)) return false;
    sleep_us(150);
    tx[0] = 0x9f;
    if (!frame(b, device, tx, rx, sizeof tx)) return false;
    memcpy(id, rx + 4, 3);
    // Candidate vendor/density identifiers; do not write unless all match.
    if (id[0] != 0x0d || id[1] != 0x5d || (id[2] >> 5) != 2u) {
        b->failed = true;
        return false;
    }
    return true;
}

static size_t chunk(uint32_t off, size_t remaining) {
    size_t page = RAM_PAGE_BYTES - (off % RAM_PAGE_BYTES);
    size_t n = remaining < RAM_DIAG_BURST ? remaining : RAM_DIAG_BURST;
    return n < page ? n : page;
}
static bool range(uint32_t off, size_t bytes) {
    return off <= RAM_DEVICE_BYTES && bytes <= (size_t)(RAM_DEVICE_BYTES - off);
}
static void header(uint8_t *tx, uint8_t op, uint32_t off) {
    tx[0] = op; tx[1] = (uint8_t)(off >> 16); tx[2] = (uint8_t)(off >> 8); tx[3] = (uint8_t)off;
}
bool ram_read(ram_bus_t *b, unsigned dev, uint32_t off, uint8_t *out, size_t bytes) {
    if (!b || b->failed || dev > 1 || (!out && bytes) || !range(off, bytes)) return false;
    while (bytes) {
        size_t n = chunk(off, bytes);
        uint8_t tx[RAM_SPI_MAX_FRAME] = {0}, rx[RAM_SPI_MAX_FRAME] = {0};
        header(tx, 0x03, off);
        if (!frame(b, dev, tx, rx, n + 4)) return false;
        memcpy(out, rx + 4, n);
        off += (uint32_t)n; out += n; bytes -= n;
    }
    return true;
}
bool ram_write(ram_bus_t *b, unsigned dev, uint32_t off, const uint8_t *in, size_t bytes) {
    if (!b || b->failed || dev > 1 || (!in && bytes) || !range(off, bytes)) return false;
    while (bytes) {
        size_t n = chunk(off, bytes);
        uint8_t tx[RAM_SPI_MAX_FRAME] = {0}, rx[RAM_SPI_MAX_FRAME] = {0};
        header(tx, 0x02, off); memcpy(tx + 4, in, n);
        if (!frame(b, dev, tx, rx, n + 4)) return false;
        off += (uint32_t)n; in += n; bytes -= n;
    }
    return true;
}
