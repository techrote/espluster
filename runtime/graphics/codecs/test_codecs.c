#include "gfx_codecs.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned long checks;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); abort(); } } while (0)
static uint32_t rng = UINT32_C(0x7428e3b9);
static uint32_t random32(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

static void roundtrip(unsigned codec, const uint8_t *src, size_t n, const uint8_t *prev) {
    size_t cap = gfx_codec_bound(codec, n), encoded = 9, decoded = 9;
    uint8_t *enc = malloc(cap + 2), *out = malloc(n + 2);
    CHECK(enc && out && cap);
    enc[0] = enc[cap + 1] = 0x7a;
    out[0] = out[n + 1] = 0xb5;
    CHECK(gfx_codec_encode(codec, src, n, enc + 1, cap, prev, prev ? n : 0, &encoded) == GFX_CODEC_OK);
    CHECK(encoded <= cap);
    CHECK(gfx_codec_decode(codec, enc + 1, encoded, out + 1, n, n, prev, prev ? n : 0, &decoded) == GFX_CODEC_OK);
    CHECK(decoded == n && memcmp(src, out + 1, n) == 0);
    CHECK(enc[0] == 0x7a && enc[cap + 1] == 0x7a && out[0] == 0xb5 && out[n + 1] == 0xb5);
    if (encoded) {
        CHECK(gfx_codec_decode(codec, enc + 1, encoded - 1, out + 1, n, n, prev, prev ? n : 0, &decoded) != GFX_CODEC_OK);
        CHECK(decoded == 0);
        CHECK(gfx_codec_encode(codec, src, n, enc + 1, encoded - 1, prev, prev ? n : 0, &decoded) == GFX_CODEC_CAPACITY);
        CHECK(decoded == 0);
    }
    free(enc); free(out);
}

static void vectors(void) {
    uint8_t out[64]; size_t written;
    const uint8_t lz4_literal[] = { 0x50, 'h', 'e', 'l', 'l', 'o' };
    CHECK(gfx_codec_decode(4, lz4_literal, sizeof lz4_literal, out, 64, 5, NULL, 0, &written) == GFX_CODEC_OK);
    CHECK(written == 5 && memcmp(out, "hello", 5) == 0);
    const uint8_t lz4_overlap[] = { 0x17, 'x', 1, 0, 0x50, 'a', 'b', 'c', 'd', 'e' };
    CHECK(gfx_codec_decode(4, lz4_overlap, sizeof lz4_overlap, out, 64, 17, NULL, 0, &written) == GFX_CODEC_OK);
    CHECK(written == 17 && memcmp(out, "xxxxxxxxxxxxabcde", 17) == 0);
    /* Last match start less than 12 bytes from end is forbidden by block format. */
    const uint8_t short_tail[] = { 0x10, 'x', 1, 0, 0x10, 'y' };
    CHECK(gfx_codec_decode(4, short_tail, sizeof short_tail, out, 64, 6, NULL, 0, &written) != GFX_CODEC_OK);
    const uint8_t zero_offset[] = { 0x10, 'x', 0, 0, 0x50, 'a', 'b', 'c', 'd', 'e' };
    CHECK(gfx_codec_decode(4, zero_offset, sizeof zero_offset, out, 64, 10, NULL, 0, &written) == GFX_CODEC_CORRUPT);
    const uint8_t over_offset[] = { 0x10, 'x', 2, 0, 0x50, 'a', 'b', 'c', 'd', 'e' };
    CHECK(gfx_codec_decode(4, over_offset, sizeof over_offset, out, 64, 10, NULL, 0, &written) == GFX_CODEC_CORRUPT);
    const uint8_t over_len[] = { 0xf0, 255, 255, 255, 255 };
    CHECK(gfx_codec_decode(4, over_len, sizeof over_len, out, 64, 64, NULL, 0, &written) != GFX_CODEC_OK);
    const uint8_t empty_lz4[] = { 0 };
    CHECK(gfx_codec_decode(4, empty_lz4, 1, NULL, 0, 0, NULL, 0, &written) == GFX_CODEC_OK && written == 0);
    CHECK(gfx_codec_decode(4, NULL, 0, NULL, 0, 0, NULL, 0, &written) == GFX_CODEC_TRUNCATED);
    const uint8_t noop[] = { 128 };
    CHECK(gfx_codec_decode(3, noop, 1, out, 64, 0, NULL, 0, &written) == GFX_CODEC_CORRUPT);
    const uint8_t zero_run[] = { 0, 42 };
    CHECK(gfx_codec_decode(1, zero_run, 2, out, 64, 0, NULL, 0, &written) == GFX_CODEC_CORRUPT);
    const uint8_t known_pack[] = { 254, 'a', 1, 'b', 'c' };
    CHECK(gfx_codec_decode(3, known_pack, sizeof known_pack, out, 64, 5, NULL, 0, &written) == GFX_CODEC_OK);
    CHECK(memcmp(out, "aaabc", 5) == 0);
    for (unsigned i = 0; i < sizeof lz4_overlap; ++i) {
        CHECK(gfx_codec_decode(4, lz4_overlap, i, out, 64, 17, NULL, 0, &written) != GFX_CODEC_OK);
        CHECK(written == 0);
    }
    uint8_t overlap[32] = { 0 };
    CHECK(gfx_codec_decode(0, overlap, 10, overlap + 1, 10, 10, NULL, 0, &written) == GFX_CODEC_BAD_ARGUMENT);
    CHECK(gfx_codec_decode(0, NULL, 1, out, 64, 1, NULL, 0, &written) == GFX_CODEC_BAD_ARGUMENT);
    CHECK(gfx_codec_decode(5, known_pack, sizeof known_pack, out, 64, 5, NULL, 0, &written) == GFX_CODEC_BAD_ARGUMENT);
    CHECK(gfx_codec_decode(1, known_pack, sizeof known_pack, out, 4, 5, NULL, 0, &written) == GFX_CODEC_CAPACITY);
    CHECK(gfx_codec_decode(99, NULL, 0, out, 64, 5, NULL, 0, &written) == GFX_CODEC_UNSUPPORTED);
    CHECK(gfx_codec_decode(0, NULL, 0, NULL, 0, 0, NULL, 0, NULL) == GFX_CODEC_BAD_ARGUMENT);
    CHECK(gfx_codec_bound(1, SIZE_MAX) == 0);
    CHECK(gfx_codec_bound(2, 3) == 0);
    CHECK(gfx_codec_bound(3, SIZE_MAX) == 0);
    CHECK(gfx_codec_bound(4, SIZE_MAX) == 0);
    CHECK(gfx_codec_crc32((const uint8_t *)"123456789", 9) == UINT32_C(0xcbf43926));
    /* Negative control: payload corruption is caught by independent reference CRC. */
    memcpy(out, "hello", 5); uint32_t crc = gfx_codec_crc32(out, 5); out[2] ^= 1;
    CHECK(gfx_codec_crc32(out, 5) != crc);
}

static void fuzz_decode(void) {
    uint8_t in[258], out[514], prev[512];
    memset(prev, 0x55, sizeof prev);
    for (unsigned trial = 0; trial < 100000; ++trial) {
        size_t n = random32() % 257, want = random32() % 513, written = 777;
        unsigned codec = random32() % 6;
        for (size_t i = 0; i < n; ++i) in[i + 1] = (uint8_t)random32();
        out[0] = 0xaa; out[want + 1] = 0xbb;
        enum gfx_codec_status st = gfx_codec_decode(codec, in + 1, n, out + 1, want, want,
            codec == 5 ? prev : NULL, codec == 5 ? want : 0, &written);
        CHECK(out[0] == 0xaa && out[want + 1] == 0xbb);
        CHECK(st == GFX_CODEC_OK ? written == want : written == 0);
    }
}

int main(void) {
    vectors();
    uint8_t data[2048], prev[2048];
    for (unsigned bits = 0; bits <= 10; ++bits) {
        size_t n = bits;
        for (unsigned mask = 0; mask < (1u << bits); ++mask) {
            for (size_t i = 0; i < n; ++i) data[i] = (uint8_t)((mask >> i) & 1u);
            memset(prev, 0xaa, n);
            for (unsigned codec = 0; codec < 6; ++codec)
                if (codec != 4 && (codec != 2 || n % 2 == 0)) roundtrip(codec, data, n, codec == 5 ? prev : NULL);
        }
    }
    for (unsigned trial = 0; trial < 1000; ++trial) {
        size_t n = random32() % sizeof data;
        for (size_t i = 0; i < n; ++i) {
            data[i] = (uint8_t)(random32() % (trial % 3 == 0 ? 4 : 256));
            prev[i] = (uint8_t)(data[i] ^ (i % 37 == 0 ? 0xff : 0));
        }
        if (trial % 5 == 0) memset(data, 0x7b, n);
        for (unsigned codec = 0; codec < 6; ++codec)
            if (codec != 4 && (codec != 2 || n % 2 == 0)) roundtrip(codec, data, n, codec == 5 ? prev : NULL);
    }
    fuzz_decode();
    printf("{\"suite\":\"gfx-codecs\",\"measurement_class\":\"host_functional\",\"checks\":%lu,\"random_seed\":\"7428e3b9\",\"fuzz_cases\":100000,\"status\":\"pass\"}\n", checks);
    return 0;
}
