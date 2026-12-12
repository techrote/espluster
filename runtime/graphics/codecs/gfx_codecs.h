#ifndef ESPL_GFX_CODECS_H
#define ESPL_GFX_CODECS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Pixel format is a separate contract. These codecs preserve opaque bytes. */
enum gfx_codec_id {
    GFX_CODEC_RAW = 0,
    GFX_CODEC_RLE8 = 1,
    GFX_CODEC_RLE16 = 2,
    GFX_CODEC_PACKBITS = 3,
    GFX_CODEC_LZ4_BLOCK = 4,
    GFX_CODEC_XOR_PACKBITS = 5
};

enum gfx_codec_status {
    GFX_CODEC_OK = 0,
    GFX_CODEC_BAD_ARGUMENT = 1,
    GFX_CODEC_TRUNCATED = 2,
    GFX_CODEC_CORRUPT = 3,
    GFX_CODEC_CAPACITY = 4,
    GFX_CODEC_UNSUPPORTED = 5
};

/* The caller owns all memory for the duration of the synchronous call.
 * No allocation, I/O, global state or target assumptions. Unaligned buffers work.
 * dst must not overlap src or previous; raw also rejects overlap deliberately.
 * previous must be exactly expected_bytes for XOR_PACKBITS, absent otherwise.
 * On failure *written is zero and ALL destination bytes are unpublished/invalid.
 * encoded lengths, exact decoded length and reference CRC are carried out-of-band.
 * This decoder rejects trailing input, bad offsets, zero RLE runs and overflow.
 * Runtime is bounded by encoded_bytes + expected_bytes, not a wall-clock promise.
 */
enum gfx_codec_status gfx_codec_decode(
    unsigned codec, const uint8_t *src, size_t encoded_bytes,
    uint8_t *dst, size_t dst_capacity, size_t expected_bytes,
    const uint8_t *previous, size_t previous_bytes, size_t *written);

/* Portable encoders: RAW, RLE8, RLE16, PACKBITS, XOR_PACKBITS. LZ4 encoding is
 * provided by the host tool; the target implementation deliberately decodes only.
 * Non-overlap and unpublished-on-error rules are identical to decode.
 */
enum gfx_codec_status gfx_codec_encode(
    unsigned codec, const uint8_t *src, size_t decoded_bytes,
    uint8_t *dst, size_t dst_capacity,
    const uint8_t *previous, size_t previous_bytes, size_t *written);

/* Conservative encoded-size upper bound; zero denotes unsupported/overflow.
 * Empty supported payloads have bound 1 (actual size can be zero).
 */
size_t gfx_codec_bound(unsigned codec, size_t decoded_bytes);
const char *gfx_codec_name(unsigned codec);
const char *gfx_codec_status_name(enum gfx_codec_status status);
uint32_t gfx_codec_crc32(const uint8_t *data, size_t bytes);

#ifdef __cplusplus
}
#endif
#endif
