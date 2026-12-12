/* SPDX-License-Identifier: MIT
 * Host functional/fault tests. No peripheral timing or board emulation claim.
 */
#include "gfx_display.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); \
} } while (0)

static uint32_t rng = UINT32_C(0x5ed123a9);
static uint32_t random32(void) {
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng;
}

static void ownership(void) {
    gd_pool p; size_t capacities[] = {1024, 1024, 1024}; gd_lease a, b, c;
    CHECK(gd_pool_init(&p, 0, capacities) == GD_INVALID);
    CHECK(gd_pool_init(&p, 3, capacities) == GD_OK);
    CHECK(gd_acquire(&p, 1, &a) == GD_OK);
    CHECK(gd_publish(&p, a, 1025) == GD_BOUNDS);
    CHECK(gd_publish(&p, a, 1024) == GD_OK);
    CHECK(gd_borrow(&p, a, 6, 100, 500) == GD_OK);
    for (unsigned i = 0; i < 6; ++i) CHECK(gd_accepted(&p, a, (uint8_t)i) == GD_OK);
    CHECK(gd_submission_end(&p, a, true) == GD_OK);
    CHECK(gd_release(&p, a) == GD_BUSY); /* Negative control: queued != done. */
    CHECK(gd_acquire(&p, 1, &b) == GD_OK && b.slot != a.slot);
    CHECK(gd_acquire(&p, 1, &c) == GD_OK && c.slot != a.slot);
    gd_lease extra;
    CHECK(gd_acquire(&p, 1, &extra) == GD_BUSY);
    CHECK(gd_expire(&p, 599) == 0);
    CHECK(gd_expire(&p, 600) == 1);
    CHECK(p.slots[a.slot].state == GD_QUARANTINED);
    CHECK(gd_release(&p, a) == GD_BUSY); /* Negative: timeout != retirement. */
    CHECK(gd_expire(&p, UINT64_MAX) == 0 && p.timeouts == 1);
    const uint8_t order[] = {5, 1, 4, 0, 3, 2};
    for (unsigned i = 0; i < 5; ++i) CHECK(gd_retire(&p, a, order[i]) == GD_OK);
    CHECK(gd_retire(&p, a, 5) == GD_DUPLICATE);
    CHECK(gd_release(&p, a) == GD_BUSY);
    CHECK(gd_retire(&p, a, order[5]) == GD_OK);
    CHECK(p.slots[a.slot].state == GD_RETIRED && p.slots[a.slot].failed);
    CHECK(gd_release(&p, a) == GD_OK);
    CHECK(gd_acquire(&p, 2, &extra) == GD_OK && extra.slot == a.slot);
    CHECK(extra.generation == a.generation + 1);
    CHECK(gd_retire(&p, a, 0) == GD_STALE); /* Negative: stale ISR cookie. */
    CHECK(gd_publish(&p, extra, 128) == GD_OK);
    CHECK(gd_borrow(&p, extra, 6, 1000, 20) == GD_OK);
    CHECK(gd_accepted(&p, extra, 0) == GD_OK);
    CHECK(gd_accepted(&p, extra, 1) == GD_OK);
    CHECK(gd_submission_end(&p, extra, false) == GD_FAULT);
    CHECK(gd_release(&p, extra) == GD_BUSY);
    CHECK(gd_retire(&p, extra, 2) == GD_INVALID);
    CHECK(gd_retire(&p, extra, 0) == GD_OK);
    CHECK(gd_retire(&p, extra, 1) == GD_OK);
    CHECK(gd_release(&p, extra) == GD_OK);
    CHECK(gd_cancel(&p, b) == GD_OK && gd_release(&p, b) == GD_OK);
    CHECK(gd_release(&p, c) == GD_OK && gd_pool_reusable(&p));
    p.slots[0].generation = p.slots[1].generation = p.slots[2].generation = UINT32_MAX;
    CHECK(gd_acquire(&p, 3, &extra) == GD_BUSY); /* No generation wrap. */

    for (unsigned trial = 0; trial < 10000; ++trial) {
        CHECK(gd_pool_init(&p, 1, capacities) == GD_OK);
        CHECK(gd_acquire(&p, trial, &a) == GD_OK);
        CHECK(gd_publish(&p, a, 1 + (random32() % 1024)) == GD_OK);
        const uint8_t n = (uint8_t)(1 + random32() % GD_MAX_TRANSACTIONS);
        CHECK(gd_borrow(&p, a, n, 0, 100) == GD_OK);
        for (uint8_t i = 0; i < n; ++i) CHECK(gd_accepted(&p, a, i) == GD_OK);
        CHECK(gd_submission_end(&p, a, true) == GD_OK);
        if (trial & 1u) CHECK(gd_cancel(&p, a) == GD_OK);
        uint16_t remaining = (uint16_t)((1u << n) - 1u);
        while (remaining) {
            const uint8_t k = (uint8_t)(random32() % n);
            if (!(remaining & (1u << k))) continue;
            CHECK(gd_retire(&p, a, k) == GD_OK);
            remaining &= (uint16_t)~(1u << k);
            if (remaining) CHECK(gd_release(&p, a) == GD_BUSY);
        }
        CHECK(gd_release(&p, a) == GD_OK && gd_pool_reusable(&p));
    }
}

