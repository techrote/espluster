#include "smoke.h"
#include <stdio.h>
/* Default SDK console only; no SPI, GPIO assignment, radio or PSRAM. */
void app_main(void){
    printf("ESPL FABRIC SRAM-only smoke=%lu; no physical qualification\n",(unsigned long)fr_target_smoke());
}
