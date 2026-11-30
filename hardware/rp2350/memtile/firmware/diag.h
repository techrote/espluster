#ifndef MEMTILE_DIAG_H
#define MEMTILE_DIAG_H
#include <stddef.h>
#include <stdint.h>
enum mt_command { MT_INVALID, MT_STATUS, MT_INIT, MT_VERIFY, MT_STOP };
enum mt_command mt_parse(const char *p, size_t n);
uint32_t mt_pattern(uint32_t word_index, unsigned pass);
int mt_span_valid(uint32_t offset, uint32_t bytes);
#endif