static void frame_accounting(void) {
    gd_frame f = {0}; gd_metrics m = {0};
    CHECK(gd_frame_begin(&f, 1, 0, 42, 2, 76800, 50000, true) == GD_OK);
    CHECK(gd_frame_submit(&f, 0, (gd_rect){0,0,320,120}, 320,240,1) == GD_OK);
    /* A valid initialized active frame retains its identity and outstanding
     * region accounting when a caller attempts to begin another frame. */
    unsigned char active_snapshot[sizeof(f)];
    memcpy(active_snapshot, &f, sizeof(f));
    CHECK(gd_frame_begin(&f, 2, 99, 100, 1, 76800, 60000, true) == GD_BUSY);
    CHECK(memcmp(&f, active_snapshot, sizeof(f)) == 0);
    CHECK(gd_frame_submit(&f, 1, (gd_rect){0,0,320,120}, 320,240,2) == GD_BOUNDS);
    CHECK(gd_frame_submit(&f, 1, (gd_rect){0,120,320,120}, 320,240,2) == GD_OK);
    CHECK(gd_frame_commit(&f, &m) == GD_INCOMPLETE);
    CHECK(m.completed_transfers == 0 && m.distinct_frames == 0);
    CHECK(gd_frame_retire(&f, 1, 30000, true) == GD_OK);
    CHECK(gd_frame_commit(&f, &m) == GD_INCOMPLETE);
    CHECK(gd_frame_retire(&f, 1, 30001, true) == GD_DUPLICATE);
    CHECK(gd_frame_retire(&f, 0, 40000, true) == GD_OK);
    CHECK(gd_frame_commit(&f, &m) == GD_OK);
    CHECK(m.distinct_frames == 1 && m.completed_full_frames == 1);
    CHECK(m.missed_deadlines == 0);
    CHECK(gd_frame_commit(&f, &m) == GD_INVALID);
    CHECK(gd_frame_begin(&f, 1, 1, 42, 1, 76800, 60000, true) == GD_OK);
    CHECK(gd_frame_submit(&f, 0, (gd_rect){0,0,320,240}, 320,240,40001) == GD_OK);
    CHECK(gd_frame_retire(&f, 0, 70000, true) == GD_OK);
    CHECK(gd_frame_commit(&f, &m) == GD_OK);
    CHECK(m.distinct_frames == 1 && m.repeated_frames == 1 && m.missed_deadlines == 1);
    CHECK(gd_frame_begin(&f, 1, 4, 44, 1, 76800, 80000, false) == GD_OK);
    CHECK(gd_frame_submit(&f, 0, (gd_rect){5,6,10,10}, 320,240,70001) == GD_OK);
    CHECK(gd_frame_retire(&f, 0, 71000, true) == GD_OK);
    CHECK(gd_frame_commit(&f, &m) == GD_OK);
    CHECK(m.distinct_frames == 2 && m.dropped_frames == 2 && m.completed_full_frames == 2);
    CHECK(gd_frame_begin(&f, 1, 5, 45, 1, 76800, 90000, true) == GD_OK);
    CHECK(gd_frame_submit(&f, 0, (gd_rect){0,0,320,240}, 320,240,71001) == GD_OK);
    CHECK(gd_frame_retire(&f, 0, 80000, false) == GD_FAULT);
    CHECK(gd_frame_commit(&f, &m) == GD_FAULT);
    gd_frame_fail(&f, &m);
    CHECK(m.failed_frames == 1 && m.distinct_frames == 2);
    CHECK(gd_frame_begin(&f, 1, 6, 44, 0, 76800, 100000, false) == GD_OK);
    CHECK(gd_frame_commit(&f, &m) == GD_OK);
    CHECK(m.distinct_frames == 2 && m.repeated_frames == 2);
    CHECK(gd_frame_begin(&f, 1, 7, 99, 0, 76800, 110000, false) == GD_OK);
    CHECK(gd_frame_commit(&f, &m) == GD_FAULT); /* Negative: changed image, no transfer. */
    gd_frame_fail(&f, &m);
    CHECK(gd_frame_begin(&f, 1, 8, 99, 1, 76800, 120000, true) == GD_OK);
    CHECK(gd_frame_submit(&f, 0, (gd_rect){0,0,10,1}, 320,240,90000) == GD_OK);
    CHECK(gd_frame_retire(&f, 0, 91000, true) == GD_OK);
    CHECK(gd_frame_commit(&f, &m) == GD_INCOMPLETE); /* Negative: false fullscreen. */
    gd_frame_fail(&f, &m);
}

