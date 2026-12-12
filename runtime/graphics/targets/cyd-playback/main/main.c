/* SPDX-License-Identifier: MIT
 * Standalone stock-CYD playback research firmware. No networking, touch, NVS
 * writes, flash writes, eFuse, external worker or custom-carrier assumptions.
 * Build does not authorize flashing or physical execution.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "driver/uart.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_idf_version.h"
#include "esp_attr.h"
#include "esp_rom_crc.h"
#include "hal/gpio_ll.h"
#include "hal/uart_ll.h"
#include "soc/gpio_struct.h"
#include "gfx_contract.h"
#include "gfx_codecs.h"
#include "gfx_display.h"
#include "rom_clip.h"
#include "ili9341_init.h"
#include GFX_EMBEDDED_CLIP_HEADER

#define GD_SPI_CHUNK 32760u
#define GD_UART_BAUD 921600u
#define GD_TX_RING 32768u
#define GD_TRANSFER_TIMEOUT_US UINT64_C(250000)
#define GD_DRAIN_TIMEOUT_US UINT64_C(500000)
#define GD_SERIAL_LINE 160u

typedef struct { gd_lease lease; uint8_t transaction, dc; } gd_cookie;
typedef struct {
    spi_transaction_t transactions[GD_MAX_TRANSACTIONS];
    gd_cookie cookies[GD_MAX_TRANSACTIONS];
    gd_lease lease;
    uint16_t region;
    uint8_t transaction_count;
    bool control;
    bool registered;
    bool ownership_unproven;
    uint16_t driver_accepted, driver_retired;
} gd_packet;

typedef struct {
    uint32_t fps, duration_s, requested_hz;
    uint16_t strip_rows;
    uint8_t buffers;
    gd_update_mode update_mode;
    gd_address_mode address_mode;
    unsigned clip;
    uint8_t storage; /* 0 immutable flash, 1 internal SRAM, 2 explicit PSRAM */
    bool instrument, verify_each_frame, blocking_reference;
} gd_settings;

typedef struct {
    spi_device_handle_t spi;
    bool bus_ready, panel_ready, running, draining, faulted, summary_pending;
    bool assets_verified;
    uint32_t run_id, frame_index, previous_corpus_index;
    uint64_t epoch_us, end_us, drain_deadline_us, frame_prepare_start_us;
    uint64_t preparation_us, decode_us, verify_us, copy_us, plan_us;
    uint64_t startup_us;
    uint32_t frame_spi_transactions, frame_command_bytes;
    size_t next_region, region_count;
    gd_rect regions[GD_MAX_REGIONS];
    gd_rect planned[GD_MAX_REGIONS];
    gd_dirty_report dirty;
    gd_window_sequence window;
    gd_frame frame;
    gd_metrics metrics;
    gd_pool pool;
    gd_packet packets[GD_MAX_BUFFERS];
    uint8_t *buffers[GD_MAX_BUFFERS];
    uint8_t *decoded[2];
    uint8_t *resident_payload;
    size_t resident_bytes;
    unsigned decode_slot;
    gd_pixel_view current_view, previous_view;
    bool have_previous;
    int driver_khz;
    gd_settings config;
    char serial_line[GD_SERIAL_LINE];
    size_t serial_used;
    char tx_ring[GD_TX_RING];
    size_t tx_read, tx_write, tx_used;
    uint32_t log_drop_count;
    uint32_t uart_input_overflow;
    bool discard_serial_line;
} gd_app;

static gd_app app;

static uint64_t now_us(void) { return (uint64_t)esp_timer_get_time(); }

static bool resources_retired(void) {
    if (!gd_pool_reusable(&app.pool)) return false;
    for (uint8_t i = 0; i < app.pool.count; ++i) {
        const gd_packet *p = &app.packets[i];
        if (p->ownership_unproven || p->driver_accepted != p->driver_retired) return false;
    }
    return true;
}

static void uart_pump(void) {
    /* UART0 is exclusively owned by this foreground loop after app_main.
     * SDK logging is compiled out. uart_tx_chars is deliberately NOT used:
     * IDF5.5.1 takes its TX mutex with portMAX_DELAY despite the FIFO API name. */
    unsigned budget = 256;
    while (app.tx_used && budget) {
        size_t contiguous = GD_TX_RING - app.tx_read;
        if (contiguous > app.tx_used) contiguous = app.tx_used;
        const uint32_t space = uart_ll_get_txfifo_len(UART_LL_GET_HW(UART_NUM_0));
        if (contiguous > space) contiguous = space;
        if (contiguous > budget) contiguous = budget;
        if (!contiguous) break;
        uart_ll_write_txfifo(UART_LL_GET_HW(UART_NUM_0),
                             (const uint8_t *)app.tx_ring + app.tx_read, (uint32_t)contiguous);
        app.tx_read = (app.tx_read + contiguous) % GD_TX_RING;
        app.tx_used -= contiguous; budget -= (unsigned)contiguous;
    }
}

static void emit(const char *format, ...) {
    char line[1800];
    va_list args; va_start(args, format);
    const int count = vsnprintf(line, sizeof(line), format, args); va_end(args);
    if (count < 0 || (size_t)count >= sizeof(line) || (size_t)count + 1u > GD_TX_RING - app.tx_used) {
        ++app.log_drop_count; return;
    }
    for (int i = 0; i < count; ++i) {
        app.tx_ring[app.tx_write] = line[i];
        app.tx_write = (app.tx_write + 1u) % GD_TX_RING;
    }
    app.tx_ring[app.tx_write] = '\n'; app.tx_write = (app.tx_write + 1u) % GD_TX_RING;
    app.tx_used += (size_t)count + 1u;
    uart_pump();
}

static void fault(const char *reason, int detail) {
    if (!app.faulted) {
        emit("{\"type\":\"gfx_fault\",\"measurement_class\":\"physical_board\","
             "\"source_sha\":\"%s\",\"run_id\":%" PRIu32 ",\"reason\":\"%s\",\"detail\":%d}",
             GFX_SOURCE_SHA, app.run_id, reason, detail);
        /* Preserve an earlier cancellation deadline. Repeated driver errors
         * must neither extend this absolute bound nor reopen a completed HOLD. */
        if (!app.draining) {
            app.draining = true;
            app.drain_deadline_us = now_us() + GD_DRAIN_TIMEOUT_US;
        }
        app.summary_pending = true;
    }
    app.faulted = true; app.running = false;
    gd_frame_fail(&app.frame, &app.metrics);
    for (uint8_t i = 0; i < app.pool.count; ++i) {
        gd_buffer *b = &app.pool.slots[i];
        if (b->state != GD_FREE && b->state != GD_RETIRED) {
            const gd_lease lease = {i, b->generation}; (void)gd_cancel(&app.pool, lease);
        }
    }
}

