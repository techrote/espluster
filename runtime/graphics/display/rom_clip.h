/* SPDX-License-Identifier: MIT */
#ifndef ESPL_GD_ROM_CLIP_H
#define ESPL_GD_ROM_CLIP_H
#include <stddef.h>
#include <stdint.h>
#include "gfx_contract.h"

/* Resident immutable assets. Offset/length tables permit independently encoded
 * frames; there are no raw host pointers or native structs on a transport wire.
 * reference_crc32 always covers expanded RGB565_BE display bytes. */
typedef struct {
    const char *id;
    const char *generator_identity;
    const char *source_identity;
    const char *manifest_sha256;
    uint16_t width, height;
    uint16_t frame_count;
    uint16_t pixel_format;
    uint16_t codec;
    uint32_t scene_generation, palette_generation;
    uint32_t decoded_frame_bytes;
    const uint8_t *palette_rgb565_be;
    const uint8_t *payload;
    size_t payload_bytes;
    const uint32_t *offsets;
    const uint32_t *lengths;
    const uint32_t *reference_crc32;
    const uint32_t *decoded_crc32;
    /* Offline exact count against preceding corpus frame, including wrap.
     * The first frame of each run is always a full initialization. */
    const uint32_t *changed_pixels_from_previous;
} gd_rom_clip;

/* Generated headers define gd_rom_clips[] and GD_ROM_CLIP_COUNT. Full source
 * SHA256 reference hashes remain in the corresponding generation receipt. */
#endif