static void dirty_oracle(void) {
    const unsigned maxw = 41, maxh = 35;
    uint8_t a[(41 * 2 + 7) * 35 + 8], b[sizeof(a)], rebuilt[sizeof(a)];
    uint8_t covered[41 * 35]; gd_rect r[GD_MAX_REGIONS]; gd_dirty_report out;
    for (unsigned trial = 0; trial < 600; ++trial) {
        const uint16_t w = (uint16_t)(1 + random32() % maxw);
        const uint16_t h = (uint16_t)(1 + random32() % maxh);
        const size_t stride = w * 2u + random32() % 8;
        const size_t bytes = (h - 1u) * stride + w * 2u;
        memset(a, 0x5a, sizeof(a)); memset(b, 0x5a, sizeof(b));
        for (uint16_t y = 0; y < h; ++y) for (uint16_t x = 0; x < w; ++x) {
            size_t i = (size_t)y * stride + x * 2u + 1;
            a[i] = b[i] = (uint8_t)random32();
            a[i + 1] = b[i + 1] = (uint8_t)random32();
            if (random32() % 11u < trial % 12u) b[i] ^= 0x40;
        }
        for (unsigned mode = 0; mode <= GD_UPDATE_ROW_BOUNDS; ++mode) {
            gd_dirty_config cfg = {w, h, 7, 5, (gd_update_mode)mode,
                                   40000000, 28, (trial & 1u) != 0};
            const size_t cap = trial % 5u == 0 ? 1u : GD_MAX_REGIONS;
            CHECK(gd_dirty_plan(&cfg, a + 1, bytes, b + 1, bytes,
                                stride, r, cap, &out) == GD_OK);
            memcpy(rebuilt, a, sizeof(a)); memset(covered, 0, sizeof(covered));
            unsigned changed_pixels = 0, transmitted = 0;
            for (uint16_t y = 0; y < h; ++y) for (uint16_t x = 0; x < w; ++x) {
                size_t i = (size_t)y * stride + x * 2u + 1;
                if (a[i] != b[i] || a[i + 1] != b[i + 1]) ++changed_pixels;
            }
            CHECK(out.changed_pixels == changed_pixels);
            CHECK(out.count <= cap);
            for (size_t k = 0; k < out.count; ++k) {
                CHECK(r[k].w && r[k].h && r[k].x + r[k].w <= w && r[k].y + r[k].h <= h);
                for (uint16_t y = r[k].y; y < r[k].y + r[k].h; ++y)
                    for (uint16_t x = r[k].x; x < r[k].x + r[k].w; ++x) {
                        CHECK(!covered[y * w + x]); covered[y * w + x] = 1;
                        const size_t i = (size_t)y * stride + x * 2u + 1;
                        rebuilt[i] = b[i]; rebuilt[i + 1] = b[i + 1]; ++transmitted;
                    }
            }
            CHECK(out.transmitted_pixels == transmitted && transmitted >= changed_pixels);
            CHECK(memcmp(rebuilt, b, sizeof(a)) == 0);
        }
    }
    gd_dirty_config cfg = {41, 35, 8, 8, GD_UPDATE_MERGED_TILES, 80000000, 0, true};
    CHECK(gd_dirty_plan(&cfg, NULL, 0, b, sizeof(b), 82, r, 1, &out) == GD_OK);
    CHECK(out.reference_missing && out.count == 1 && out.transmitted_pixels == 41 * 35);
    CHECK(gd_dirty_plan(&cfg, a, 1, b, sizeof(b), 82, r, 1, &out) == GD_BOUNDS);
    CHECK(gd_dirty_plan(&cfg, a, sizeof(a), b, sizeof(b), 81, r, 1, &out) == GD_INVALID);
    cfg.tile_width = 0;
    CHECK(gd_dirty_plan(&cfg, a, sizeof(a), b, sizeof(b), 82, r, 1, &out) == GD_INVALID);
}

