#ifndef CM_PIO_LINK_H
#define CM_PIO_LINK_H
#include "cm_transport.h"
#include "hardware/pio.h"
typedef enum { CM_PIO_WORKER0,CM_PIO_WORKER1,CM_PIO_PEER_T0,CM_PIO_PEER_T1 } cm_pio_role;
typedef enum { CM_PIO_SAFE_IDLE,CM_PIO_IDLE,CM_PIO_WAIT_READY,CM_PIO_WAIT_PREPARED,CM_PIO_DMA,CM_PIO_WAIT_RELEASE,CM_PIO_WAIT_ACK,CM_PIO_FAULT } cm_pio_phase;
typedef struct {
 cm_link *link;PIO pio;uint sm,offset;int dma_tx,dma_rx;
 cm_link_ticket ticket;const uint8_t *tx;uint8_t *rx;
 uint32_t requested_hz,actual_hz;uint8_t sck,mosi,miso,cs,req,ready,stop,done;
 cm_pio_role role;cm_pio_phase phase;bool opened;
} cm_pio_link;
/* Zero initialized driver. Call only after operator arm and fixture admission.
 * Custom SRAM/SWD map; not a conventional Pico development-board pin map. */
bool cm_pio_link_open(cm_pio_link *,cm_link *,cm_pio_role,uint32_t);
void cm_pio_link_poll(cm_pio_link *,uint64_t);
/* Retains unresolved DMA ownership; no abort/free/block-wide reset. */
void cm_pio_link_quarantine(cm_pio_link *,cm_link_status);
#endif