static void IRAM_ATTR spi_pre(spi_transaction_t *transaction) {
    const gd_cookie *cookie = transaction->user;
    gpio_ll_set_level(&GPIO, GFX_LCD_DC, cookie->dc);
}

static bool packet_add(gd_packet *packet, bool dc, const uint8_t *bytes,
                       size_t length, bool inline_bytes) {
    const uint8_t n = packet->transaction_count;
    if (n >= GD_MAX_TRANSACTIONS || !length || (inline_bytes && length > 4)) return false;
    spi_transaction_t *t = &packet->transactions[n];
    memset(t, 0, sizeof(*t));
    packet->cookies[n] = (gd_cookie){packet->lease, n, dc ? 1u : 0u};
    t->user = &packet->cookies[n]; t->length = length * 8u;
    if (inline_bytes) { t->flags = SPI_TRANS_USE_TXDATA; memcpy(t->tx_data, bytes, length); }
    else {
        t->tx_buffer = bytes;
        /* Native full-width bands satisfy this flag. Odd partial rectangles
         * retain the SDK fallback; no zero-copy claim is made for those tails. */
        if (!(length & 3u)) t->flags = SPI_TRANS_DMA_BUFFER_ALIGN_MANUAL;
    }
    ++packet->transaction_count;
    return true;
}

static bool submit_packet(gd_packet *packet) {
    if (gd_borrow(&app.pool, packet->lease, packet->transaction_count,
                  now_us(), GD_TRANSFER_TIMEOUT_US) != GD_OK) return false;
    for (uint8_t n = 0; n < packet->transaction_count; ++n) {
        const esp_err_t result = spi_device_queue_trans(app.spi, &packet->transactions[n], 0);
        if (result != ESP_OK) {
            (void)gd_submission_end(&app.pool, packet->lease, false);
            fault("spi_queue_refused_partial_submission_quarantined", result); return false;
        }
        packet->driver_accepted |= (uint16_t)(1u << n);
        if (gd_accepted(&app.pool, packet->lease, n) != GD_OK) {
            packet->ownership_unproven = true;
            fault("accepted_descriptor_accounting", n); return false;
        }
    }
    if (gd_submission_end(&app.pool, packet->lease, true) != GD_OK) {
        fault("submission_contract", 0); return false;
    }
    return true;
}

static bool poll_retire(TickType_t wait_ticks) {
    if (!app.spi) return false;
    bool progress = false;
    for (unsigned attempt = 0; attempt < GD_MAX_BUFFERS * GD_MAX_TRANSACTIONS; ++attempt) {
        spi_transaction_t *transaction = NULL;
        const esp_err_t result = spi_device_get_trans_result(app.spi, &transaction, attempt ? 0 : wait_ticks);
        if (result == ESP_ERR_TIMEOUT) break;
        if (result != ESP_OK || !transaction || !transaction->user) { fault("spi_result", result); break; }
        const gd_cookie *cookie = transaction->user;
        if (cookie->lease.slot >= app.pool.count || cookie->transaction >= GD_MAX_TRANSACTIONS) {
            fault("unknown_retirement_cookie", 0); break;
        }
        gd_packet *packet = &app.packets[cookie->lease.slot];
        if (transaction != &packet->transactions[cookie->transaction]) {
            fault("unknown_retirement_descriptor", 0); break;
        }
        const uint16_t bit = (uint16_t)(1u << cookie->transaction);
        if (!(packet->driver_accepted & bit) || (packet->driver_retired & bit)) {
            packet->ownership_unproven = true;
            fault("driver_retirement_accounting", 0); break;
        }
        packet->driver_retired |= bit;
        const gd_result retired = gd_retire(&app.pool, cookie->lease, cookie->transaction);
        if (retired != GD_OK) { packet->ownership_unproven = true; fault("stale_or_duplicate_retirement", retired); break; }
        progress = true;
        gd_buffer *buffer = &app.pool.slots[cookie->lease.slot];
        if (buffer->state == GD_RETIRED && !packet->ownership_unproven &&
            packet->driver_accepted == packet->driver_retired) {
            if (!packet->control && packet->registered && app.frame.active) {
                const gd_result completed = gd_frame_retire(&app.frame, packet->region, now_us(), !buffer->failed);
                if (completed != GD_OK) fault("region_retirement", completed);
            }
            if (gd_release(&app.pool, cookie->lease) != GD_OK) fault("retired_release", 0);
        }
    }
    if (gd_expire(&app.pool, now_us())) fault("dma_timeout_quarantine_until_real_retirement", 0);
    return progress;
}

static void release_unborrowed(void) {
    for (uint8_t i = 0; i < app.pool.count; ++i) {
        const gd_buffer *b = &app.pool.slots[i];
        const gd_packet *p = &app.packets[i];
        if (p->ownership_unproven || p->driver_accepted != p->driver_retired) continue;
        if (b->state == GD_RETIRED || b->state == GD_FILLING || b->state == GD_READY) {
            const gd_lease lease = {i, b->generation}; (void)gd_release(&app.pool, lease);
        }
    }
}

static bool control_command(uint8_t command, const uint8_t *parameters, size_t bytes) {
    gd_lease lease;
    if (app.faulted || !resources_retired() || bytes > app.pool.slots[0].capacity ||
        gd_acquire(&app.pool, 0, &lease) != GD_OK) return false;
    gd_packet *packet = &app.packets[lease.slot];
    memset(packet, 0, sizeof(*packet)); packet->lease = lease; packet->control = true;
    if (bytes) memcpy(app.buffers[lease.slot], parameters, bytes);
    if (gd_publish(&app.pool, lease, bytes ? bytes : 1) != GD_OK ||
        !packet_add(packet, false, &command, 1, true) ||
        (bytes && !packet_add(packet, true, app.buffers[lease.slot], bytes, bytes <= 4)) ||
        !submit_packet(packet)) { fault("control_submission", command); return false; }
    const uint64_t deadline = now_us() + GD_TRANSFER_TIMEOUT_US;
    while (app.pool.slots[lease.slot].state != GD_FREE && now_us() < deadline) {
        (void)poll_retire(pdMS_TO_TICKS(1)); uart_pump();
        if (app.faulted) break;
    }
    if (app.pool.slots[lease.slot].state != GD_FREE) {
        fault("control_timeout_quarantine", command); return false;
    }
    return !app.faulted;
}

