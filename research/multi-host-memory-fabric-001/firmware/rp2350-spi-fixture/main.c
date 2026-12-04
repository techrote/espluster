#include <stdint.h>
#include <stdbool.h>
#include "pico/stdlib.h"
#include "hardware/pio.h"
#include "capture.pio.h"
enum { PIN_CS=2, PIN_SCK=3, PIN_MOSI=4 };
/* Debugger-readable SRAM-only result. No output interface or bus drive.
 * Build and isolated external-fixture test only. */
typedef struct {uint32_t magic,armed,frames,last_word,timeouts,early_release; } capture_result;
volatile capture_result result;
static void disable(PIO pio,uint sm){
    pio_sm_set_enabled(pio,sm,false);
    pio_sm_clear_fifos(pio,sm);
    pio_sm_restart(pio,sm);
    pio_interrupt_clear(pio,sm);
}
int main(void){
    result.magic=UINT32_C(0x43595031);
    for(uint p=PIN_CS;p<=PIN_MOSI;p++){
        gpio_init(p);gpio_set_dir(p,GPIO_IN);gpio_disable_pulls(p);
    }
    PIO pio=pio0;uint sm=0;
    uint off=pio_add_program(pio,&capture32_program);
    pio_sm_config cfg=capture32_program_get_default_config(off);
    sm_config_set_in_pins(&cfg,PIN_MOSI);
    sm_config_set_in_shift(&cfg,false,false,32);
    sm_config_set_clkdiv(&cfg,1.0f);
    /* Leave GPIO function SIO input: PIO observes input pads but cannot drive them. */
    for(;;){
        while(!gpio_get(PIN_CS)||gpio_get(PIN_SCK))tight_loop_contents();
        pio_sm_init(pio,sm,off,&cfg);pio_interrupt_clear(pio,sm);
        pio_sm_set_enabled(pio,sm,true);result.armed=1;
        absolute_time_t deadline=make_timeout_time_ms(1000);
        while(gpio_get(PIN_CS)&&!time_reached(deadline))tight_loop_contents();
        if(gpio_get(PIN_CS)){result.timeouts++;disable(pio,sm);result.armed=0;continue;}
        deadline=make_timeout_time_ms(100);
        while(pio_sm_is_rx_fifo_empty(pio,sm)&&!gpio_get(PIN_CS)&&!time_reached(deadline))tight_loop_contents();
        if(pio_sm_is_rx_fifo_empty(pio,sm)){
            if(gpio_get(PIN_CS))result.early_release++;else result.timeouts++;
            disable(pio,sm);result.armed=0;continue;
        }
        uint32_t word=pio_sm_get(pio,sm);
        while(!pio_interrupt_get(pio,sm)&&!time_reached(deadline))tight_loop_contents();
        if(pio_interrupt_get(pio,sm)&&gpio_get(PIN_CS)){result.last_word=word;result.frames++;}
        else result.timeouts++;
        disable(pio,sm);result.armed=0;
    }
}
