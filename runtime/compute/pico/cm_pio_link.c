#include "cm_pio_link.h"
#include "cm_spi_slot.pio.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"
#include <string.h>
#define NO_PIN 255u
static bool worker(const cm_pio_link *d){return d->role<=CM_PIO_WORKER1;}
static bool slave(const cm_pio_link *d){return d->role==CM_PIO_PEER_T1;}
static void input(uint p){gpio_init(p);gpio_set_dir(p,GPIO_IN);gpio_disable_pulls(p);}
static void output(uint p,bool v){
 gpio_init(p);gpio_put(p,v);gpio_set_drive_strength(p,GPIO_DRIVE_STRENGTH_2MA);
 gpio_set_slew_rate(p,GPIO_SLEW_RATE_SLOW);gpio_set_dir(p,GPIO_OUT);
}
static bool pins(cm_pio_link *d,cm_pio_role r){
 if(r>CM_PIO_PEER_T1)return false;
 d->role=r;
 if(worker(d)){
  uint8_t b=r==CM_PIO_WORKER0?4:12;
  d->sck=b;d->cs=b+1;d->mosi=b+2;d->miso=b+3;
  d->req=b+4;d->ready=b+5;d->stop=b+6;d->done=b+7;d->pio=pio0;
 }else{
  d->mosi=20;d->miso=21;d->sck=22;d->ready=23;
  d->cs=d->req=d->stop=d->done=NO_PIN;d->pio=pio1;
 }return true;
}
static void unstarted(cm_pio_link *d){
 if(d->dma_tx>=0)dma_channel_unclaim((uint)d->dma_tx);
 if(d->dma_rx>=0)dma_channel_unclaim((uint)d->dma_rx);
 pio_remove_program(d->pio,slave(d)?&cm_peer_slot_slave_program:&cm_spi_slot_program,d->offset);
 pio_sm_unclaim(d->pio,d->sm);d->dma_tx=d->dma_rx=-1;
}
bool cm_pio_link_open(cm_pio_link *d,cm_link *l,cm_pio_role role,uint32_t hz){
 if(!d||!l||!l->armed||l->quarantined||d->opened||hz<100000||hz>10000000||
  (role>=CM_PIO_PEER_T0&&hz>1000000))return false;
 memset(d,0,sizeof *d);d->dma_tx=d->dma_rx=-1;d->link=l;d->requested_hz=hz;
 if(!pins(d,role))return false;
 const pio_program_t *program=slave(d)?&cm_peer_slot_slave_program:&cm_spi_slot_program;
 if(!pio_can_add_program(d->pio,program))return false;
 int sm=pio_claim_unused_sm(d->pio,false);if(sm<0)return false;
 d->sm=(uint)sm;d->offset=pio_add_program(d->pio,program);
 d->dma_tx=dma_claim_unused_channel(false);d->dma_rx=dma_claim_unused_channel(false);
 if(d->dma_tx<0||d->dma_rx<0){unstarted(d);return false;}
 for(unsigned i=0;i<2;i++){
  uint ch=(uint)(i?d->dma_rx:d->dma_tx);
  dma_channel_set_irq0_enabled(ch,false);dma_channel_set_irq1_enabled(ch,false);
 }
 pio_sm_config cfg=slave(d)?cm_peer_slot_slave_program_get_default_config(d->offset):cm_spi_slot_program_get_default_config(d->offset);
 sm_config_set_out_pins(&cfg,d->mosi,1);sm_config_set_in_pins(&cfg,d->miso);
 sm_config_set_out_shift(&cfg,false,true,8);sm_config_set_in_shift(&cfg,false,true,8);
 uint32_t sys=clock_get_hz(clk_sys);
 if(!slave(d)){
  sm_config_set_sideset_pins(&cfg,d->sck);
  uint64_t den=5u*(uint64_t)hz,div=((uint64_t)sys*256u+den-1u)/den;
  if(div<256||div>0xffffffu){unstarted(d);return false;}
  sm_config_set_clkdiv_int_frac(&cfg,(uint16_t)(div>>8),(uint8_t)div);
  d->actual_hz=(uint32_t)((uint64_t)sys*256u/(5u*div));
 }else{sm_config_set_clkdiv(&cfg,1.0f);d->actual_hz=0;}
 if(pio_sm_init(d->pio,d->sm,d->offset,&cfg)!=PICO_OK){unstarted(d);return false;}
 input(d->miso);
 if(worker(d)){
  input(d->ready);input(d->done);
  if(gpio_get(d->ready)||gpio_get(d->done)){unstarted(d);return false;}
  output(d->cs,true);output(d->req,false);output(d->stop,false);
 }else if(slave(d)){
  input(d->sck);if(gpio_get(d->sck)){unstarted(d);return false;}output(d->ready,false);
 }else input(d->ready);
 uint32_t driven=1u<<d->mosi;if(!slave(d))driven|=1u<<d->sck;
 pio_sm_set_pins_with_mask(d->pio,d->sm,0,driven);
 pio_sm_set_pindirs_with_mask(d->pio,d->sm,driven,driven|(1u<<d->miso));
 pio_gpio_init(d->pio,d->mosi);pio_gpio_init(d->pio,d->miso);
 if(!slave(d))pio_gpio_init(d->pio,d->sck);
 gpio_set_drive_strength(d->mosi,GPIO_DRIVE_STRENGTH_2MA);gpio_set_slew_rate(d->mosi,GPIO_SLEW_RATE_SLOW);
 if(!slave(d)){gpio_set_drive_strength(d->sck,GPIO_DRIVE_STRENGTH_2MA);gpio_set_slew_rate(d->sck,GPIO_SLEW_RATE_SLOW);}
 d->opened=true;d->phase=CM_PIO_IDLE;return true;
}
void cm_pio_link_quarantine(cm_pio_link *d,cm_link_status reason){
 if(!d||!d->opened||d->phase==CM_PIO_FAULT)return;
 cm_link_fault(d->link,reason);pio_sm_set_enabled(d->pio,d->sm,false);
 if(worker(d)){gpio_put(d->cs,true);gpio_put(d->req,false);gpio_put(d->stop,true);}
 if(slave(d))gpio_put(d->ready,false);
 else pio_sm_exec(d->pio,d->sm,pio_encode_nop()|pio_encode_sideset(1,0));
 d->phase=CM_PIO_FAULT;
 /* Never abort/free/unclaim unresolved DMA, or reset another port's PIO block. */
}
static bool start(cm_pio_link *d){
 if(dma_channel_is_busy((uint)d->dma_rx)||dma_channel_is_busy((uint)d->dma_tx))return false;
 pio_sm_set_enabled(d->pio,d->sm,false);pio_sm_clear_fifos(d->pio,d->sm);pio_sm_restart(d->pio,d->sm);
 pio_interrupt_clear(d->pio,d->sm);pio_interrupt_clear(d->pio,d->sm+4u);
 pio_sm_exec(d->pio,d->sm,pio_encode_jmp(d->offset));pio_sm_put(d->pio,d->sm,CM_LINK_SLOT_BYTES*8u-1u);
 dma_channel_config tx=dma_channel_get_default_config((uint)d->dma_tx),rx=dma_channel_get_default_config((uint)d->dma_rx);
 channel_config_set_transfer_data_size(&tx,DMA_SIZE_8);channel_config_set_transfer_data_size(&rx,DMA_SIZE_8);
 channel_config_set_read_increment(&tx,true);channel_config_set_write_increment(&tx,false);
 channel_config_set_read_increment(&rx,false);channel_config_set_write_increment(&rx,true);
 channel_config_set_dreq(&tx,pio_get_dreq(d->pio,d->sm,true));channel_config_set_dreq(&rx,pio_get_dreq(d->pio,d->sm,false));
 dma_channel_configure((uint)d->dma_rx,&rx,d->rx,&d->pio->rxf[d->sm],CM_LINK_SLOT_BYTES,false);
 dma_channel_configure((uint)d->dma_tx,&tx,&d->pio->txf[d->sm],d->tx,CM_LINK_SLOT_BYTES,false);
 __dmb();if(worker(d)){gpio_put(d->cs,false);busy_wait_us_32(2);}
 dma_start_channel_mask((1u<<(uint)d->dma_rx)|(1u<<(uint)d->dma_tx));pio_sm_set_enabled(d->pio,d->sm,true);
 /* Slave READY is delayed until PIO has driven first bit and reached WAIT. */
 d->phase=slave(d)?CM_PIO_WAIT_PREPARED:CM_PIO_DMA;return true;
}
static bool dma_ok(const cm_pio_link *d){
 return !dma_channel_hw_addr((uint)d->dma_tx)->transfer_count&&!dma_channel_hw_addr((uint)d->dma_rx)->transfer_count&&
 !(dma_channel_hw_addr((uint)d->dma_tx)->ctrl_trig&DMA_CH0_CTRL_TRIG_AHB_ERROR_BITS)&&
 !(dma_channel_hw_addr((uint)d->dma_rx)->ctrl_trig&DMA_CH0_CTRL_TRIG_AHB_ERROR_BITS)&&
 pio_sm_is_rx_fifo_empty(d->pio,d->sm)&&pio_sm_is_tx_fifo_empty(d->pio,d->sm);
}
static void complete(cm_pio_link *d,uint64_t now){
 pio_sm_set_enabled(d->pio,d->sm,false);
 cm_link_status e=cm_link_released(d->link,d->ticket,now);
 if(e!=CM_LINK_OK&&e!=CM_LINK_CANCEL_UNCERTAIN)cm_pio_link_quarantine(d,e);else d->phase=CM_PIO_IDLE;
}
void cm_pio_link_poll(cm_pio_link *d,uint64_t now){
 if(!d||!d->opened||d->phase==CM_PIO_FAULT)return;
 cm_link_tick(d->link,now);if(d->link->quarantined){cm_pio_link_quarantine(d,CM_LINK_DEADLINE);return;}
 switch(d->phase){
 case CM_PIO_IDLE:
  if(!cm_link_has_queued(d->link))return;
  if(worker(d)&&(gpio_get(d->ready)||gpio_get(d->done))){cm_pio_link_quarantine(d,CM_LINK_IO_ERROR);return;}
  if(cm_link_next(d->link,now,&d->ticket,&d->tx,&d->rx)!=CM_LINK_OK)return;
  if(slave(d)){if(!start(d))cm_pio_link_quarantine(d,CM_LINK_IO_ERROR);}
  else{if(worker(d))gpio_put(d->req,true);d->phase=CM_PIO_WAIT_READY;}
  return;
 case CM_PIO_WAIT_READY:
  if(worker(d)&&gpio_get(d->done)){cm_pio_link_quarantine(d,CM_LINK_IO_ERROR);return;}
  if(gpio_get(d->ready)&&!start(d))cm_pio_link_quarantine(d,CM_LINK_IO_ERROR);
  return;
 case CM_PIO_WAIT_PREPARED:
  if(pio_sm_get_pc(d->pio,d->sm)==d->offset+4u){__dmb();gpio_put(d->ready,true);d->phase=CM_PIO_DMA;}
  return;
 case CM_PIO_DMA:
  if(dma_channel_is_busy((uint)d->dma_rx)||dma_channel_is_busy((uint)d->dma_tx)||!pio_interrupt_get(d->pio,d->sm)){
   if(!slave(d)&&!gpio_get(d->ready))cm_pio_link_quarantine(d,CM_LINK_IO_ERROR);
   return;
  }
  __dmb();
  if(cm_link_dma_complete(d->link,d->ticket,CM_LINK_SLOT_BYTES,CM_LINK_SLOT_BYTES,dma_ok(d),now)!=CM_LINK_OK){
   cm_pio_link_quarantine(d,CM_LINK_IO_ERROR);return;
  }
  if(worker(d)){busy_wait_us_32(2);gpio_put(d->cs,true);gpio_put(d->req,false);d->phase=CM_PIO_WAIT_RELEASE;}
  else if(slave(d)){gpio_put(d->ready,false);d->phase=CM_PIO_WAIT_ACK;}
  else d->phase=CM_PIO_WAIT_RELEASE;
  return;
 case CM_PIO_WAIT_RELEASE:
  if(gpio_get(d->ready))return;
  if(!worker(d)){
   pio_sm_set_enabled(d->pio,d->sm,false);
   pio_sm_exec(d->pio,d->sm,pio_encode_nop()|pio_encode_sideset(1,1));busy_wait_us_32(5);
   pio_sm_exec(d->pio,d->sm,pio_encode_nop()|pio_encode_sideset(1,0));
  }
  complete(d,now);return;
 case CM_PIO_WAIT_ACK:
  if(pio_interrupt_get(d->pio,d->sm+4u))complete(d,now);
  return;
 default:return;
 }
}
