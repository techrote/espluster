#ifndef GFX_CONSOLE_TEST_PLATFORM_H
#define GFX_CONSOLE_TEST_PLATFORM_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define ESP_OK 0
typedef struct { size_t tx_buffer_size,rx_buffer_size; } usb_serial_jtag_driver_config_t;
bool usb_serial_jtag_is_driver_installed(void);
int usb_serial_jtag_driver_install(const usb_serial_jtag_driver_config_t *);
int usb_serial_jtag_read_bytes(void *,size_t,uint32_t);
int usb_serial_jtag_write_bytes(const void *,size_t,uint32_t);
int usb_serial_jtag_wait_tx_done(uint32_t);
int64_t esp_timer_get_time(void);
void vTaskDelay(uint32_t);
#endif
