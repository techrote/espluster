#include "gfx_codecs.h"

#include <limits.h>
#include <stdbool.h>
#include <string.h>

static bool overlap(const void *a, size_t an, const void *b, size_t bn) {
    if (!an || !bn) return false;
    uintptr_t x = (uintptr_t)a, y = (uintptr_t)b;
    return x <= y ? y - x < an : x - y < bn;
}

static enum gfx_codec_status validate(unsigned codec, const uint8_t *src, size_t n,
    uint8_t *dst, size_t cap, size_t expected, const uint8_t *prev,
    size_t pn, size_t *written) {
    if (!written) return GFX_CODEC_BAD_ARGUMENT;
    *written = 0;
    if (codec > GFX_CODEC_XOR_PACKBITS) return GFX_CODEC_UNSUPPORTED;
    if ((!src && n) || (!dst && cap) || (!prev && pn)) return GFX_CODEC_BAD_ARGUMENT;
    if (expected > cap) return GFX_CODEC_CAPACITY;
    if (overlap(src, n, dst, cap) || overlap(prev, pn, dst, cap))
        return GFX_CODEC_BAD_ARGUMENT;
    if (codec == GFX_CODEC_XOR_PACKBITS) {
        if (pn != expected || (!prev && expected)) return GFX_CODEC_BAD_ARGUMENT;
    } else if (prev || pn) return GFX_CODEC_BAD_ARGUMENT;
    return GFX_CODEC_OK;
}

static enum gfx_codec_status rle_decode(const uint8_t *s, size_t n,
    uint8_t *d, size_t want, size_t unit) {
    size_t ip = 0, op = 0;
    if (want % unit) return GFX_CODEC_BAD_ARGUMENT;
    while (ip < n) {
        if (n - ip < unit + 1) return GFX_CODEC_TRUNCATED;
        size_t count = s[ip++];
        if (!count) return GFX_CODEC_CORRUPT;
        if (count > (want - op) / unit) return GFX_CODEC_CORRUPT;
        for (size_t j = 0; j < count; ++j) {
            d[op++] = s[ip];
            if (unit == 2) d[op++] = s[ip + 1];
        }
        ip += unit;
    }
    return op == want ? GFX_CODEC_OK : GFX_CODEC_TRUNCATED;
}

/* PackBits dialect: 0..127 => 1..128 literals, 129..255 => 128..2 repeats.
 * 128 is refused instead of accepted as an unbounded stream of no-ops.
 */
static enum gfx_codec_status packbits_decode(const uint8_t *s, size_t n,
    uint8_t *d, size_t want) {
    size_t ip = 0, op = 0;
    while (ip < n) {
        unsigned tag = s[ip++];
        if (tag == 128) return GFX_CODEC_CORRUPT;
        size_t count = tag < 128 ? tag + 1u : 257u - tag;
        if (count > want - op) return GFX_CODEC_CORRUPT;
        if (tag < 128) {
            if (count > n - ip) return GFX_CODEC_TRUNCATED;
            memcpy(d + op, s + ip, count);
            ip += count;
        } else {
            if (ip == n) return GFX_CODEC_TRUNCATED;
            memset(d + op, s[ip++], count);
        }
        op += count;
    }
    return op == want ? GFX_CODEC_OK : GFX_CODEC_TRUNCATED;
}

static enum gfx_codec_status extension(const uint8_t *s, size_t n,
    size_t *ip, size_t *length, size_t limit) {
    unsigned x;
    do {
        if (*ip == n) return GFX_CODEC_TRUNCATED;
        x = s[(*ip)++];
        if (*length > limit || x > limit - *length) return GFX_CODEC_CORRUPT;
        *length += x;
    } while (x == 255);
    return GFX_CODEC_OK;
}

/* Safe scalar LZ4 block decoder written from the published block specification.
 * It is not a decoder for the separate .lz4 framed/container format.
 */
