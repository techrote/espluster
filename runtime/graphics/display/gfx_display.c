/* SPDX-License-Identifier: MIT */
#include "gfx_display.h"
#include <limits.h>
#include <string.h>

gd_result gd_window_begin(gd_window_sequence *s, gd_address_mode mode,
                          gd_update_mode update, uint16_t w, uint16_t h,
                          uint16_t regions) {
    if (!s || !w || !h || regions > GD_MAX_REGIONS ||
        (mode != GD_ADDRESS_REGION && mode != GD_ADDRESS_FRAME_STREAM) ||
        update < GD_UPDATE_FULL || update > GD_UPDATE_ROW_BOUNDS ||
        (mode == GD_ADDRESS_FRAME_STREAM &&
         (update != GD_UPDATE_FULL || !regions || regions > h))) return GD_INVALID;
    *s = (gd_window_sequence){mode, w, h, regions, 0, 0};
    return GD_OK;
}

gd_result gd_window_next(gd_window_sequence *s, uint16_t region,
                         gd_rect p, gd_window_plan *plan) {
    if (!s || !plan || !s->width || !s->height ||
        (s->mode != GD_ADDRESS_REGION && s->mode != GD_ADDRESS_FRAME_STREAM)) return GD_INVALID;
    if (region != s->next_region || region >= s->expected_regions) return GD_STALE;
    if (!p.w || !p.h || (uint32_t)p.x + p.w > s->width ||
        (uint32_t)p.y + p.h > s->height) return GD_BOUNDS;
    const uint32_t end = (uint32_t)p.y + p.h;
    if (s->mode == GD_ADDRESS_FRAME_STREAM &&
        (p.x || p.w != s->width || p.y != s->next_y ||
         ((region + 1u == s->expected_regions) != (end == s->height)))) return GD_INVALID;
    *plan = (gd_window_plan){s->mode == GD_ADDRESS_REGION || region == 0,
        s->mode == GD_ADDRESS_FRAME_STREAM ? (gd_rect){0, 0, s->width, s->height} : p};
    ++s->next_region;
    if (s->mode == GD_ADDRESS_FRAME_STREAM) s->next_y = (uint16_t)end;
    return GD_OK;
}

bool gd_window_complete(const gd_window_sequence *s) {
    return s && s->width && s->height &&
        (s->mode == GD_ADDRESS_REGION || s->mode == GD_ADDRESS_FRAME_STREAM) &&
        s->next_region == s->expected_regions &&
        (s->mode != GD_ADDRESS_FRAME_STREAM || s->next_y == s->height);
}

static gd_buffer *lookup(gd_pool *p, gd_lease l) {
    if (!p || l.slot >= p->count) return NULL;
    gd_buffer *b = &p->slots[l.slot];
    return b->generation == l.generation && l.generation ? b : NULL;
}

gd_result gd_pool_init(gd_pool *p, uint8_t n, const size_t *capacity) {
    if (!p || !capacity || !n || n > GD_MAX_BUFFERS) return GD_INVALID;
    for (uint8_t i = 0; i < n; ++i) if (!capacity[i]) return GD_INVALID;
    memset(p, 0, sizeof(*p));
    p->count = n;
    for (uint8_t i = 0; i < n; ++i) p->slots[i].capacity = capacity[i];
    return GD_OK;
}

gd_result gd_acquire(gd_pool *p, uint32_t frame, gd_lease *l) {
    if (!p || !l) return GD_INVALID;
    for (uint8_t i = 0; i < p->count; ++i) {
        gd_buffer *b = &p->slots[i];
        if (b->state != GD_FREE) continue;
        /* Never wrap a live handle generation. Exhausting 2^32 leases on a
         * slot requires explicit pool recreation after complete retirement. */
        if (b->generation == UINT32_MAX) continue;
        const size_t capacity = b->capacity;
        const uint32_t generation = b->generation + 1u;
        memset(b, 0, sizeof(*b));
        b->capacity = capacity;
        b->generation = generation;
        b->frame_index = frame;
        b->state = GD_FILLING;
        l->slot = i; l->generation = generation;
        return GD_OK;
    }
    return GD_BUSY;
}

gd_result gd_publish(gd_pool *p, gd_lease l, size_t bytes) {
    gd_buffer *b = lookup(p, l);
    if (!b) return GD_STALE;
    if (b->state != GD_FILLING) return GD_BUSY;
    if (!bytes || bytes > b->capacity) return GD_BOUNDS;
    b->used = bytes; b->state = GD_READY;
    return GD_OK;
}

gd_result gd_borrow(gd_pool *p, gd_lease l, uint8_t required,
                    uint64_t now, uint64_t timeout) {
    gd_buffer *b = lookup(p, l);
    if (!b) return GD_STALE;
    if (b->state != GD_READY) return GD_BUSY;
    if (!required || required > GD_MAX_TRANSACTIONS || !timeout ||
        now > UINT64_MAX - timeout) return GD_INVALID;
    b->required_transactions = required;
    b->deadline_us = now + timeout;
    b->state = GD_BORROWED;
    return GD_OK;
}

