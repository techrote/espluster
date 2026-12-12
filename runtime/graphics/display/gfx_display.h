/* SPDX-License-Identifier: MIT
 * ESPluster graphics lab: portable display ownership and measurement contract.
 * This is a foreground-only state machine. ISR code must post completion
 * records; it must not mutate these structures concurrently.
 */
#ifndef ESPL_GFX_DISPLAY_H
#define ESPL_GFX_DISPLAY_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GD_MAX_BUFFERS 3u
#define GD_MAX_TRANSACTIONS 16u
#define GD_MAX_REGIONS 512u

typedef enum {
    GD_OK = 0, GD_INVALID = -1, GD_BUSY = -2, GD_STALE = -3,
    GD_DUPLICATE = -4, GD_BOUNDS = -5, GD_TIMEOUT = -6,
    GD_FAULT = -7, GD_INCOMPLETE = -8, GD_EXHAUSTED = -9
} gd_result;

typedef enum {
    GD_FREE = 0, GD_FILLING, GD_READY, GD_BORROWED,
    GD_QUARANTINED, GD_RETIRED
} gd_buffer_state;

typedef struct { uint8_t slot; uint32_t generation; } gd_lease;

typedef struct {
    gd_buffer_state state;
    uint32_t generation;
    uint32_t frame_index;
    size_t capacity;
    size_t used;
    uint16_t accepted_mask;
    uint16_t retired_mask;
    uint8_t required_transactions;
    bool submission_closed;
    bool failed;
    uint64_t deadline_us;
} gd_buffer;

typedef struct {
    gd_buffer slots[GD_MAX_BUFFERS];
    uint8_t count;
    uint32_t timeouts;
    uint32_t stale_completions;
    uint32_t duplicate_completions;
} gd_pool;

/* capacities describe caller-owned allocations; the pool never frees memory. */
gd_result gd_pool_init(gd_pool *pool, uint8_t count, const size_t *capacities);
gd_result gd_acquire(gd_pool *pool, uint32_t frame_index, gd_lease *lease);
gd_result gd_publish(gd_pool *pool, gd_lease lease, size_t bytes);
gd_result gd_borrow(gd_pool *pool, gd_lease lease, uint8_t required,
                    uint64_t now_us, uint64_t timeout_us);
/* Call after a descriptor has been accepted by the driver. No buffer may be
 * mutated after gd_borrow, including during a partially accepted submission. */
gd_result gd_accepted(gd_pool *pool, gd_lease lease, uint8_t transaction);
gd_result gd_submission_end(gd_pool *pool, gd_lease lease, bool success);
/* A late completion is valid retirement proof for its exact lease. A timeout
 * or cancellation is never retirement proof. Each descriptor retires once. */
gd_result gd_retire(gd_pool *pool, gd_lease lease, uint8_t transaction);
gd_result gd_cancel(gd_pool *pool, gd_lease lease);
gd_result gd_release(gd_pool *pool, gd_lease lease);
uint8_t gd_expire(gd_pool *pool, uint64_t now_us);
bool gd_pool_reusable(const gd_pool *pool);

typedef struct { uint16_t x, y, w, h; } gd_rect;
typedef enum {
    GD_UPDATE_FULL = 0, GD_UPDATE_SCANLINES = 1,
    GD_UPDATE_TILES = 2, GD_UPDATE_MERGED_TILES = 3,
    GD_UPDATE_ROW_BOUNDS = 4
} gd_update_mode;

typedef enum { GD_ADDRESS_REGION = 0, GD_ADDRESS_FRAME_STREAM = 1 } gd_address_mode;
typedef struct {
    gd_address_mode mode;
    uint16_t width, height, expected_regions, next_region, next_y;
} gd_window_sequence;
typedef struct { bool send_address; gd_rect window; } gd_window_plan;

/* FRAME_STREAM is an experimental full-update-only LCD RAMWR progression.
 * Every payload must be a full-width strip, in exact increasing y order.
 * Only the first plan carries CASET/RASET/RAMWR for the complete frame.
 * This validates command geometry, not the panel's behavior across CS gaps.
 * On any invalid plan the sequence is unchanged; after a driver failure the
 * caller must stop and drain, then begin a new sequence with a fresh window. */
gd_result gd_window_begin(gd_window_sequence *sequence, gd_address_mode mode,
                          gd_update_mode update, uint16_t width, uint16_t height,
                          uint16_t regions);
gd_result gd_window_next(gd_window_sequence *sequence, uint16_t region,
                         gd_rect payload, gd_window_plan *plan);
bool gd_window_complete(const gd_window_sequence *sequence);

typedef struct {
    uint16_t width, height;
    uint16_t tile_width, tile_height;
    gd_update_mode mode;
    uint32_t requested_spi_hz;
    /* Fixed software/driver cost per region, measured independently. Zero
     * means compare payload+command bytes only; it is not a timing claim. */
    uint32_t region_setup_us;
    bool adaptive_full;
} gd_dirty_config;

