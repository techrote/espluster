#ifndef ESPL_GFX_CONTRACT_H
#define ESPL_GFX_CONTRACT_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Runtime metadata only. Serialize every field explicitly; never send this struct. */
#define GFX_CONTRACT_VERSION 1u
#define GFX_NATIVE_WIDTH 320u
#define GFX_NATIVE_HEIGHT 240u
#define GFX_NATIVE_RGB565_BYTES 153600u
#define GFX_PALETTE_BYTES 512u
enum gfx_pixel_format { GFX_RGB565_BE=1, GFX_INDEX8=2, GFX_RGB565_LE=3 };
enum gfx_measurement_class {
 GFX_ANALYTICAL=1, GFX_HOST_FUNCTIONAL=2, GFX_HOST_BENCHMARK=3,
 GFX_TARGET_BUILD=4, GFX_TARGET_EMULATION=5,
 GFX_PHYSICAL_BOARD=6, GFX_PHYSICAL_DISPLAY=7
};
typedef struct {
 uint32_t scene_generation, palette_generation, cancellation_generation;
 uint32_t frame_index, width, height, stride_bytes, decoded_bytes;
 uint64_t timestamp_us;
 uint32_t reference_crc32;
 uint16_t pixel_format, codec;
} gfx_frame_description;
/* width/height/stride multiplication is checked in 64 bits. RGB565_BE is
 * the normative display-byte reference; INDEX8 needs its exact palette identity.
 * Clock settings are requests until independently observed on the target.
 * A timed-out DMA operation retains ownership until a real driver retirement. */
static inline bool gfx_frame_description_valid(const gfx_frame_description *d) {
 if(!d || !d->scene_generation || !d->cancellation_generation ||
    !d->width || !d->height || d->width>4096u || d->height>4096u) return false;
 uint32_t unit=d->pixel_format==GFX_INDEX8?1u:
   ((d->pixel_format==GFX_RGB565_BE||d->pixel_format==GFX_RGB565_LE)?2u:0u);
 if(!unit || (d->pixel_format==GFX_INDEX8 && !d->palette_generation)) return false;
 uint64_t row=(uint64_t)d->width*unit, size=(uint64_t)d->stride_bytes*d->height;
 return d->stride_bytes>=row && size==d->decoded_bytes && size<=UINT32_MAX;
}
#ifdef __cplusplus
}
#endif
#endif

