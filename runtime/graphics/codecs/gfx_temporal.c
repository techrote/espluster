#include "gfx_temporal.h"

enum gfx_codec_status gfx_temporal_decode(gfx_temporal_state *s,
    uint32_t scene, uint32_t palette, uint32_t cancellation, uint32_t index,
    unsigned codec, uint32_t base_crc, uint32_t expected_crc,
    const uint8_t *src, size_t n, uint8_t *dst, size_t cap, size_t want,
    const uint8_t *previous, size_t pn, size_t *written) {
    if (written) *written = 0;
    if (!s) return GFX_CODEC_BAD_ARGUMENT;
    bool chain_ok = s->valid;
    s->valid = false;
    if (!scene || !cancellation || !written) return GFX_CODEC_BAD_ARGUMENT;
    if (codec == GFX_CODEC_XOR_PACKBITS) {
        if (!chain_ok || s->scene_generation != scene || s->palette_generation != palette ||
            s->cancellation_generation != cancellation || s->frame_index == UINT32_MAX ||
            index != s->frame_index + 1 || s->decoded_bytes != want ||
            s->crc32 != base_crc || pn != want || (!previous && pn) ||
            gfx_codec_crc32(previous, pn) != base_crc) return GFX_CODEC_CORRUPT;
    } else if (base_crc || previous || pn) return GFX_CODEC_BAD_ARGUMENT;
    enum gfx_codec_status st = gfx_codec_decode(codec, src, n, dst, cap, want, previous, pn, written);
    if (st != GFX_CODEC_OK) return st;
    if (gfx_codec_crc32(dst, want) != expected_crc) {
        *written = 0;
        return GFX_CODEC_CORRUPT;
    }
    s->scene_generation = scene;
    s->palette_generation = palette;
    s->cancellation_generation = cancellation;
    s->frame_index = index;
    s->crc32 = expected_crc;
    s->decoded_bytes = want;
    s->valid = true;
    return GFX_CODEC_OK;
}
