/* SPDX-License-Identifier: MIT
 * Compile with -DGFX_EMBEDDED_CLIP_HEADER='"absolute/generated/header.h"'.
 * Independent target-decoder verification of the actual generated C assets.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rom_clip.h"
#include "gfx_codecs.h"
#include GFX_EMBEDDED_CLIP_HEADER

static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { \
    fprintf(stderr, "ROM verification failure line %d: %s\n", __LINE__, #x); return 1; \
} } while (0)

int main(void) {
    unsigned frames = 0;
    for (size_t c = 0; c < GD_ROM_CLIP_COUNT; ++c) {
        const gd_rom_clip *clip = &gd_rom_clips[c];
        const size_t display_bytes = (size_t)clip->width * clip->height * 2u;
        CHECK(clip->width && clip->height && clip->frame_count && display_bytes < 64u * 1024u * 1024u);
        uint8_t *decoded = malloc(clip->decoded_frame_bytes);
        uint8_t *wire = malloc(display_bytes), *previous = malloc(display_bytes);
        CHECK(decoded && wire && previous);
        for (uint32_t f = 0; f <= clip->frame_count; ++f) {
            const uint32_t index = f % clip->frame_count;
            CHECK(clip->offsets[index] <= clip->payload_bytes);
            CHECK(clip->lengths[index] <= clip->payload_bytes - clip->offsets[index]);
            size_t written = 0;
            CHECK(gfx_codec_decode(clip->codec, clip->payload + clip->offsets[index], clip->lengths[index],
                                   decoded, clip->decoded_frame_bytes, clip->decoded_frame_bytes,
                                   NULL, 0, &written) == GFX_CODEC_OK);
            CHECK(written == clip->decoded_frame_bytes);
            CHECK(gfx_codec_crc32(decoded, written) == clip->decoded_crc32[index]);
            if (clip->pixel_format == GFX_INDEX8) {
                CHECK(clip->palette_rgb565_be && written * 2u == display_bytes);
                for (size_t i = 0; i < written; ++i) {
                    wire[2u * i] = clip->palette_rgb565_be[2u * decoded[i]];
                    wire[2u * i + 1u] = clip->palette_rgb565_be[2u * decoded[i] + 1u];
                }
            } else {
                CHECK(clip->pixel_format == GFX_RGB565_BE && written == display_bytes);
                memcpy(wire, decoded, display_bytes);
            }
            CHECK(gfx_codec_crc32(wire, display_bytes) == clip->reference_crc32[index]);
            if (f) {
                uint32_t changed = 0;
                for (size_t i = 0; i < display_bytes; i += 2)
                    if (wire[i] != previous[i] || wire[i + 1] != previous[i + 1]) ++changed;
                CHECK(changed == clip->changed_pixels_from_previous[index]);
            }
            memcpy(previous, wire, display_bytes);
            wire[(index * 197u) % display_bytes] ^= 1u;
            CHECK(gfx_codec_crc32(wire, display_bytes) != clip->reference_crc32[index]);
            ++frames;
        }
        free(decoded); free(wire); free(previous);
    }
    printf("{\"suite\":\"rom-clip-exact-decoder\",\"status\":\"PASS\",\"measurement_class\":\"host_functional\","
           "\"clips\":%u,\"frames_including_wrap\":%u,\"checks\":%u,\"physical_measurements\":0}\n",
           (unsigned)GD_ROM_CLIP_COUNT, frames, checks);
    return 0;
}
