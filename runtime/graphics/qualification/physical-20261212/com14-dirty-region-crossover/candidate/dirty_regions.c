/* SPDX-License-Identifier: MIT */
#include "gfx_display.h"
#include <limits.h>
#include <string.h>

static uint16_t pixel(const gd_pixel_view *v, uint16_t x, uint16_t y) {
    const uint8_t *p;
    if (v->format == 1) p = v->data + (size_t)y * v->stride + (size_t)x * 2u;
    else p = v->palette + (size_t)v->data[(size_t)y * v->stride + x] * 2u;
    return (uint16_t)((uint16_t)p[0] * 256u + p[1]);
}

static bool changed(const gd_pixel_view *a, const gd_pixel_view *b,
                    uint16_t x, uint16_t y) {
    return pixel(a, x, y) != pixel(b, x, y);
}

/* Same immutable palette: equal indices imply equal RGB565. Unequal indices
 * still compare RGB565, so palette aliases preserve canonical equivalence. */
static bool same_index_row(const gd_pixel_view *a, const gd_pixel_view *b,
                           uint16_t y, uint16_t x, uint16_t width) {
    return a->format == 2 && b->format == 2 && a->palette == b->palette &&
           !memcmp(a->data + (size_t)y * a->stride + x,
                   b->data + (size_t)y * b->stride + x, width);
}

static bool append(gd_rect *r, size_t *n, size_t cap, gd_rect next, bool merge) {
    if (merge) {
        for (size_t i = 0; i < *n; ++i) {
            if (r[i].x == next.x && r[i].w == next.w &&
                (uint32_t)r[i].y + r[i].h == next.y) {
                r[i].h = (uint16_t)(r[i].h + next.h);
                return true;
            }
        }
    }
    if (*n == cap) return false;
    r[(*n)++] = next;
    return true;
}

static bool tile_changed(const gd_pixel_view *a, const gd_pixel_view *b,
                         uint16_t x, uint16_t y, uint16_t w, uint16_t h) {
    for (uint16_t yy = y; yy < (uint32_t)y + h; ++yy) {
        if (same_index_row(a, b, yy, x, w)) continue;
        for (uint16_t xx = x; xx < (uint32_t)x + w; ++xx)
            if (changed(a, b, xx, yy)) return true;
    }
    return false;
}

static uint64_t wire_ns(uint32_t pixels, size_t regions, uint32_t hz) {
    if (!hz) return 0;
    const uint64_t bytes = (uint64_t)pixels * 2u + (uint64_t)regions * 11u;
    return (bytes * UINT64_C(8000000000) + hz - 1u) / hz;
}

static void report_regions(const gd_dirty_config *c, const gd_rect *r,
                           gd_dirty_report *out) {
    out->transmitted_pixels = 0;
    for (size_t i = 0; i < out->count; ++i)
        out->transmitted_pixels += (uint32_t)r[i].w * r[i].h;
    out->command_bytes = (uint32_t)out->count * 11u;
    out->analytical_wire_ns = wire_ns(out->transmitted_pixels, out->count,
                                     c->requested_spi_hz);
}

static gd_result validate_view(const gd_pixel_view *v, uint16_t w, uint16_t h) {
    if (!v || !v->data || (v->format != 1 && v->format != 2)) return GD_INVALID;
    if (v->format == 2 && (!v->palette || v->palette_bytes != 512)) return GD_INVALID;
    const size_t row_bytes = (size_t)w * (v->format == 1 ? 2u : 1u);
    if (v->stride < row_bytes) return GD_INVALID;
    if (v->stride > (SIZE_MAX - row_bytes) / h) return GD_BOUNDS;
    const size_t required = (size_t)(h - 1u) * v->stride + row_bytes;
    return v->bytes < required ? GD_BOUNDS : GD_OK;
}