static enum gfx_codec_status lz4_decode(const uint8_t *s, size_t n,
    uint8_t *d, size_t want) {
    size_t ip = 0, op = 0, last_match_start = 0;
    bool matched = false;
    if (!n) return GFX_CODEC_TRUNCATED;
    for (;;) {
        if (ip == n) return GFX_CODEC_TRUNCATED;
        unsigned token = s[ip++];
        size_t lit = token >> 4;
        enum gfx_codec_status st;
        if (lit == 15) {
            st = extension(s, n, &ip, &lit, want - op);
            if (st != GFX_CODEC_OK) return st;
        }
        if (lit > want - op) return GFX_CODEC_CORRUPT;
        if (lit > n - ip) return GFX_CODEC_TRUNCATED;
        if (lit) memcpy(d + op, s + ip, lit);
        ip += lit;
        op += lit;
        if (ip == n) {
            if ((token & 15u) != 0 || op != want) return GFX_CODEC_CORRUPT;
            if (matched && (lit < 5 || want - last_match_start < 12))
                return GFX_CODEC_CORRUPT;
            return GFX_CODEC_OK;
        }
        if (n - ip < 2) return GFX_CODEC_TRUNCATED;
        size_t distance = (size_t)s[ip] | ((size_t)s[ip + 1] << 8);
        ip += 2;
        if (!distance || distance > op) return GFX_CODEC_CORRUPT;
        size_t match = (token & 15u) + 4u;
        if ((token & 15u) == 15u) {
            st = extension(s, n, &ip, &match, want - op);
            if (st != GFX_CODEC_OK) return st;
        }
        if (match > want - op) return GFX_CODEC_CORRUPT;
        last_match_start = op;
        matched = true;
        for (size_t k = 0; k < match; ++k) {
            d[op] = d[op - distance];
            ++op;
        }
    }
}

enum gfx_codec_status gfx_codec_decode(unsigned codec, const uint8_t *src, size_t n,
    uint8_t *dst, size_t cap, size_t want, const uint8_t *prev,
    size_t pn, size_t *written) {
    enum gfx_codec_status st = validate(codec, src, n, dst, cap, want, prev, pn, written);
    if (st != GFX_CODEC_OK) return st;
    switch (codec) {
        case GFX_CODEC_RAW:
            if (n != want) return n < want ? GFX_CODEC_TRUNCATED : GFX_CODEC_CORRUPT;
            if (n) memcpy(dst, src, n);
            st = GFX_CODEC_OK;
            break;
        case GFX_CODEC_RLE8: st = rle_decode(src, n, dst, want, 1); break;
        case GFX_CODEC_RLE16: st = rle_decode(src, n, dst, want, 2); break;
        case GFX_CODEC_PACKBITS:
        case GFX_CODEC_XOR_PACKBITS:
            st = packbits_decode(src, n, dst, want);
            if (st == GFX_CODEC_OK && codec == GFX_CODEC_XOR_PACKBITS)
                for (size_t i = 0; i < want; ++i) dst[i] ^= prev[i];
            break;
        case GFX_CODEC_LZ4_BLOCK: st = lz4_decode(src, n, dst, want); break;
        default: return GFX_CODEC_UNSUPPORTED;
    }
    if (st == GFX_CODEC_OK) *written = want;
    return st;
}

static uint8_t value(const uint8_t *s, const uint8_t *p, size_t i) {
    return p ? (uint8_t)(s[i] ^ p[i]) : s[i];
}

static enum gfx_codec_status packbits_encode(const uint8_t *s, size_t n,
    uint8_t *d, size_t cap, const uint8_t *p, size_t *written) {
    size_t ip = 0, op = 0;
    while (ip < n) {
        size_t run = 1;
        while (run < 128 && run < n - ip && value(s, p, ip + run) == value(s, p, ip)) ++run;
        if (run >= 3) {
            if (cap - op < 2) return GFX_CODEC_CAPACITY;
            d[op++] = (uint8_t)(257u - run);
            d[op++] = value(s, p, ip);
            ip += run;
        } else {
            size_t start = ip;
            ip += run;
            while (ip < n && ip - start < 128) {
                run = 1;
                while (run < 3 && run < n - ip && value(s, p, ip + run) == value(s, p, ip)) ++run;
                if (run >= 3) break;
                size_t remaining = 128 - (ip - start);
                ip += run < remaining ? run : remaining;
            }
            size_t count = ip - start;
            if (cap - op < count + 1) return GFX_CODEC_CAPACITY;
            d[op++] = (uint8_t)(count - 1);
            for (size_t j = 0; j < count; ++j) d[op++] = value(s, p, start + j);
        }
    }
    *written = op;
    return GFX_CODEC_OK;
}

