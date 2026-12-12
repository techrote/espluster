#include "gfx_temporal.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    gfx_temporal_state s = {0};
    uint8_t a[64], b[64], c[64], out[64], encoded[128]; size_t n, written;
    memset(a, 0x42, sizeof a); memcpy(b, a, sizeof b); b[3] = 0x44;
    memcpy(c, b, sizeof c); c[30] = 0x46;
    uint32_t ac = gfx_codec_crc32(a, sizeof a), bc = gfx_codec_crc32(b, sizeof b);
    uint32_t cc = gfx_codec_crc32(c, sizeof c);
    assert(gfx_temporal_decode(&s, 1, 2, 3, 0, 0, 0, ac, a, 64, out, 64, 64, NULL, 0, &written) == 0);
    assert(s.valid && written == 64);
    assert(gfx_codec_encode(5, b, 64, encoded, 128, a, 64, &n) == 0);
    assert(gfx_temporal_decode(&s, 1, 2, 3, 1, 5, ac, bc, encoded, n, out, 64, 64, a, 64, &written) == 0);
    assert(memcmp(out, b, 64) == 0);
    assert(gfx_codec_encode(5, c, 64, encoded, 128, b, 64, &n) == 0);
    /* Bad checksum poisons chain; retrying a later delta cannot recover. */
    assert(gfx_temporal_decode(&s, 1, 2, 3, 2, 5, bc, cc ^ 1, encoded, n, out, 64, 64, b, 64, &written) != 0);
    assert(!s.valid && written == 0);
    assert(gfx_temporal_decode(&s, 1, 2, 3, 2, 5, bc, cc, encoded, n, out, 64, 64, b, 64, &written) != 0);
    /* Keyframe recovers at bounded GOP boundary. */
    assert(gfx_temporal_decode(&s, 1, 2, 3, 20, 0, 0, cc, c, 64, out, 64, 64, NULL, 0, &written) == 0);
    assert(gfx_temporal_decode(&s, 1, 2, 4, 21, 5, cc, cc, encoded, n, out, 64, 64, c, 64, &written) != 0);
    assert(!s.valid);
    /* Cancellation, scene and palette changes fence previous contents. */
    assert(gfx_temporal_decode(&s, 1, 2, 4, 21, 0, 0, ac, a, 64, out, 64, 64, NULL, 0, &written) == 0);
    assert(gfx_codec_encode(5, b, 64, encoded, 128, a, 64, &n) == 0);
    assert(gfx_temporal_decode(&s, 2, 2, 4, 22, 5, ac, bc, encoded, n, out, 64, 64, a, 64, &written) != 0);
    assert(gfx_temporal_decode(&s, 1, 2, 4, 0, 0, 0, ac, a, 64, out, 64, 64, NULL, 0, &written) == 0);
    assert(gfx_temporal_decode(&s, 1, 3, 4, 1, 5, ac, bc, encoded, n, out, 64, 64, a, 64, &written) != 0);
    assert(gfx_temporal_decode(&s, 1, 2, 4, 0, 0, 0, ac, a, 64, out, 64, 64, NULL, 0, &written) == 0);
    assert(gfx_temporal_decode(&s, 1, 2, 4, 2, 5, ac, bc, encoded, n, out, 64, 64, a, 64, &written) != 0);
    puts("{\"suite\":\"gfx-temporal\",\"measurement_class\":\"host_functional\",\"negative_controls\":[\"bad_crc\",\"poisoned_chain\",\"changed_cancellation\",\"changed_scene\",\"changed_palette\",\"missing_frame\"],\"status\":\"pass\"}");
    return 0;
}