static bool create_spi(void) {
    if (app.spi) {
        if (!resources_retired()) return false;
        const esp_err_t removed = spi_bus_remove_device(app.spi);
        if (removed != ESP_OK) { fault("remove_retired_spi_device", removed); return false; }
        app.spi = NULL;
    }
    if (!app.bus_ready) {
        const spi_bus_config_t bus = {
            .mosi_io_num = GFX_LCD_MOSI, .miso_io_num = -1, .sclk_io_num = GFX_LCD_SCLK,
            .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = GD_SPI_CHUNK,
            .intr_flags = ESP_INTR_FLAG_IRAM
        };
        const esp_err_t result = spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);
        if (result != ESP_OK) { fault("spi_bus_initialize", result); return false; }
        app.bus_ready = true;
    }
    const spi_device_interface_config_t device = {
        .clock_speed_hz = (int)app.config.requested_hz, .mode = 0,
        .spics_io_num = GFX_LCD_CS, .queue_size = GD_MAX_BUFFERS * GD_MAX_TRANSACTIONS,
        .flags = SPI_DEVICE_HALFDUPLEX, .pre_cb = spi_pre
    };
    const esp_err_t result = spi_bus_add_device(SPI2_HOST, &device, &app.spi);
    if (result != ESP_OK) { fault("spi_add_device", result); return false; }
    if (spi_device_get_actual_freq(app.spi, &app.driver_khz) != ESP_OK) app.driver_khz = -1;
    return true;
}

static bool panel_initialize(void) {
    if (app.panel_ready) return true;
    if (!create_spi()) return false;
    gpio_set_direction(GFX_LCD_DC, GPIO_MODE_OUTPUT);
    gpio_set_direction(GFX_LCD_BL, GPIO_MODE_OUTPUT); gpio_set_level(GFX_LCD_BL, 0);
    if (!control_command(0x01, NULL, 0)) return false;
    vTaskDelay(pdMS_TO_TICKS(120));
    for (size_t i = 0; i < sizeof(gd_ili9341_vendor_init) / sizeof(gd_ili9341_vendor_init[0]); ++i) {
        const gd_init_command *command = &gd_ili9341_vendor_init[i];
        if (!control_command(command->command, command->data, command->count)) return false;
    }
    if (!control_command(0x11, NULL, 0)) return false;
    vTaskDelay(pdMS_TO_TICKS(120));
    if (!control_command(0x38, NULL, 0) || !control_command(0x29, NULL, 0)) return false;
    vTaskDelay(pdMS_TO_TICKS(100));
    const uint8_t format = 0x55, madctl = 0x28;
    if (!control_command(0x3a, &format, 1) || !control_command(0x36, &madctl, 1) ||
        !control_command(0x21, NULL, 0) || !control_command(0x29, NULL, 0)) return false;
    gpio_set_level(GFX_LCD_BL, 1); app.panel_ready = true;
    return true;
}

static void free_assets(void) {
    free(app.resident_payload); app.resident_payload = NULL; app.resident_bytes = 0;
    for (unsigned i = 0; i < 2; ++i) { free(app.decoded[i]); app.decoded[i] = NULL; }
    app.assets_verified = false; app.have_previous = false;
}