enum gfx_codec_status gfx_codec_encode(unsigned codec, const uint8_t *src, size_t n,
    uint8_t *dst, size_t cap, const uint8_t *prev, size_t pn, size_t *written) {
    enum gfx_codec_status st = validate(codec, src, n, dst, cap, 0, NULL, 0, written);
    if (st != GFX_CODEC_OK) return st;
    if (codec == GFX_CODEC_XOR_PACKBITS) {
        if (pn != n || (!prev && pn) || overlap(prev, pn, dst, cap)) return GFX_CODEC_BAD_ARGUMENT;
    } else if (prev || pn) return GFX_CODEC_BAD_ARGUMENT;
    switch (codec) {
        case GFX_CODEC_RAW:
            if (n > cap) return GFX_CODEC_CAPACITY;
            if (n) memcpy(dst, src, n);
            *written = n;
            return GFX_CODEC_OK;
        case GFX_CODEC_RLE8:
        case GFX_CODEC_RLE16: {
            size_t unit = codec == GFX_CODEC_RLE16 ? 2 : 1;
            size_t ip = 0, op = 0;
            if (n % unit) return GFX_CODEC_BAD_ARGUMENT;
            while (ip < n) {
                size_t run = 1;
                while (run < 255 && run < (n - ip) / unit &&
                    src[ip + run * unit] == src[ip] &&
                    (unit == 1 || src[ip + run * unit + 1] == src[ip + 1])) ++run;
                if (cap - op < unit + 1) return GFX_CODEC_CAPACITY;
                dst[op++] = (uint8_t)run;
                dst[op++] = src[ip];
                if (unit == 2) dst[op++] = src[ip + 1];
                ip += unit * run;
            }
            *written = op;
            return GFX_CODEC_OK;
        }
        case GFX_CODEC_PACKBITS:
        case GFX_CODEC_XOR_PACKBITS:
            return packbits_encode(src, n, dst, cap, prev, written);
        default: return GFX_CODEC_UNSUPPORTED;
    }
}

size_t gfx_codec_bound(unsigned codec, size_t n) {
    switch (codec) {
        case GFX_CODEC_RAW: return n ? n : 1;
        case GFX_CODEC_RLE8: return n > SIZE_MAX / 2 ? 0 : (n ? n * 2 : 1);
        case GFX_CODEC_RLE16:
            if (n % 2 || n / 2 > SIZE_MAX / 3) return 0;
            return n ? n / 2 * 3 : 1;
        case GFX_CODEC_PACKBITS:
        case GFX_CODEC_XOR_PACKBITS: {
            size_t extra = n / 128 + (n % 128 != 0);
            return extra > SIZE_MAX - n ? 0 : (n ? n + extra : 1);
        }
        case GFX_CODEC_LZ4_BLOCK:
            return n > SIZE_MAX - n / 255 - 16 ? 0 : n + n / 255 + 16;
        default: return 0;
    }
}

const char *gfx_codec_name(unsigned c) {
    static const char *const names[] = {"raw", "rle8", "rle16", "packbits", "lz4_block", "xor_packbits"};
    return c < sizeof names / sizeof names[0] ? names[c] : "unsupported";
}
const char *gfx_codec_status_name(enum gfx_codec_status s) {
    static const char *const names[] = {"ok", "bad_argument", "truncated", "corrupt", "capacity", "unsupported"};
    return (unsigned)s < sizeof names / sizeof names[0] ? names[s] : "unknown";
}
uint32_t gfx_codec_crc32(const uint8_t *data, size_t n) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < n; ++i) {
        crc ^= data[i];
        for (unsigned b = 0; b < 8; ++b)
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & (uint32_t)-(int32_t)(crc & 1u));
    }
    return crc ^ UINT32_MAX;
}
