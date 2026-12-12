#ifndef ESPL_GFX_KERNELS_H
#define ESPL_GFX_KERNELS_H
/* Portable bounded graphics kernels. RGB565 arguments are byte strings in
 * display (big-endian) order, including palettes. No allocator, DMA, RPC or
 * hidden global state. Caller owns lifetime and cancellation between calls.
 * Optional GXK_ENABLE_S3_PIE is an isolated ESP-IDF 5.5.1 task-only candidate:
 * never call these APIs from an ISR in that profile. Unaligned/tail fallback
 * retains byte_alignment=1. has_target_simd is capability, not qualification. */
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { GXK_MAX_BYTES=2097152, GXK_MAX_PIXELS=1048576, GXK_MAX_EDGE=1024 };
typedef enum { GXK_OK=0, GXK_ARGUMENT, GXK_BOUNDS, GXK_ALIAS, GXK_CAPACITY } gxk_status;
typedef struct { uint32_t abi_version, operation_mask, max_pixels, max_bytes;
  uint8_t byte_alignment, has_target_simd, permits_in_place, reserved;
} gxk_capabilities;
gxk_capabilities gxk_get_capabilities(void);
/* Zero length accepts NULL. Nonzero ranges must denote valid objects. Partial
 * overlap is rejected except COPY (memmove semantics). Exact in-place is only
 * allowed for byte-swap, XOR and constant-alpha blend. */
gxk_status gxk_copy(const uint8_t *source,uint8_t *destination,size_t bytes);
gxk_status gxk_palette_expand_ref(const uint8_t *indices,const uint8_t palette[512],uint8_t *output,size_t pixels);
gxk_status gxk_palette_expand(const uint8_t *indices,const uint8_t palette[512],uint8_t *output,size_t pixels);
gxk_status gxk_byteswap16_ref(const uint8_t *source,uint8_t *output,size_t pixels);
gxk_status gxk_byteswap16(const uint8_t *source,uint8_t *output,size_t pixels);
gxk_status gxk_xor_ref(const uint8_t *a,const uint8_t *b,uint8_t *output,size_t bytes);
gxk_status gxk_xor(const uint8_t *a,const uint8_t *b,uint8_t *output,size_t bytes);
/* Independently rounded native R5/G6/B5 channels: (a*A+b*(255-A)+127)/255. */
gxk_status gxk_blend565_ref(const uint8_t *foreground,const uint8_t *background,uint8_t *output,size_t pixels,uint8_t alpha);
gxk_status gxk_blend565(const uint8_t *foreground,const uint8_t *background,uint8_t *output,size_t pixels,uint8_t alpha);
/* transparent_index 0..255; background and output are RGB565_BE. */
gxk_status gxk_index_composite(const uint8_t *indices,const uint8_t palette[512],const uint8_t *background,uint8_t *output,size_t pixels,uint8_t transparent_index);
/* Nearest samples floor(x*source_width/output_width). Bilinear maps endpoints
 * with Q16 fractions and rounds each native channel once after 64-bit sum. */
gxk_status gxk_scale_nearest(const uint8_t *source,uint32_t source_width,uint32_t source_height,uint8_t *output,uint32_t width,uint32_t height);
gxk_status gxk_scale_bilinear(const uint8_t *source,uint32_t source_width,uint32_t source_height,uint8_t *output,uint32_t width,uint32_t height);
gxk_status gxk_compare(const uint8_t *a,const uint8_t *b,size_t bytes,uint32_t *different_bytes);
/* One byte per ceil(width/tile_width)*ceil(height/tile_height); counts exact
 * changed RGB565 pixels separately from the dirty tiles' covered pixels. */
gxk_status gxk_dirty_tiles(const uint8_t *a,const uint8_t *b,uint32_t width,uint32_t height,uint32_t tile_width,uint32_t tile_height,uint8_t *dirty,size_t dirty_capacity,uint32_t *changed_pixels,uint32_t *covered_pixels);
uint32_t gxk_crc32_ref(const uint8_t *data,size_t bytes);
uint32_t gxk_crc32(const uint8_t *data,size_t bytes);
#ifdef __cplusplus
}
#endif
#endif
