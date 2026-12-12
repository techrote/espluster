#include "gfx_memory_test.h"
#include <string.h>

static uint32_t mix32(uint32_t x) {
    x ^= x >> 16; x *= UINT32_C(0x7feb352d);
    x ^= x >> 15; x *= UINT32_C(0x846ca68b);
    return x ^ (x >> 16);
}
uint8_t gfx_memory_pattern_byte(enum gfx_memory_pattern pattern, uint32_t seed, size_t offset) {
    uint32_t word = (uint32_t)(offset / 4u), v;
    switch (pattern) {
        case GFX_MEM_ADDRESS: v = word ^ seed; break;
        case GFX_MEM_WALKING_ONE: v = UINT32_C(1) << ((word + seed) % 32u); break;
        case GFX_MEM_WALKING_ZERO: v = ~(UINT32_C(1) << ((word + seed) % 32u)); break;
        case GFX_MEM_PSEUDORANDOM: v = mix32(word + seed); break;
        default: return 0;
    }
    return (uint8_t)(v >> ((offset % 4u) * 8u));
}
bool gfx_memory_fill(uint8_t *memory, size_t n, enum gfx_memory_pattern pattern, uint32_t seed) {
    if ((!memory && n) || (unsigned)pattern > GFX_MEM_PSEUDORANDOM) return false;
    for (size_t i = 0; i < n; ++i) memory[i] = gfx_memory_pattern_byte(pattern, seed, i);
    return true;
}
bool gfx_memory_verify(const uint8_t *memory, size_t n, enum gfx_memory_pattern pattern,
    uint32_t seed, gfx_memory_verification *out) {
    if (!out || (!memory && n) || (unsigned)pattern > GFX_MEM_PSEUDORANDOM) return false;
    memset(out, 0, sizeof *out);
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < n; ++i) {
        uint8_t expected = gfx_memory_pattern_byte(pattern, seed, i), observed = memory[i];
        if (expected != observed) {
            if (!out->mismatches) { out->first_offset=i; out->expected=expected; out->observed=observed; }
            ++out->mismatches;
        }
        crc ^= observed;
        for (unsigned b = 0; b < 8; ++b)
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & (uint32_t)-(int32_t)(crc & 1u));
    }
    out->checked_bytes=n; out->crc32=crc ^ UINT32_MAX;
    return out->mismatches == 0;
}
