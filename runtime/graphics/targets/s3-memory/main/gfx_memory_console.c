/* Pinned ESP-IDF v5.5.1 USB Serial/JTAG adapter. Single foreground caller.
 * No stdio device I/O. Every driver read/write/wait call has timeout 0; this
 * wrapper enforces one absolute 250ms operation deadline. Driver copies bytes
 * into its own ring buffer before success, so formatted storage can be reused.
 * A timeout/truncated log is sticky: the campaign must fail, never report PASS.
 */
#include "gfx_memory_console.h"
#ifdef GFX_CONSOLE_TEST_PLATFORM
#include "gfx_console_test_platform.h"
#else
#include "driver/usb_serial_jtag.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static bool installed,failed;
static char formatting[2048];
bool gfx_console_init(void) {
    if(installed) { failed=true;return false; }
    if(usb_serial_jtag_is_driver_installed()) { failed=true;return false; }
    usb_serial_jtag_driver_config_t cfg={.tx_buffer_size=4096,.rx_buffer_size=4096};
    installed=usb_serial_jtag_driver_install(&cfg)==ESP_OK;
    failed=!installed;return installed;
}
bool gfx_console_ok(void) { return installed&&!failed; }
int gfx_console_getchar(void) {
    uint8_t ch;
    return installed&&usb_serial_jtag_read_bytes(&ch,1,0)==1?(int)ch:-1;
}
static bool send(const char *data,size_t bytes) {
    if(!gfx_console_ok())return false;
    uint64_t deadline=(uint64_t)esp_timer_get_time()+UINT64_C(250000);
    while(bytes) {
        size_t part=bytes>512?512:bytes;
        int count=usb_serial_jtag_write_bytes(data,part,0);
        if(count==(int)part) { data+=part;bytes-=part;continue; }
        if((uint64_t)esp_timer_get_time()>=deadline) { failed=true;return false; }
        vTaskDelay(1);
    }
    return true;
}
int gfx_console_printf(const char *format,...) {
    if(!gfx_console_ok())return -1;
    va_list args;va_start(args,format);int n=vsnprintf(formatting,sizeof formatting,format,args);va_end(args);
    if(n<0||(size_t)n>=sizeof formatting) { failed=true;return -1; }
    return send(formatting,(size_t)n)?n:-1;
}
int gfx_console_puts(const char *text) {
    return text&&send(text,strlen(text))&&send("\n",1)?0:-1;
}
bool gfx_console_flush(void) {
    if(!gfx_console_ok())return false;
    uint64_t deadline=(uint64_t)esp_timer_get_time()+UINT64_C(250000);
    do {
        if(usb_serial_jtag_wait_tx_done(0)==ESP_OK)return true;
        vTaskDelay(1);
    } while((uint64_t)esp_timer_get_time()<deadline);
    failed=true;return false;
}
