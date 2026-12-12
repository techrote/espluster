#ifndef ESPL_GFX_MEMORY_CONSOLE_H
#define ESPL_GFX_MEMORY_CONSOLE_H
#include <stdbool.h>
bool gfx_console_init(void);
int gfx_console_getchar(void);
int gfx_console_printf(const char *format, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf,1,2)))
#endif
    ;
int gfx_console_puts(const char *text);
bool gfx_console_flush(void);
bool gfx_console_ok(void);
#endif