gd_result gd_dirty_plan_views(const gd_dirty_config *c,
                             const gd_pixel_view *prev,
                             const gd_pixel_view *cur,
                             gd_rect *r, size_t cap, gd_dirty_report *out) {
    if (!c || !cur || !r || !out || !cap || cap > GD_MAX_REGIONS ||
        !c->width || !c->height || c->width > 4096u || c->height > 4096u ||
        c->mode < GD_UPDATE_FULL || c->mode > GD_UPDATE_ROW_BOUNDS)
        return GD_INVALID;
    if ((c->mode == GD_UPDATE_TILES || c->mode == GD_UPDATE_MERGED_TILES) &&
        (!c->tile_width || !c->tile_height)) return GD_INVALID;
    gd_result valid = validate_view(cur, c->width, c->height);
    if (valid != GD_OK) return valid;
    if (prev && (valid = validate_view(prev, c->width, c->height)) != GD_OK) return valid;
    memset(out, 0, sizeof(*out));
    out->reference_missing = prev == NULL;
    const uint32_t pixels = (uint32_t)c->width * c->height;
    if (!prev) out->changed_pixels = pixels;
    else {
        for (uint16_t y = 0; y < c->height; ++y) {
            if (same_index_row(prev, cur, y, 0, c->width)) continue;
            for (uint16_t x = 0; x < c->width; ++x)
                if (changed(prev, cur, x, y)) ++out->changed_pixels;
        }
    }
    if (!prev || c->mode == GD_UPDATE_FULL) goto full;
    if (!out->changed_pixels) return GD_OK;
    if (c->mode == GD_UPDATE_SCANLINES || c->mode == GD_UPDATE_ROW_BOUNDS) {
        for (uint16_t y = 0; y < c->height; ++y) {
            if (same_index_row(prev, cur, y, 0, c->width)) continue;
            uint16_t first = c->width, last = 0;
            for (uint16_t x = 0; x < c->width; ++x) {
                if (!changed(prev, cur, x, y)) continue;
                if (first == c->width) first = x;
                last = x;
            }
            if (first == c->width) continue;
            gd_rect next = {first, y, (uint16_t)(last - first + 1u), 1};
            if (c->mode == GD_UPDATE_SCANLINES) { next.x = 0; next.w = c->width; }
            if (!append(r, &out->count, cap, next, true)) goto fallback;
        }
    } else {
        for (uint32_t y = 0; y < c->height; y += c->tile_height) {
            const uint16_t h = (uint16_t)((y + c->tile_height > c->height) ?
                                          c->height - y : c->tile_height);
            for (uint32_t x = 0; x < c->width;) {
                const uint16_t w = (uint16_t)((x + c->tile_width > c->width) ?
                                              c->width - x : c->tile_width);
                if (!tile_changed(prev, cur, (uint16_t)x,
                                  (uint16_t)y, w, h)) { x += w; continue; }
                gd_rect next = {(uint16_t)x, (uint16_t)y, w, h};
                x += w;
                if (c->mode == GD_UPDATE_MERGED_TILES) {
                    while (x < c->width) {
                        const uint16_t ww = (uint16_t)((x + c->tile_width > c->width) ?
                                                       c->width - x : c->tile_width);
                        if (!tile_changed(prev, cur, (uint16_t)x,
                                          (uint16_t)y, ww, h)) break;
                        next.w = (uint16_t)(next.w + ww); x += ww;
                    }
                }
                if (!append(r, &out->count, cap, next,
                            c->mode == GD_UPDATE_MERGED_TILES)) goto fallback;
            }
        }
    }
    report_regions(c, r, out);
    if (c->adaptive_full) {
        const uint64_t part = out->analytical_wire_ns +
                             (uint64_t)out->count * c->region_setup_us * 1000u;
        const uint64_t whole = wire_ns(pixels, 1, c->requested_spi_hz) +
                               (uint64_t)c->region_setup_us * 1000u;
        if ((c->requested_spi_hz && part >= whole) ||
            (!c->requested_spi_hz &&
             (uint64_t)out->transmitted_pixels * 2u + out->command_bytes >=
             (uint64_t)pixels * 2u + 11u)) goto fallback;
    }
    return GD_OK;
fallback:
    out->fell_back_full = true;
full:
    r[0] = (gd_rect){0, 0, c->width, c->height}; out->count = 1;
    report_regions(c, r, out);
    return GD_OK;
}

gd_result gd_dirty_plan(const gd_dirty_config *c,
                       const uint8_t *prev, size_t prev_size,
                       const uint8_t *cur, size_t cur_size,
                       size_t stride, gd_rect *r, size_t cap,
                       gd_dirty_report *out) {
    const gd_pixel_view a = {prev, prev_size, stride, 1, NULL, 0};
    const gd_pixel_view b = {cur, cur_size, stride, 1, NULL, 0};
    return gd_dirty_plan_views(c, prev ? &a : NULL, &b, r, cap, out);
}