static bool allocate_buffers(void) {
    if (!resources_retired()) return false;
    for (unsigned i = 0; i < GD_MAX_BUFFERS; ++i) { free(app.buffers[i]); app.buffers[i] = NULL; }
    size_t capacities[GD_MAX_BUFFERS] = {0};
    const size_t bytes = (size_t)GFX_NATIVE_WIDTH * app.config.strip_rows * 2u;
    for (uint8_t i = 0; i < app.config.buffers; ++i) {
        app.buffers[i] = heap_caps_malloc((bytes + 3u) & ~(size_t)3u, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
        if (!app.buffers[i]) {
            for (unsigned j = 0; j < GD_MAX_BUFFERS; ++j) { free(app.buffers[j]); app.buffers[j] = NULL; }
            memset(&app.pool, 0, sizeof(app.pool));
            emit("{\"type\":\"gfx_refused\",\"reason\":\"dma_capacity\",\"requested_bytes\":%u,\"buffers\":%u,\"largest_internal\":%u}",
                 (unsigned)bytes, app.config.buffers,
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
            return false;
        }
        capacities[i] = bytes;
    }
    return gd_pool_init(&app.pool, app.config.buffers, capacities) == GD_OK;
}

static const gd_rom_clip *clip(void) { return &gd_rom_clips[app.config.clip]; }

static bool prepare_assets(void) {
    free_assets();
    const gd_rom_clip *c = clip();
    if (c->width != GFX_NATIVE_WIDTH || c->height != GFX_NATIVE_HEIGHT || !c->frame_count ||
        (c->pixel_format != GFX_RGB565_BE && c->pixel_format != GFX_INDEX8) ||
        c->codec > GFX_CODEC_LZ4_BLOCK || c->decoded_frame_bytes !=
        (uint32_t)c->width * c->height * (c->pixel_format == GFX_INDEX8 ? 1u : 2u) ||
        (c->pixel_format == GFX_INDEX8 && !c->palette_rgb565_be)) {
        emit("{\"type\":\"gfx_refused\",\"reason\":\"unsupported_clip_contract\"}"); return false;
    }
    if (app.config.storage) {
        uint32_t caps = MALLOC_CAP_8BIT | (app.config.storage == 1 ? MALLOC_CAP_INTERNAL : MALLOC_CAP_SPIRAM);
        app.resident_payload = heap_caps_malloc(c->payload_bytes, caps);
        if (!app.resident_payload) {
            emit("{\"type\":\"gfx_refused\",\"reason\":\"resident_capacity\",\"bytes\":%u,\"storage\":%u}",
                 (unsigned)c->payload_bytes, app.config.storage); return false;
        }
        memcpy(app.resident_payload, c->payload, c->payload_bytes); app.resident_bytes = c->payload_bytes;
        if (gfx_codec_crc32(app.resident_payload, c->payload_bytes) != gfx_codec_crc32(c->payload, c->payload_bytes)) {
            fault("resident_copy_integrity", 0); return false;
        }
    }
    if (c->codec != GFX_CODEC_RAW) {
        const unsigned buffers = app.config.update_mode == GD_UPDATE_FULL ? 1u : 2u;
        for (unsigned i = 0; i < buffers; ++i) {
            app.decoded[i] = heap_caps_malloc(c->decoded_frame_bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
            if (!app.decoded[i]) {
                emit("{\"type\":\"gfx_refused\",\"reason\":\"decode_capacity\",\"bytes\":%" PRIu32 ",\"buffers\":%u}",
                     c->decoded_frame_bytes, buffers); free_assets(); return false;
            }
        }
    }
    return true;
}

static bool frame_view(uint32_t index, unsigned destination, gd_pixel_view *view) {
    const gd_rom_clip *c = clip();
    if (index >= c->frame_count || c->offsets[index] > c->payload_bytes ||
        c->lengths[index] > c->payload_bytes - c->offsets[index]) return false;
    const uint8_t *payload = (app.resident_payload ? app.resident_payload : c->payload) + c->offsets[index];
    const uint8_t *decoded = payload;
    if (c->codec != GFX_CODEC_RAW) {
        size_t written = 0; const uint64_t start = now_us();
        const enum gfx_codec_status result = gfx_codec_decode(c->codec, payload, c->lengths[index],
            app.decoded[destination], c->decoded_frame_bytes, c->decoded_frame_bytes, NULL, 0, &written);
        app.decode_us += now_us() - start;
        if (result != GFX_CODEC_OK || written != c->decoded_frame_bytes) return false;
        decoded = app.decoded[destination];
    } else if (c->lengths[index] != c->decoded_frame_bytes) return false;
    *view = (gd_pixel_view){decoded, c->decoded_frame_bytes,
        (size_t)c->width * (c->pixel_format == GFX_INDEX8 ? 1u : 2u),
        (uint8_t)c->pixel_format, c->palette_rgb565_be, c->pixel_format == GFX_INDEX8 ? 512u : 0u};
    return true;
}

static void expand_region(const gd_pixel_view *v, gd_rect r, uint8_t *output) {
    for (uint16_t y = 0; y < r.h; ++y) {
        const uint8_t *source = v->data + (size_t)(r.y + y) * v->stride;
        if (v->format == GFX_RGB565_BE) {
            memcpy(output + (size_t)y * r.w * 2u, source + (size_t)r.x * 2u, (size_t)r.w * 2u);
        } else {
            for (uint16_t x = 0; x < r.w; ++x) {
                const uint8_t *p = v->palette + (size_t)source[r.x + x] * 2u;
                output[((size_t)y * r.w + x) * 2u] = p[0];
                output[((size_t)y * r.w + x) * 2u + 1u] = p[1];
            }
        }
    }
}

static uint32_t display_crc32(const gd_pixel_view *v) {
    if (v->format == GFX_RGB565_BE) return esp_rom_crc32_le(0, v->data, (uint32_t)v->bytes);
    uint32_t crc = 0;
    uint8_t row[GFX_NATIVE_WIDTH * 2u];
    for (uint16_t y = 0; y < GFX_NATIVE_HEIGHT; ++y) {
        expand_region(v, (gd_rect){0, y, GFX_NATIVE_WIDTH, 1}, row);
        crc = esp_rom_crc32_le(crc, row, sizeof(row));
    }
    return crc;
}

static bool verify_frame(uint32_t index, const gd_pixel_view *view) {
    const uint64_t start = now_us();
    const bool correct = esp_rom_crc32_le(0, view->data, (uint32_t)view->bytes) == clip()->decoded_crc32[index] &&
                         display_crc32(view) == clip()->reference_crc32[index];
    app.verify_us += now_us() - start;
    return correct;
}

static bool verify_assets(void) {
    static const uint8_t answer[] = "123456789";
    const uint32_t first = esp_rom_crc32_le(0, answer, 4);
    if (esp_rom_crc32_le(first, answer + 4, 5) != UINT32_C(0xcbf43926) ||
        esp_rom_crc32_le(0, answer, 9) != gfx_codec_crc32(answer, 9)) {
        fault("rom_crc_known_answer", 0); return false;
    }
    for (uint32_t i = 0; i < clip()->frame_count; ++i) {
        gd_pixel_view view;
        if (!frame_view(i, 0, &view) || !verify_frame(i, &view)) { fault("asset_integrity", (int)i); return false; }
        uart_pump(); vTaskDelay(pdMS_TO_TICKS(1));
    }
    app.assets_verified = true; return true;
}

static void report_config(void) {
    const gd_rom_clip *c = clip();
    emit("{\"type\":\"gfx_config\",\"measurement_class\":\"physical_board\",\"source_sha\":\"%s\","
         "\"sdk\":\"%s\",\"profile\":\"%s\",\"run_id\":%" PRIu32 ",\"clip\":\"%s\","
         "\"manifest_sha256\":\"%s\",\"fps_target\":%" PRIu32 ",\"duration_s\":%" PRIu32 ","
         "\"requested_spi_hz\":%" PRIu32 ",\"driver_spi_khz\":%d,\"electrical_clock_measured\":false,"
         "\"strip_rows\":%u,\"buffers\":%u,\"blocking_reference\":%s,\"update_mode\":%u,"
         "\"address_mode\":%u,\"frame_stream_physical_hold\":%s,"
         "\"storage\":%u,\"format\":%u,\"codec\":%u,\"instrument\":%s,\"verify_each_frame\":%s,"
         "\"optical_verified\":false,\"core\":%d,\"startup_us\":%" PRIu64 ",\"log_drop_count\":%" PRIu32 "}",
         GFX_SOURCE_SHA, esp_get_idf_version(), GFX_DISPLAY_PROFILE, app.run_id, c->id, c->manifest_sha256,
         app.config.fps, app.config.duration_s, app.config.requested_hz, app.driver_khz,
         app.config.strip_rows, app.config.buffers, app.config.blocking_reference ? "true" : "false",
         (unsigned)app.config.update_mode, (unsigned)app.config.address_mode,
         app.config.address_mode == GD_ADDRESS_FRAME_STREAM ? "true" : "false",
         app.config.storage, c->pixel_format, c->codec,
         app.config.instrument ? "true" : "false", app.config.verify_each_frame ? "true" : "false",
         xPortGetCoreID(), app.startup_us, app.log_drop_count);
    emit("{\"type\":\"gfx_timing_origin\",\"run_id\":%" PRIu32 ",\"epoch_us\":%" PRIu64 ","
         "\"uart_baud_requested\":%u,\"deadline_semantics\":\"final_dma_retirement\",\"optical_verified\":false}",
         app.run_id, app.epoch_us, GD_UART_BAUD);
}

static void report_summary(void) {
    const uint64_t elapsed = app.epoch_us ? now_us() - app.epoch_us : 0;
    emit("{\"type\":\"gfx_summary\",\"measurement_class\":\"physical_board\",\"source_sha\":\"%s\","
         "\"run_id\":%" PRIu32 ",\"status\":\"%s\",\"elapsed_us\":%" PRIu64 ","
         "\"completed_transfers\":%" PRIu64 ",\"completed_full_frames\":%" PRIu64 ",\"distinct_frames\":%" PRIu64 ","
         "\"repeated_frames\":%" PRIu64 ",\"dropped_frames\":%" PRIu64 ",\"missed_deadlines\":%" PRIu64 ","
         "\"failed_frames\":%" PRIu64 ",\"transmitted_pixels\":%" PRIu64 ",\"log_drop_count\":%" PRIu32 ","
         "\"timeouts\":%" PRIu32 ",\"minimum_internal_heap\":%u,\"largest_internal_block\":%u,"
         "\"free_psram\":%u,\"stack_high_water_bytes\":%u,\"last_completed_retire_us\":%" PRIu64 ","
         "\"uart_input_overflow\":%" PRIu32 ",\"optical_verified\":false}",
         GFX_SOURCE_SHA, app.run_id, app.faulted ? "FAULT_HOLD" : (app.log_drop_count ? "LOG_LOSS_INVALID" : "COMPLETE_TRANSFER_ONLY"),
         elapsed, app.metrics.completed_transfers, app.metrics.completed_full_frames, app.metrics.distinct_frames,
         app.metrics.repeated_frames, app.metrics.dropped_frames, app.metrics.missed_deadlines,
         app.metrics.failed_frames, app.metrics.transmitted_pixels, app.log_drop_count, app.pool.timeouts,
         (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
         (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
         (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
         (unsigned)uxTaskGetStackHighWaterMark(NULL), app.metrics.previous_retire_us, app.uart_input_overflow);
}

static bool start_run(void) {
    if (app.running || app.draining || app.faulted || !resources_retired()) return false;
    if (app.config.address_mode == GD_ADDRESS_FRAME_STREAM && app.config.update_mode != GD_UPDATE_FULL) {
        emit("{\"type\":\"gfx_refused\",\"reason\":\"frame_stream_requires_full_updates\"}"); return false;
    }
    const uint64_t started = now_us();
    free_assets();
    if (!allocate_buffers() || !prepare_assets() || !verify_assets() || !panel_initialize()) return false;
    memset(&app.metrics, 0, sizeof(app.metrics)); memset(&app.frame, 0, sizeof(app.frame));
    app.have_previous = false; app.frame_index = 0; app.decode_slot = 0;
    if (app.run_id == UINT32_MAX) { fault("run_generation_exhausted", 0); return false; }
    ++app.run_id; app.startup_us = now_us() - started;
    app.epoch_us = now_us(); app.end_us = app.epoch_us + (uint64_t)app.config.duration_s * 1000000u;
    app.running = true; app.summary_pending = true; report_config();
    return true;
}

static void stop_run(bool cancelled) {
    app.running = false; app.draining = true; app.drain_deadline_us = now_us() + GD_DRAIN_TIMEOUT_US;
    if (cancelled) gd_frame_fail(&app.frame, &app.metrics);
    for (uint8_t i = 0; i < app.pool.count; ++i) {
        const gd_buffer *b = &app.pool.slots[i];
        if (b->state == GD_BORROWED || b->state == GD_QUARANTINED) {
            const gd_lease lease = {i, b->generation}; (void)gd_cancel(&app.pool, lease);
        }
    }
}

static bool split_regions(void) {
    app.region_count = 0;
    for (size_t i = 0; i < app.dirty.count; ++i) {
        const gd_rect r = app.planned[i];
        for (uint32_t y = r.y; y < (uint32_t)r.y + r.h; y += app.config.strip_rows) {
            if (app.region_count == GD_MAX_REGIONS) return false;
            const uint16_t h = (uint16_t)((y + app.config.strip_rows > (uint32_t)r.y + r.h) ?
                                          (uint32_t)r.y + r.h - y : app.config.strip_rows);
            app.regions[app.region_count++] = (gd_rect){r.x, (uint16_t)y, r.w, h};
        }
    }
    return true;
}

static bool prepare_frame(void) {
    app.frame_prepare_start_us = now_us(); app.decode_us = app.verify_us = app.copy_us = app.plan_us = 0;
    app.frame_spi_transactions = app.frame_command_bytes = 0;
    const uint32_t index = app.frame_index % clip()->frame_count;
    if (clip()->codec != GFX_CODEC_RAW && app.config.update_mode != GD_UPDATE_FULL) app.decode_slot ^= 1u;
    if (!frame_view(index, app.decode_slot, &app.current_view) ||
        (app.config.verify_each_frame && !verify_frame(index, &app.current_view))) {
        fault("frame_decode_or_integrity", (int)index); return false;
    }
    const gd_dirty_config dc = {GFX_NATIVE_WIDTH, GFX_NATIVE_HEIGHT, 16, 16,
        app.config.update_mode, app.config.requested_hz, 0, true};
    const uint64_t plan_start = now_us();
    gd_result planned = GD_OK;
    if (app.config.update_mode == GD_UPDATE_FULL) {
        memset(&app.dirty, 0, sizeof(app.dirty));
        app.dirty.changed_pixels = app.have_previous ? clip()->changed_pixels_from_previous[index] : GFX_NATIVE_WIDTH * GFX_NATIVE_HEIGHT;
        app.dirty.transmitted_pixels = GFX_NATIVE_WIDTH * GFX_NATIVE_HEIGHT;
        app.dirty.count = 1; app.dirty.reference_missing = !app.have_previous;
        app.planned[0] = (gd_rect){0, 0, GFX_NATIVE_WIDTH, GFX_NATIVE_HEIGHT};
    } else {
        planned = gd_dirty_plan_views(&dc, app.have_previous ? &app.previous_view : NULL,
            &app.current_view, app.planned, GD_MAX_REGIONS, &app.dirty);
    }
    app.plan_us = now_us() - plan_start;
    if (planned != GD_OK) { fault("dirty_plan", planned); return false; }
    if (!split_regions()) {
        app.planned[0] = (gd_rect){0, 0, GFX_NATIVE_WIDTH, GFX_NATIVE_HEIGHT}; app.dirty.count = 1;
        app.dirty.transmitted_pixels = GFX_NATIVE_WIDTH * GFX_NATIVE_HEIGHT;
        app.dirty.fell_back_full = true;
        if (!split_regions()) { fault("region_capacity", 0); return false; }
    }
    if (gd_window_begin(&app.window, app.config.address_mode, app.config.update_mode,
                        GFX_NATIVE_WIDTH, GFX_NATIVE_HEIGHT, (uint16_t)app.region_count) != GD_OK) {
        fault("address_mode_contract", 0); return false;
    }
    uint64_t start, deadline;
    if (gd_schedule(app.epoch_us, app.frame_index, app.config.fps, &start, &deadline) != GD_OK) {
        fault("schedule_range", 0); return false;
    }
    const bool full = app.dirty.transmitted_pixels == GFX_NATIVE_WIDTH * GFX_NATIVE_HEIGHT;
    if (gd_frame_begin(&app.frame, app.run_id, app.frame_index, clip()->reference_crc32[index],
                      (uint16_t)app.region_count, GFX_NATIVE_WIDTH * GFX_NATIVE_HEIGHT,
                      app.config.fps ? deadline : 0, full) != GD_OK) { fault("frame_begin", 0); return false; }
    app.next_region = 0; app.preparation_us = now_us() - app.frame_prepare_start_us;
    return true;
}

static bool queue_region(size_t index) {
    gd_lease lease;
    if (gd_acquire(&app.pool, app.frame_index, &lease) != GD_OK) return false;
    gd_packet *packet = &app.packets[lease.slot]; memset(packet, 0, sizeof(*packet));
    packet->lease = lease; packet->region = (uint16_t)index;
    const gd_rect r = app.regions[index]; const size_t bytes = (size_t)r.w * r.h * 2u;
    const uint64_t copy_start = now_us(); expand_region(&app.current_view, r, app.buffers[lease.slot]);
    app.copy_us += now_us() - copy_start;
    if (gd_publish(&app.pool, lease, bytes) != GD_OK) { fault("strip_publish", 0); return false; }
    gd_window_plan address;
    if (gd_window_next(&app.window, (uint16_t)index, r, &address) != GD_OK) {
        fault("address_order_or_extent", 0); return false;
    }
    if (address.send_address) {
        const gd_rect w = address.window;
        const uint8_t xdata[] = {(uint8_t)(w.x >> 8), (uint8_t)w.x,
            (uint8_t)((w.x + w.w - 1u) >> 8), (uint8_t)(w.x + w.w - 1u)};
        const uint8_t ydata[] = {(uint8_t)(w.y >> 8), (uint8_t)w.y,
            (uint8_t)((w.y + w.h - 1u) >> 8), (uint8_t)(w.y + w.h - 1u)};
        const uint8_t caset = 0x2a, raset = 0x2b, ramwr = 0x2c;
        if (!packet_add(packet, false, &caset, 1, true) || !packet_add(packet, true, xdata, 4, true) ||
            !packet_add(packet, false, &raset, 1, true) || !packet_add(packet, true, ydata, 4, true) ||
            !packet_add(packet, false, &ramwr, 1, true)) { fault("address_descriptors", 0); return false; }
    }
    for (size_t offset = 0; offset < bytes; offset += GD_SPI_CHUNK) {
        const size_t count = bytes - offset < GD_SPI_CHUNK ? bytes - offset : GD_SPI_CHUNK;
        if (!packet_add(packet, true, app.buffers[lease.slot] + offset, count, false)) {
            fault("pixel_descriptor_capacity", 0); return false;
        }
    }
    const uint64_t submit_time = now_us();
    if (!submit_packet(packet)) return false;
    app.frame_spi_transactions += packet->transaction_count;
    if (address.send_address) app.frame_command_bytes += 11u;
    if (gd_frame_submit(&app.frame, (uint16_t)index, r, GFX_NATIVE_WIDTH, GFX_NATIVE_HEIGHT, submit_time) != GD_OK) {
        fault("frame_region_submit", 0); return false;
    }
    packet->registered = true; return true;
}

static void finish_frame(void) {
    if (!gd_window_complete(&app.window)) { fault("address_sequence_incomplete", 0); return; }
    const gd_metrics before = app.metrics;
    const gd_result result = gd_frame_commit(&app.frame, &app.metrics);
    if (result != GD_OK) { fault("frame_commit", result); return; }
    const uint64_t finished = app.frame.last_retire_us ? app.frame.last_retire_us : now_us();
    if (app.config.instrument) {
        emit("{\"type\":\"gfx_frame\",\"measurement_class\":\"physical_board\",\"source_sha\":\"%s\","
             "\"profile\":\"%s\",\"run_id\":%" PRIu32 ",\"frame_index\":%" PRIu32 ",\"corpus_frame_index\":%" PRIu32 ","
             "\"content_crc32\":\"%08" PRIx32 "\",\"timestamp_us\":%" PRIu64 ",\"preparation_us\":%" PRIu64 ","
             "\"decode_us\":%" PRIu64 ",\"verification_us\":%" PRIu64 ",\"copy_us\":%" PRIu64 ",\"dirty_plan_us\":%" PRIu64 ","
             "\"first_submit_us\":%" PRIu64 ",\"last_retire_us\":%" PRIu64 ",\"display_transfer_us\":%" PRIu64 ","
             "\"frame_total_us\":%" PRIu64 ",\"changed_pixels\":%" PRIu32 ",\"transmitted_pixels\":%" PRIu32 ","
             "\"regions\":%u,\"spi_transactions\":%" PRIu32 ",\"command_bytes\":%" PRIu32 ",\"address_mode\":%u,"
             "\"deadline_missed\":%s,\"repeated\":%s,\"dropped\":%" PRIu64 ","
             "\"requested_spi_hz\":%" PRIu32 ",\"driver_spi_khz\":%d,\"optical_verified\":false,\"log_drop_count\":%" PRIu32 "}",
             GFX_SOURCE_SHA, GFX_DISPLAY_PROFILE, app.run_id, app.frame_index, app.frame_index % clip()->frame_count,
             app.frame.content_crc32, app.frame.intended_us, app.preparation_us + app.copy_us, app.decode_us,
             app.verify_us, app.copy_us, app.plan_us, app.frame.first_submit_us, app.frame.last_retire_us,
             app.frame.expected_regions ? app.frame.last_retire_us - app.frame.first_submit_us : 0,
             finished - app.frame_prepare_start_us, app.dirty.changed_pixels, app.frame.transmitted_pixels,
             app.frame.expected_regions, app.frame_spi_transactions, app.frame_command_bytes, (unsigned)app.config.address_mode,
             app.metrics.missed_deadlines != before.missed_deadlines ? "true" : "false",
             app.metrics.repeated_frames != before.repeated_frames ? "true" : "false",
             app.metrics.dropped_frames - before.dropped_frames, app.config.requested_hz, app.driver_khz,
             app.log_drop_count);
    }
    app.previous_view = app.current_view; app.have_previous = true;
    app.previous_corpus_index = app.frame_index % clip()->frame_count;
    if (app.frame_index == UINT32_MAX) fault("frame_index_exhausted", 0);
    else ++app.frame_index;
}

static void help(void) {
    emit("ESPluster graphics lab Draft/HOLD. No automatic benchmark. UART 921600 8N1.");
    emit("Commands while idle: clips; clip N; fps 0|15|20|25|30|40|50|60; duration SECONDS;");
    emit("strip 1|2|4|8|16|32|60|120|240; buffers 1|2|3; transfer async|blocking;");
    emit("address region|frame-stream; frame-stream requires update full and remains PHYSICAL_HOLD.");
    emit("update full|scanlines|tiles|merged|bounds; storage flash|sram|psram; clock HZ;");
    emit("instrument 0|1; verify 0|1; run; check; status; export; stop; clear; help.");
    emit("verify0 validates immutable assets before timing; frame-time memory corruption is then unverified.");
    emit("Touch, optical/TE timing, microSD, direct PSRAM DMA and remote accelerators are unsupported here.");
}

static bool number(const char *text, uint32_t *value) {
    if (!text || !*text || *text == '-' || *text == '+') return false;
    char *end; unsigned long n = strtoul(text, &end, 10);
    if (*end || n > UINT32_MAX) return false;
    *value = (uint32_t)n; return true;
}

static void command(char *line) {
    char *argument = strchr(line, ' ');
    if (argument) { *argument++ = 0; while (*argument == ' ') ++argument; }
    if (!strcmp(line, "help")) { help(); return; }
    if (!strcmp(line, "status") || !strcmp(line, "export")) { report_config(); report_summary(); return; }
    if (!strcmp(line, "clips")) {
        for (unsigned i = 0; i < GD_ROM_CLIP_COUNT; ++i)
            emit("{\"type\":\"gfx_clip\",\"index\":%u,\"id\":\"%s\",\"frames\":%u,\"format\":%u,\"codec\":%u,\"payload_bytes\":%u}",
                 i, gd_rom_clips[i].id, gd_rom_clips[i].frame_count, gd_rom_clips[i].pixel_format,
                 gd_rom_clips[i].codec, (unsigned)gd_rom_clips[i].payload_bytes);
        return;
    }
    if (!strcmp(line, "stop")) { if (app.running || app.frame.active) stop_run(true); return; }
    if (!strcmp(line, "clear")) {
        if (!app.running && resources_retired()) {
            app.faulted = false; app.draining = false; app.panel_ready = false;
            emit("{\"type\":\"gfx_cleared\",\"retirement_verified\":true}");
        } else emit("{\"type\":\"gfx_refused\",\"reason\":\"borrowed_or_quarantined_resources\"}");
        return;
    }
    if (app.running || app.draining || app.faulted) {
        emit("{\"type\":\"gfx_refused\",\"reason\":\"busy_or_fault_hold\"}"); return;
    }
    if (!strcmp(line, "run")) { if (!start_run()) emit("{\"type\":\"gfx_refused\",\"reason\":\"run_admission\"}"); return; }
    if (!strcmp(line, "check")) {
        const bool ok = prepare_assets() && verify_assets();
        emit("{\"type\":\"gfx_asset_check\",\"status\":\"%s\",\"clip\":%u}", ok ? "PASS" : "FAIL", app.config.clip);
        return;
    }
    uint32_t n = 0; const bool numeric = number(argument, &n); bool accepted = true;
    if (!strcmp(line, "clip") && numeric && n < GD_ROM_CLIP_COUNT) app.config.clip = n;
    else if (!strcmp(line, "fps") && numeric && (n == 0 || n == 15 || n == 20 || n == 25 || n == 30 || n == 40 || n == 50 || n == 60)) app.config.fps = n;
    else if (!strcmp(line, "duration") && numeric && n >= 1 && n <= 3600) app.config.duration_s = n;
    else if (!strcmp(line, "strip") && numeric && (n == 1 || n == 2 || n == 4 || n == 8 || n == 16 || n == 32 || n == 60 || n == 120 || n == 240)) app.config.strip_rows = (uint16_t)n;
    else if (!strcmp(line, "buffers") && numeric && n >= 1 && n <= 3) app.config.buffers = (uint8_t)n;
    else if (!strcmp(line, "clock") && numeric && (n == 20000000 || n == 26666667 || n == 40000000 || n == 80000000) &&
             (n <= 40000000 || GFX_ALLOW_EXPERIMENTAL_80MHZ)) { app.config.requested_hz = n; app.panel_ready = false; }
    else if (!strcmp(line, "instrument") && numeric && n <= 1) app.config.instrument = n != 0;
    else if (!strcmp(line, "verify") && numeric && n <= 1) app.config.verify_each_frame = n != 0;
    else if (!strcmp(line, "storage") && argument) {
        if (!strcmp(argument, "flash")) app.config.storage = 0;
        else if (!strcmp(argument, "sram")) app.config.storage = 1;
        else if (!strcmp(argument, "psram")) app.config.storage = 2;
        else accepted = false;
    } else if (!strcmp(line, "transfer") && argument) {
        if (!strcmp(argument, "async")) app.config.blocking_reference = false;
        else if (!strcmp(argument, "blocking")) app.config.blocking_reference = true;
        else accepted = false;
    } else if (!strcmp(line, "address") && argument) {
        if (!strcmp(argument, "region")) app.config.address_mode = GD_ADDRESS_REGION;
        else if (!strcmp(argument, "frame-stream") && app.config.update_mode == GD_UPDATE_FULL)
            app.config.address_mode = GD_ADDRESS_FRAME_STREAM;
        else accepted = false;
    } else if (!strcmp(line, "update") && argument) {
        if (app.config.address_mode == GD_ADDRESS_FRAME_STREAM && strcmp(argument, "full")) accepted = false;
        else if (!strcmp(argument, "full")) app.config.update_mode = GD_UPDATE_FULL;
        else if (!strcmp(argument, "scanlines")) app.config.update_mode = GD_UPDATE_SCANLINES;
        else if (!strcmp(argument, "tiles")) app.config.update_mode = GD_UPDATE_TILES;
        else if (!strcmp(argument, "merged")) app.config.update_mode = GD_UPDATE_MERGED_TILES;
        else if (!strcmp(argument, "bounds")) app.config.update_mode = GD_UPDATE_ROW_BOUNDS;
        else accepted = false;
    } else accepted = false;
    if (accepted) { free_assets(); emit("{\"type\":\"gfx_setting\",\"accepted\":true,\"name\":\"%s\"}", line); }
    else emit("{\"type\":\"gfx_refused\",\"reason\":\"unsupported_setting_or_profile\"}");
}

static void receive_commands(void) {
    uint8_t bytes[64];
    if (uart_ll_get_intraw_mask(UART_LL_GET_HW(UART_NUM_0)) & UART_INTR_RXFIFO_OVF) {
        uart_ll_clr_intsts_mask(UART_LL_GET_HW(UART_NUM_0), UART_INTR_RXFIFO_OVF);
        app.discard_serial_line = true; app.serial_used = 0; ++app.uart_input_overflow;
    }
    uint32_t count = uart_ll_get_rxfifo_len(UART_LL_GET_HW(UART_NUM_0));
    if (count > sizeof(bytes)) count = sizeof(bytes);
    uart_ll_read_rxfifo(UART_LL_GET_HW(UART_NUM_0), bytes, count);
    for (uint32_t i = 0; i < count; ++i) {
        if (bytes[i] == '\r' || bytes[i] == '\n') {
            if (!app.discard_serial_line && app.serial_used) { app.serial_line[app.serial_used] = 0; command(app.serial_line); }
            app.serial_used = 0; app.discard_serial_line = false;
        } else if (!app.discard_serial_line && bytes[i] >= 32 && bytes[i] <= 126) {
            if (app.serial_used < GD_SERIAL_LINE - 1) app.serial_line[app.serial_used++] = (char)bytes[i];
            else { app.serial_used = 0; app.discard_serial_line = true; ++app.uart_input_overflow; }
        }
    }
}

void app_main(void) {
    memset(&app, 0, sizeof(app));
    app.config = (gd_settings){20, 60, GFX_LCD_HZ, 16, 2, GD_UPDATE_FULL, GD_ADDRESS_REGION, 0, 0, true, true, false};
    app.driver_khz = -1;
    /* Boot configured the UART0 clocks and pins. Use bounded LL register/FIFO
     * operations only; no UART driver task, mutex, reset loop or RX ISR. */
    uart_dev_t *uart = UART_LL_GET_HW(UART_NUM_0);
    uart_ll_disable_intr_mask(uart, UINT32_MAX);
    uart_ll_clr_intsts_mask(uart, UINT32_MAX);
    uart_ll_set_sclk(uart, UART_SCLK_APB);
    uart_ll_set_baudrate(uart, GD_UART_BAUD, 80000000u);
    uart_ll_set_data_bit_num(uart, UART_DATA_8_BITS);
    uart_ll_set_stop_bits(uart, UART_STOP_BITS_1);
    uart_ll_set_parity(uart, UART_PARITY_DISABLE);
    uart_ll_set_hw_flow_ctrl(uart, UART_HW_FLOWCTRL_DISABLE, 0);
    help(); report_config();
    for (;;) {
        uart_pump(); receive_commands();
        (void)poll_retire(app.frame.active || app.draining ? pdMS_TO_TICKS(1) : 0);
        release_unborrowed();
        if (app.draining) {
            if (resources_retired()) app.draining = false;
            else if (now_us() >= app.drain_deadline_us) {
                app.draining = false; app.faulted = true;
                emit("{\"type\":\"gfx_quarantine\",\"reason\":\"retirement_unproven\",\"resources_retained\":true,\"recovery\":\"owner_controlled_reset\"}");
            }
        }
        if (!app.running && !app.draining && app.summary_pending) { report_summary(); app.summary_pending = false; }
        if (!app.running) { vTaskDelay(pdMS_TO_TICKS(1)); continue; }
        if (!app.frame.active) {
            if (now_us() >= app.end_us) { stop_run(false); continue; }
            uint64_t start, deadline;
            if (gd_schedule(app.epoch_us, app.frame_index, app.config.fps, &start, &deadline) != GD_OK) { fault("schedule", 0); continue; }
            if (app.config.fps && now_us() < start) { vTaskDelay(pdMS_TO_TICKS(1)); continue; }
            if (!prepare_frame()) continue;
        }
        while (app.running && app.next_region < app.region_count) {
            if (app.config.blocking_reference && !resources_retired()) break;
            if (!queue_region(app.next_region)) break;
            ++app.next_region;
        }
        if (app.running && app.next_region == app.region_count &&
            app.frame.retired_regions == app.frame.expected_regions) {
            finish_frame();
            if (!app.region_count) vTaskDelay(pdMS_TO_TICKS(1));
        }
    }
}