static void pacing(void) {
    uint64_t start, end;
    CHECK(gd_schedule(100, 0, 0, &start, &end) == GD_OK && start == 100 && end == 100);
    CHECK(gd_schedule(0, 29, 30, &start, &end) == GD_OK && end == 1000000);
    CHECK(gd_schedule(0, 59, 60, &start, &end) == GD_OK && end == 1000000);
    CHECK(gd_schedule(UINT64_MAX - 1, 0, 60, &start, &end) == GD_BOUNDS);
    CHECK(gd_schedule(0, UINT64_MAX, 60, &start, &end) == GD_BOUNDS);
    CHECK(gd_payload_ceiling_fps(40000000, 320, 240, 2) > 32.55);
    CHECK(gd_payload_ceiling_fps(80000000, 320, 240, 2) < 65.11);
    for (uint32_t fps = 1; fps <= 60; ++fps) {
        uint64_t previous = 0;
        for (uint64_t n = 0; n < 600; ++n) {
            CHECK(gd_schedule(0, n, fps, &start, &end) == GD_OK);
            CHECK(start == previous && end > start); previous = end;
        }
    }
}

static void indexed_dirty(void) {
    uint8_t palette_a[512] = {0}, palette_b[512] = {0};
    uint8_t indices_a[] = {1,2,1,2}, indices_b[] = {3,4,3,4};
    palette_a[2] = palette_b[6] = 0x12; palette_a[3] = palette_b[7] = 0x34;
    palette_a[4] = palette_b[8] = 0x56; palette_a[5] = palette_b[9] = 0x78;
    gd_pixel_view a = {indices_a,4,2,2,palette_a,512};
    gd_pixel_view b = {indices_b,4,2,2,palette_b,512};
    gd_rect rects[4]; gd_dirty_report report;
    const gd_dirty_config config = {2,2,1,1,GD_UPDATE_TILES,40000000,0,false};
    CHECK(gd_dirty_plan_views(&config, &a, &b, rects, 4, &report) == GD_OK);
    CHECK(report.changed_pixels == 0 && report.transmitted_pixels == 0 && report.count == 0);
    palette_b[7] ^= 1;
    CHECK(gd_dirty_plan_views(&config, &a, &b, rects, 4, &report) == GD_OK);
    CHECK(report.changed_pixels == 2 && report.transmitted_pixels == 2);
    b.palette_bytes = 511;
    CHECK(gd_dirty_plan_views(&config, &a, &b, rects, 4, &report) == GD_INVALID);
    b.palette_bytes = 512; b.bytes = 3;
    CHECK(gd_dirty_plan_views(&config, &a, &b, rects, 4, &report) == GD_BOUNDS);
}

