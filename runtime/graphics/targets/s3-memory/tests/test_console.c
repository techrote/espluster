/* Host fault model of the actual S3 console adapter, not a physical USB test. */
#include "gfx_console_test_platform.h"
#include "gfx_memory_console.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static bool owned,install_fails,block_send,block_retire;
static uint64_t now;
static unsigned writes,waits,installs;
static char output[8192];
static size_t used;
static int rx=-1;
bool usb_serial_jtag_is_driver_installed(void) { return owned; }
int usb_serial_jtag_driver_install(const usb_serial_jtag_driver_config_t *cfg) {
    assert(cfg&&cfg->tx_buffer_size==4096&&cfg->rx_buffer_size==4096);
    ++installs;if(install_fails)return -1;owned=true;return ESP_OK;
}
int usb_serial_jtag_read_bytes(void *dst,size_t n,uint32_t timeout) {
    assert(n==1&&timeout==0);if(rx<0)return 0;*(uint8_t *)dst=(uint8_t)rx;rx=-1;return 1;
}
int usb_serial_jtag_write_bytes(const void *src,size_t n,uint32_t timeout) {
    assert(timeout==0&&n<=512);++writes;if(block_send)return 0;
    assert(used+n<sizeof output);memcpy(output+used,src,n);used+=n;return (int)n;
}
int usb_serial_jtag_wait_tx_done(uint32_t timeout) {
    assert(timeout==0);++waits;return block_retire?-1:ESP_OK;
}
int64_t esp_timer_get_time(void) { return (int64_t)now; }
void vTaskDelay(uint32_t ticks) { assert(ticks==1);now+=1000; }
int main(int argc,char **argv) {
    assert(argc==2);
    if(!strcmp(argv[1],"owned")) {
        owned=true;assert(!gfx_console_init());assert(!gfx_console_ok());assert(installs==0);
    } else if(!strcmp(argv[1],"install-failure")) {
        install_fails=true;assert(!gfx_console_init());assert(!gfx_console_ok());assert(installs==1);
    } else {
        assert(gfx_console_init());assert(gfx_console_ok());
        if(!strcmp(argv[1],"success")) {
            assert(gfx_console_puts("ID")==0);assert(gfx_console_printf("sample %u\n",23u)==10);
            assert(!memcmp(output,"ID\nsample 23\n",13));assert(used==13);
            rx='Q';assert(gfx_console_getchar()=='Q');assert(gfx_console_getchar()==-1);
            assert(gfx_console_flush());assert(now==0);
            assert(!gfx_console_init());assert(!gfx_console_ok());assert(installs==1);
        } else if(!strcmp(argv[1],"blocked-write")) {
            block_send=true;assert(gfx_console_printf("test")==-1);
            assert(now==250000&&writes==251);assert(!gfx_console_ok());
            unsigned before=writes;assert(gfx_console_puts("hidden")==-1);assert(writes==before);
            assert(!gfx_console_flush());assert(waits==0);
        } else if(!strcmp(argv[1],"blocked-retirement")) {
            assert(gfx_console_puts("test")==0);block_retire=true;assert(!gfx_console_flush());
            assert(now==250000&&waits==250);assert(!gfx_console_ok());
            unsigned before=writes;assert(gfx_console_printf("hidden")==-1);assert(writes==before);
        } else if(!strcmp(argv[1],"format-overflow")) {
            char long_text[2049];memset(long_text,'a',sizeof long_text-1);long_text[2048]=0;
            assert(gfx_console_printf("%s",long_text)==-1);assert(writes==0&&now==0);
            assert(!gfx_console_ok());
        } else assert(!"unknown scenario");
    }
    puts("PASS: host console fault model");return 0;
}
