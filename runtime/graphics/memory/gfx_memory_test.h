#ifndef ESPL_GFX_MEMORY_TEST_H
#define ESPL_GFX_MEMORY_TEST_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif
enum gfx_memory_pattern { GFX_MEM_ADDRESS=0, GFX_MEM_WALKING_ONE=1,
    GFX_MEM_WALKING_ZERO=2, GFX_MEM_PSEUDORANDOM=3 };
typedef struct {
    size_t checked_bytes, mismatches, first_offset;
    uint8_t expected, observed;
    uint32_t crc32;
} gfx_memory_verification;
uint8_t gfx_memory_pattern_byte(enum gfx_memory_pattern pattern, uint32_t seed, size_t offset);
bool gfx_memory_fill(uint8_t *memory, size_t bytes, enum gfx_memory_pattern pattern, uint32_t seed);
bool gfx_memory_verify(const uint8_t *memory, size_t bytes, enum gfx_memory_pattern pattern,
    uint32_t seed, gfx_memory_verification *result);
#ifdef __cplusplus
}
#endif
#endif
