#ifndef ESPL_GFX_UART_CONSOLE_H
#define ESPL_GFX_UART_CONSOLE_H
/* ESP32-S3 / ESP-IDF v5.5.1 only. UART0 must already be configured by the SDK
 * as console; this adapter never changes pins, baud, FIFO or interrupt setup.
 * One foreground TX/RX owner, all SDK logging disabled, no UART driver/VFS
 * writer. The SDK uart_tx_chars helper has an internal portMAX_DELAY lock;
 * these pinned HAL FIFO accesses deliberately avoid that hidden wait.
 * There is no DMA borrow: writes copy directly to FIFO. RX overrun causes a
 * rejected frame CRC and exact-replay retry, never unchecked buffer reuse. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal/uart_ll.h"
#if !CONFIG_IDF_TARGET_ESP32S3
#error "This pinned HAL adapter is qualified for compilation on ESP32-S3 only"
#endif
#if !CONFIG_ESP_CONSOLE_UART_DEFAULT
#error "This adapter requires the board-conditional default UART0 console profile"
#endif
static inline uint64_t gfx_uart_now(void){return (uint64_t)esp_timer_get_time();}
static inline bool gfx_uart_try_read(uint8_t *out){
 if(!out||uart_ll_get_rxfifo_len(UART_LL_GET_HW(UART_NUM_0))==0)return false;
 uart_ll_read_rxfifo(UART_LL_GET_HW(UART_NUM_0),out,1);return true;
}
static inline bool gfx_uart_write(const void *bytes,size_t n,uint64_t deadline_us){
 if((n&&!bytes)||n>16u*1024u*1024u)return false;
 const uint8_t *p=(const uint8_t*)bytes;
 while(n){
  if(gfx_uart_now()>=deadline_us)return false;
  uint32_t room=uart_ll_get_txfifo_len(UART_LL_GET_HW(UART_NUM_0));
  if(room){uint32_t part=n<room?(uint32_t)n:room;uart_ll_write_txfifo(UART_LL_GET_HW(UART_NUM_0),p,part);p+=part;n-=part;}
  else vTaskDelay(1);
 }
 return true;
}
static inline bool gfx_uart_wait_idle(uint64_t deadline_us){
 while(!uart_ll_is_tx_idle(UART_LL_GET_HW(UART_NUM_0))){if(gfx_uart_now()>=deadline_us)return false;vTaskDelay(1);}return true;
}
#endif