typedef struct {
    uint32_t changed_pixels;
    uint32_t transmitted_pixels;
    uint32_t command_bytes;
    size_t count;
    bool fell_back_full;
    bool reference_missing;
    uint64_t analytical_wire_ns;
} gd_dirty_report;

typedef struct {
    const uint8_t *data;
    size_t bytes;
    size_t stride;
    /* 1: RGB565_BE; 2: INDEX8. Indexed palettes contain exactly 512 bytes
     * of RGB565_BE entries. A NULL view pointer means no previous image. */
    uint8_t format;
    const uint8_t *palette;
    size_t palette_bytes;
} gd_pixel_view;

/* Equivalent planner over prepared raw/indexed resident images. Comparing
 * expanded palette values keeps changed-pixel accounting exact even when
 * indices or palettes differ, without two full RGB565 staging allocations. */
gd_result gd_dirty_plan_views(const gd_dirty_config *config,
                             const gd_pixel_view *previous,
                             const gd_pixel_view *current,
                             gd_rect *rects, size_t capacity,
                             gd_dirty_report *report);

/* Both images are RGB565_BE, with byte stride >= width*2. No integer pixel
 * aliasing/alignment assumptions. previous may be NULL for the first frame.
 * Output rectangles do not overlap, fit bounds, and preserve unchanged GRAM.
 * Capacity overflow conservatively becomes a full-frame region. */
gd_result gd_dirty_plan(const gd_dirty_config *config,
                       const uint8_t *previous, size_t previous_size,
                       const uint8_t *current, size_t current_size,
                       size_t stride, gd_rect *rects, size_t capacity,
                       gd_dirty_report *report);

typedef struct {
    uint32_t sequence_generation;
    uint32_t frame_index;
    uint32_t content_crc32;
    uint16_t expected_regions;
    uint16_t submitted_regions;
    uint16_t retired_regions;
    uint32_t expected_pixels;
    uint32_t transmitted_pixels;
    uint32_t retired_pixels;
    uint64_t submitted[GD_MAX_REGIONS / 64u];
    uint64_t retired[GD_MAX_REGIONS / 64u];
    uint32_t region_pixels[GD_MAX_REGIONS];
    gd_rect region_rects[GD_MAX_REGIONS];
    uint16_t width, height;
    uint64_t intended_us;
    uint64_t first_submit_us;
    uint64_t last_retire_us;
    bool active;
    bool failed;
    bool full_frame;
} gd_frame;

typedef struct {
    uint64_t completed_transfers;
    uint64_t completed_full_frames;
    uint64_t distinct_frames;
    uint64_t repeated_frames;
    uint64_t dropped_frames;
    uint64_t missed_deadlines;
    uint64_t failed_frames;
    uint64_t transmitted_pixels;
    uint64_t previous_retire_us;
    uint32_t last_generation;
    uint32_t last_frame_index;
    uint32_t last_crc32;
    bool have_previous;
} gd_metrics;

/* Zero-initialize a frame before its first use (for example gd_frame f = {0}).
 * begin reads active and returns GD_BUSY without changing an active frame;
 * it is not an initializer for indeterminate automatic storage. Commit/fail
 * closes frame accounting, but caller-owned DMA loans still require their
 * independent retirement proof before any borrowed buffer can be reused. */
gd_result gd_frame_begin(gd_frame *frame, uint32_t generation,
                         uint32_t index, uint32_t crc32,
                         uint16_t regions, uint32_t pixels,
                         uint64_t intended_us, bool full_frame);
/* Regions must be bounded and pairwise disjoint. A claimed complete frame
 * therefore cannot be manufactured by submitting the same half twice. */
gd_result gd_frame_submit(gd_frame *frame, uint16_t region, gd_rect rect,
                          uint16_t width, uint16_t height, uint64_t now_us);
gd_result gd_frame_retire(gd_frame *frame, uint16_t region,
                          uint64_t now_us, bool integrity_ok);
gd_result gd_frame_commit(gd_frame *frame, gd_metrics *metrics);
void gd_frame_fail(gd_frame *frame, gd_metrics *metrics);

/* Integer-rational deadlines avoid accumulating rounded per-frame periods.
 * fps==0 is uncapped: both timestamps equal epoch_us. */
gd_result gd_schedule(uint64_t epoch_us, uint64_t ordinal, uint32_t fps,
                      uint64_t *start_us, uint64_t *deadline_us);
double gd_payload_ceiling_fps(uint32_t clock_hz, uint16_t width,
                             uint16_t height, uint8_t bytes_per_pixel);
const char *gd_state_name(gd_buffer_state state);
#endif