gd_result gd_accepted(gd_pool *p, gd_lease l, uint8_t t) {
    gd_buffer *b = lookup(p, l);
    if (!b) return GD_STALE;
    if (b->state != GD_BORROWED || b->submission_closed) return GD_BUSY;
    if (t >= b->required_transactions) return GD_BOUNDS;
    const uint16_t bit = (uint16_t)(1u << t);
    if (b->accepted_mask & bit) return GD_DUPLICATE;
    b->accepted_mask |= bit;
    return GD_OK;
}

static void maybe_retired(gd_buffer *b) {
    if (b->submission_closed && b->retired_mask == b->accepted_mask)
        b->state = GD_RETIRED;
}

gd_result gd_submission_end(gd_pool *p, gd_lease l, bool success) {
    gd_buffer *b = lookup(p, l);
    if (!b) return GD_STALE;
    if (b->submission_closed || (b->state != GD_BORROWED &&
        b->state != GD_QUARANTINED)) return GD_BUSY;
    const uint16_t expected = (uint16_t)((1u << b->required_transactions) - 1u);
    b->submission_closed = true;
    if (!success || b->accepted_mask != expected) {
        b->failed = true; b->state = GD_QUARANTINED;
    }
    maybe_retired(b);
    return b->failed ? GD_FAULT : GD_OK;
}

gd_result gd_retire(gd_pool *p, gd_lease l, uint8_t t) {
    gd_buffer *b = lookup(p, l);
    if (!b) { if (p) ++p->stale_completions; return GD_STALE; }
    if (t >= b->required_transactions) return GD_BOUNDS;
    const uint16_t bit = (uint16_t)(1u << t);
    if (!(b->accepted_mask & bit)) return GD_INVALID;
    if (b->retired_mask & bit) { ++p->duplicate_completions; return GD_DUPLICATE; }
    if (b->state != GD_BORROWED && b->state != GD_QUARANTINED) return GD_BUSY;
    b->retired_mask |= bit;
    maybe_retired(b);
    return GD_OK;
}

gd_result gd_cancel(gd_pool *p, gd_lease l) {
    gd_buffer *b = lookup(p, l);
    if (!b) return GD_STALE;
    if (b->state == GD_FREE || b->state == GD_RETIRED) return GD_BUSY;
    b->failed = true;
    b->submission_closed = true;
    b->state = GD_QUARANTINED;
    maybe_retired(b);
    return GD_OK;
}

gd_result gd_release(gd_pool *p, gd_lease l) {
    gd_buffer *b = lookup(p, l);
    if (!b) return GD_STALE;
    if (b->state != GD_RETIRED && b->state != GD_FILLING && b->state != GD_READY)
        return GD_BUSY;
    if (b->accepted_mask != b->retired_mask) return GD_BUSY;
    b->state = GD_FREE;
    return GD_OK;
}

uint8_t gd_expire(gd_pool *p, uint64_t now) {
    if (!p) return 0;
    uint8_t expired = 0;
    for (uint8_t i = 0; i < p->count; ++i) {
        gd_buffer *b = &p->slots[i];
        if (b->state == GD_BORROWED && now >= b->deadline_us) {
            b->failed = true; b->state = GD_QUARANTINED;
            b->submission_closed = true;
            ++p->timeouts; ++expired;
            maybe_retired(b);
        }
    }
    return expired;
}

bool gd_pool_reusable(const gd_pool *p) {
    if (!p) return false;
    for (uint8_t i = 0; i < p->count; ++i)
        if (p->slots[i].state != GD_FREE) return false;
    return true;
}

static bool has(const uint64_t *bits, uint16_t n) {
    return (bits[n / 64u] & (UINT64_C(1) << (n % 64u))) != 0;
}
static void set(uint64_t *bits, uint16_t n) {
    bits[n / 64u] |= UINT64_C(1) << (n % 64u);
}

gd_result gd_frame_begin(gd_frame *f, uint32_t gen, uint32_t index,
                         uint32_t crc, uint16_t regions, uint32_t pixels,
                         uint64_t intended, bool full) {
    if (!f || !gen || regions > GD_MAX_REGIONS || !pixels ||
        (full && !regions)) return GD_INVALID;
    if (f->active) return GD_BUSY;
    memset(f, 0, sizeof(*f));
    f->sequence_generation = gen; f->frame_index = index;
    f->content_crc32 = crc; f->expected_regions = regions;
    f->expected_pixels = pixels; f->intended_us = intended;
    f->full_frame = full; f->active = true;
    return GD_OK;
}

