#ifndef ESPL_FABRIC_SMOKE_H
#define ESPL_FABRIC_SMOKE_H
#include <stdint.h>
/* SRAM-only test. Never touches external memory, bus pins, radio or OTP. */
uint32_t fr_target_smoke(void);
#endif
