#include "pico/stdlib.h"
#include "target005c.h"
/* Safe autonomous NOR diagnostic: NO PSRAM probing, GPIO activation, DMA,
 * legacy population key, or owner-facing arm path. Build-only. */
static b005c_target target;
static cm_psram_io io;
volatile uint32_t b005c_diagnostic;
int main(void){b005c_diagnostic=b005c_target_bind(&target,false,&io)?UINT32_C(0x005c0001):0;for(;;)tight_loop_contents();}
