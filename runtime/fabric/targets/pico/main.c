#include "pico/stdlib.h"
#include "smoke.h"
/* Debugger-readable status, never initializes GPIO/PSRAM or external fabric.
 * No authorized flash/load. Only compile/link qualification in CI. */
volatile uint32_t fr_smoke_result=UINT32_MAX;
int main(void){
    fr_smoke_result=fr_target_smoke();
    for(;;)tight_loop_contents();
}