gd_result gd_frame_submit(gd_frame *f, uint16_t region, gd_rect rect,
                          uint16_t width, uint16_t height, uint64_t now) {
    if (!f || !f->active || f->failed) return GD_INVALID;
    const uint32_t pixels = (uint32_t)rect.w * rect.h;
    if (!width || !height || (uint32_t)width * height != f->expected_pixels ||
        !rect.w || !rect.h || (uint32_t)rect.x + rect.w > width ||
        (uint32_t)rect.y + rect.h > height ||
        (f->submitted_regions && (f->width != width || f->height != height))) return GD_BOUNDS;
    if (region < f->expected_regions && has(f->submitted, region)) return GD_DUPLICATE;
    if (region >= f->expected_regions || !pixels ||
        pixels > f->expected_pixels - f->transmitted_pixels) return GD_BOUNDS;
    for (uint16_t i = 0; i < f->expected_regions; ++i) {
        if (!has(f->submitted, i)) continue;
        const gd_rect prior = f->region_rects[i];
        if (rect.x < (uint32_t)prior.x + prior.w && prior.x < (uint32_t)rect.x + rect.w &&
            rect.y < (uint32_t)prior.y + prior.h && prior.y < (uint32_t)rect.y + rect.h)
            return GD_BOUNDS;
    }
    if (!f->submitted_regions) f->first_submit_us = now;
    f->width = width; f->height = height; f->region_rects[region] = rect;
    f->region_pixels[region] = pixels;
    set(f->submitted, region); ++f->submitted_regions;
    f->transmitted_pixels += pixels;
    return GD_OK;
}

gd_result gd_frame_retire(gd_frame *f, uint16_t region, uint64_t now,
                          bool integrity_ok) {
    if (!f || !f->active) return GD_INVALID;
    if (region >= f->expected_regions) return GD_BOUNDS;
    if (!has(f->submitted, region)) return GD_INVALID;
    if (has(f->retired, region)) return GD_DUPLICATE;
    if (now < f->first_submit_us) return GD_INVALID;
    set(f->retired, region); ++f->retired_regions;
    f->retired_pixels += f->region_pixels[region];
    if (now > f->last_retire_us) f->last_retire_us = now;
    if (!integrity_ok) f->failed = true;
    return integrity_ok ? GD_OK : GD_FAULT;
}

gd_result gd_frame_commit(gd_frame *f, gd_metrics *m) {
    if (!f || !m || !f->active) return GD_INVALID;
    if (f->failed) return GD_FAULT;
    if (f->retired_regions != f->expected_regions ||
        f->submitted_regions != f->expected_regions ||
        f->retired_pixels != f->transmitted_pixels ||
        (f->full_frame && f->retired_pixels != f->expected_pixels)) return GD_INCOMPLETE;
    if (m->have_previous && f->sequence_generation == m->last_generation &&
        f->frame_index < m->last_frame_index) return GD_STALE;
    const bool same_id = m->have_previous &&
        f->sequence_generation == m->last_generation && f->frame_index == m->last_frame_index;
    const bool same_content = m->have_previous && f->content_crc32 == m->last_crc32;
    if (same_id && !same_content) return GD_FAULT;
    if (!f->expected_regions && !same_content) return GD_FAULT;
    if (f->expected_regions) ++m->completed_transfers;
    if (f->full_frame) ++m->completed_full_frames;
    if (!f->expected_regions || same_content || same_id) ++m->repeated_frames;
    else ++m->distinct_frames;
    if (m->have_previous && f->sequence_generation == m->last_generation &&
        f->frame_index > m->last_frame_index + (uint64_t)1u)
        m->dropped_frames += f->frame_index - (uint64_t)m->last_frame_index - 1u;
    if (f->intended_us && f->last_retire_us > f->intended_us) ++m->missed_deadlines;
    m->transmitted_pixels += f->transmitted_pixels;
    m->last_generation = f->sequence_generation; m->last_frame_index = f->frame_index;
    m->last_crc32 = f->content_crc32; m->have_previous = true;
    if (f->expected_regions) m->previous_retire_us = f->last_retire_us;
    f->active = false;
    return GD_OK;
}

void gd_frame_fail(gd_frame *f, gd_metrics *m) {
    if (!f || !m || !f->active) return;
    f->active = false; f->failed = true; ++m->failed_frames;
}

gd_result gd_schedule(uint64_t epoch, uint64_t ordinal, uint32_t fps,
                      uint64_t *start, uint64_t *deadline) {
    if (!start || !deadline || fps > 1000000u) return GD_INVALID;
    if (!fps) { *start = epoch; *deadline = epoch; return GD_OK; }
    if (ordinal >= UINT64_MAX / UINT64_C(1000000)) return GD_BOUNDS;
    const uint64_t offset = ordinal * UINT64_C(1000000) / fps;
    const uint64_t end = (ordinal + 1u) * UINT64_C(1000000) / fps;
    if (epoch > UINT64_MAX - end) return GD_BOUNDS;
    *start = epoch + offset; *deadline = epoch + end;
    return GD_OK;
}

double gd_payload_ceiling_fps(uint32_t hz, uint16_t w, uint16_t h, uint8_t bpp) {
    if (!hz || !w || !h || !bpp) return 0.0;
    return (double)hz / ((double)w * h * bpp * 8.0);
}

const char *gd_state_name(gd_buffer_state s) {
    switch (s) {
        case GD_FREE: return "free"; case GD_FILLING: return "filling";
        case GD_READY: return "ready"; case GD_BORROWED: return "borrowed";
        case GD_QUARANTINED: return "quarantined"; case GD_RETIRED: return "retired";
        default: return "invalid";
    }
}
