#include "fabric.h"
#include <string.h>
static uint32_t bound_epoch(const fr_bank *b,uint16_t peer){
    for(unsigned i=0;i<FR_PEERS;i++)if(b->peers[i].id==peer)return b->peers[i].epoch;
    return 0;
}
static bool bound(const fr_fd *d){
    return d&&d->bank&&d->bank->epoch==d->bank_epoch&&
        d->peer_epoch&&bound_epoch(d->bank,d->peer)==d->peer_epoch;
}
static void idle(fr_fd *d){
    fr_frame f={.type=FR_IDLE,.src=d->bank->id,.dst=d->peer,.epoch=d->bank->epoch};
    (void)fr_encode((uint8_t *)d->tx,&f);
}
bool fr_fd_init(fr_fd *d,fr_bank *b,uint16_t peer){
    if(!d||!b||!peer||peer==b->id||!bound_epoch(b,peer))return false;
    memset(d,0,sizeof *d);d->bank=b;d->peer=peer;d->bank_epoch=b->epoch;d->peer_epoch=bound_epoch(b,peer);idle(d);return true;
}
bool fr_fd_prepare(fr_fd *d,uint32_t *ticket,const uint8_t **tx,uint8_t **rx){
    if(!bound(d)||!ticket||!tx||!rx||d->state!=FR_FD_FREE||d->ticket==UINT32_MAX)return false;
    d->ticket++;d->state=FR_FD_PREPARED;*ticket=d->ticket;
    *tx=(const uint8_t *)d->tx;*rx=(uint8_t *)d->rx;return true;
}
bool fr_fd_queued(fr_fd *d,uint32_t ticket){
    if(!bound(d)||d->state!=FR_FD_PREPARED||ticket!=d->ticket)return false;
    d->state=FR_FD_QUEUED;return true;
}
bool fr_fd_ready(const fr_fd *d){return bound(d)&&d->state==FR_FD_QUEUED;}
bool fr_fd_complete(fr_fd *d,uint32_t ticket,size_t bytes){
    if(!d||d->state!=FR_FD_QUEUED||ticket!=d->ticket)return false;
    d->state=FR_FD_FREE; /* driver confirmed ownership returned */
    if(!bound(d)){d->bad_slots++;idle(d);return false;}
    fr_frame f;
    if(fr_decode((const uint8_t *)d->rx,bytes,&f)&&f.type==FR_IDLE&&
       f.src==d->peer&&f.dst==d->bank->id&&f.epoch==d->peer_epoch&&!f.seq&&!f.ack&&!f.job&&!f.len&&!f.credit){
        idle(d);return true;
    }
    if(!fr_bank_exchange(d->bank,d->peer,(const uint8_t *)d->rx,bytes,(uint8_t *)d->tx)){
        d->bad_slots++;idle(d);return false;
    }
    return true;
}
bool fr_fd_drain(fr_fd *d,uint32_t ticket,bool confirmed){
    if(!d||!confirmed||d->state==FR_FD_FREE||ticket!=d->ticket)return false;
    d->state=FR_FD_FREE;idle(d);return true;
}
