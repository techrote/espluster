#include "diag.h"
#include <string.h>
enum mt_command mt_parse(const char *p, size_t n) {
    if (!p || n > 32) return MT_INVALID;
    if (n == 6 && !memcmp(p,"STATUS",6)) return MT_STATUS;
    if (n == 4 && !memcmp(p,"INIT",4)) return MT_INIT;
    if (n == 15 && !memcmp(p,"DESTROY ALL RAM",15)) return MT_VERIFY;
    if (n == 4 && !memcmp(p,"STOP",4)) return MT_STOP;
    return MT_INVALID;
}
uint32_t mt_pattern(uint32_t i, unsigned pass) {
    uint32_t v = i * UINT32_C(0x9e3779b1) ^ UINT32_C(0xa5c3517d);
    return pass ? ~v : v;
}
int mt_span_valid(uint32_t off, uint32_t n) {
    return n != 0 && off < UINT32_C(0x800000) &&
        n <= UINT32_C(0x800000)-off && !(off & 3u) && !(n & 3u);
}
