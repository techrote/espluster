#ifndef ESPL_GFX_TEMPORAL_H
#define ESPL_GFX_TEMPORAL_H
#include "gfx_codecs.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    uint32_t scene_generation, palette_generation, cancellation_generation;
    uint32_t frame_index, crc32;
    size_t decoded_bytes;
    bool valid;
} gfx_temporal_state;

/* Zero-initialize state before its first use. No buffer ownership is acquired
 * by this metadata helper. Caller retains its
 * last verified previous frame until synchronous decode returns, and separately
 * retires any DMA borrow before swapping/reusing it. A discontinuity, bad CRC,
 * corrupt/truncated frame, or any failure invalidates this dependency chain.
 * Only a non-XOR frame can recover. Keyframes may seek to any frame_index.
 * base_crc is the expected previous decoded-frame CRC for an XOR frame.
 */
enum gfx_codec_status gfx_temporal_decode(gfx_temporal_state *state,
    uint32_t scene, uint32_t palette, uint32_t cancellation, uint32_t frame_index,
    unsigned codec, uint32_t base_crc, uint32_t expected_crc,
    const uint8_t *src, size_t src_bytes, uint8_t *dst, size_t dst_capacity,
    size_t expected_bytes, const uint8_t *previous, size_t previous_bytes,
    size_t *written);
#ifdef __cplusplus
}
#endif
#endif
