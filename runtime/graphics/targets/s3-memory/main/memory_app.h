#ifndef ESPL_GFX_MEMORY_APP_H
#define ESPL_GFX_MEMORY_APP_H
#include <stdbool.h>
#include <stdint.h>
bool gfx_memory_run(const char *token, unsigned repeats, uint32_t max_bytes);
bool gfx_memory_appliance(const char *token, uint16_t client, uint16_t bank,
    uint32_t client_epoch, uint32_t bank_epoch, uint32_t capacity);
void gfx_memory_identify(const char *token);
#endif