static void window_sequences(void) {
    static uint32_t lcd[320 * 240];
    const uint16_t strip_sizes[] = {1,2,4,8,16,32,60,120,240};
    for (unsigned dimensions = 0; dimensions < 2; ++dimensions) {
        const uint16_t width = dimensions ? 17 : 320, height = dimensions ? 13 : 240;
        for (unsigned mode = 0; mode < 2; ++mode) {
            for (size_t sh = 0; sh < sizeof(strip_sizes)/sizeof(strip_sizes[0]); ++sh) {
                const uint16_t rows = strip_sizes[sh];
                const uint16_t count = (uint16_t)((height + rows - 1u) / rows);
                gd_window_sequence sequence;
                CHECK(gd_window_begin(&sequence, (gd_address_mode)mode, GD_UPDATE_FULL,
                                       width, height, count) == GD_OK);
                CHECK(!gd_window_complete(&sequence));
                gd_frame frame = {0}; gd_metrics metrics = {0};
                CHECK(gd_frame_begin(&frame, 1, 0, 7, count, (uint32_t)width * height, 0, true) == GD_OK);
                memset(lcd, 0, sizeof(lcd));
                gd_rect window = {0}; uint32_t cursor = 0, address_bytes = 0, payload_pixels = 0;
                for (uint16_t n = 0, y = 0; n < count; ++n) {
                    const uint16_t h = height - y < rows ? height - y : rows;
                    const gd_rect payload = {0, y, width, h}; gd_window_plan plan;
                    CHECK(gd_window_next(&sequence, n, payload, &plan) == GD_OK);
                    CHECK(plan.send_address == (!mode || !n));
                    if (plan.send_address) { window = plan.window; cursor = 0; address_bytes += 11; }
                    /* Independent LCD address-counter model. Reference is an
                     * absolute source-pixel identity, not a copied rectangle. */
                    for (uint32_t p = 0; p < (uint32_t)width * h; ++p) {
                        const uint32_t xout = window.x + cursor % window.w;
                        const uint32_t yout = window.y + cursor / window.w;
                        CHECK(cursor < (uint32_t)window.w * window.h && xout < width && yout < height);
                        CHECK(lcd[yout * width + xout] == 0);
                        lcd[yout * width + xout] = (uint32_t)y * width + p + 1u;
                        ++cursor; ++payload_pixels;
                    }
                    CHECK(gd_frame_submit(&frame, n, payload, width, height, 1u + n * 2u) == GD_OK);
                    CHECK(gd_frame_retire(&frame, n, 2u + n * 2u, true) == GD_OK);
                    y = (uint16_t)(y + h);
                }
                CHECK(gd_window_complete(&sequence));
                CHECK(address_bytes == (mode ? 11u : (uint32_t)count * 11u));
                CHECK(payload_pixels == (uint32_t)width * height);
                for (uint32_t p = 0; p < payload_pixels; ++p) CHECK(lcd[p] == p + 1u);
                CHECK(gd_frame_commit(&frame, &metrics) == GD_OK && metrics.completed_full_frames == 1);
            }
        }
    }
    gd_window_sequence s = {0}; gd_window_plan p;
    CHECK(!gd_window_complete(&s));
    CHECK(gd_window_begin(&s, GD_ADDRESS_FRAME_STREAM, GD_UPDATE_TILES, 320,240,15) == GD_INVALID);
    CHECK(gd_window_begin(&s, GD_ADDRESS_FRAME_STREAM, GD_UPDATE_FULL, 320,240,0) == GD_INVALID);
    CHECK(gd_window_begin(&s, GD_ADDRESS_FRAME_STREAM, GD_UPDATE_FULL, 320,240,241) == GD_INVALID);
    CHECK(gd_window_begin(&s, GD_ADDRESS_FRAME_STREAM, GD_UPDATE_FULL, 320,240,2) == GD_OK);
    const gd_window_sequence unchanged = s;
    CHECK(gd_window_next(&s, 1, (gd_rect){0,120,320,120}, &p) == GD_STALE);
    CHECK(gd_window_next(&s, 0, (gd_rect){0,0,319,120}, &p) == GD_INVALID);
    CHECK(gd_window_next(&s, 0, (gd_rect){0,1,320,120}, &p) == GD_INVALID);
    CHECK(gd_window_next(&s, 0, (gd_rect){0,0,320,240}, &p) == GD_INVALID);
    CHECK(gd_window_next(&s, 0, (gd_rect){1,0,320,120}, &p) == GD_BOUNDS);
    CHECK(memcmp(&s, &unchanged, sizeof(s)) == 0);
    CHECK(gd_window_next(&s, 0, (gd_rect){0,0,320,120}, &p) == GD_OK && p.send_address);
    CHECK(p.window.x == 0 && p.window.y == 0 && p.window.w == 320 && p.window.h == 240);
    CHECK(gd_window_next(&s, 0, (gd_rect){0,0,320,120}, &p) == GD_STALE);
    CHECK(gd_window_next(&s, 1, (gd_rect){0,119,320,120}, &p) == GD_INVALID);
    CHECK(gd_window_next(&s, 1, (gd_rect){0,120,320,119}, &p) == GD_INVALID);
    CHECK(!gd_window_complete(&s));
    CHECK(gd_window_next(&s, 1, (gd_rect){0,120,320,120}, &p) == GD_OK && !p.send_address);
    CHECK(gd_window_complete(&s));
    CHECK(gd_window_next(&s, 2, (gd_rect){0,0,320,240}, &p) == GD_STALE);
    /* A fresh full frame and a partial update both restart the LCD window;
     * no stale RAMWR cursor is inherited across a canceled/finished frame. */
    CHECK(gd_window_begin(&s, GD_ADDRESS_FRAME_STREAM, GD_UPDATE_FULL,320,240,1) == GD_OK);
    CHECK(gd_window_next(&s,0,(gd_rect){0,0,320,240},&p) == GD_OK && p.send_address);
    CHECK(gd_window_begin(&s, GD_ADDRESS_REGION, GD_UPDATE_TILES,320,240,1) == GD_OK);
    CHECK(gd_window_next(&s,0,(gd_rect){7,9,11,13},&p) == GD_OK && p.send_address);
    CHECK(p.window.x == 7 && p.window.y == 9 && p.window.w == 11 && p.window.h == 13);
    CHECK(gd_window_complete(&s));
}

int main(void) {
    ownership(); frame_accounting(); dirty_oracle(); pacing(); indexed_dirty(); window_sequences();
    printf("{\"suite\":\"display-functional-fault\",\"measurement_class\":\"host_functional\","
           "\"checks\":%u,\"status\":\"PASS\",\"physical_measurements\":0}\n", checks);
    return 0;
}
