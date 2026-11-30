#include "fabric.h"
#include <string.h>
static bool matches(const fr_master *m){
    const fr_client *c=m?m->client:NULL;
    return c&&c->id==m->local&&c->bank==m->remote&&c->epoch==m->client_epoch&&
        c->bank_epoch==m->bank_epoch;
}
static bool pending(const fr_master *m){
    return matches(m)&&m->client->pending&&m->client->next==m->seq;
}
bool fr_master_init(fr_master *m,fr_client *c){
    if(!m||!c||!c->id||!c->bank||c->id==c->bank||!c->epoch||!c->bank_epoch)return false;
    memset(m,0,sizeof *m);m->client=c;m->local=c->id;m->remote=c->bank;
    m->client_epoch=c->epoch;m->bank_epoch=c->bank_epoch;return true;
}
bool fr_master_start(fr_master *m,uint64_t now,uint64_t deadline){
    if(!matches(m)||!m->client->pending||m->state!=FR_FD_FREE||
       m->result==FR_MASTER_RUNNING||deadline<=now||now<m->last_now||
       m->ticket==UINT32_MAX)return false;
    m->seq=m->client->next;m->deadline=deadline;m->last_now=now;
    m->result=FR_MASTER_RUNNING;m->sends=0;m->polls=0;m->send_next=true;return true;
}
static void unknown(fr_master *m){m->result=FR_MASTER_UNKNOWN;}
bool fr_master_prepare(fr_master *m,uint64_t now,uint32_t *ticket,const uint8_t **tx,uint8_t **rx){
    if(!m||!ticket||!tx||!rx||m->result!=FR_MASTER_RUNNING||m->state!=FR_FD_FREE||
       now<m->last_now)return false;
    m->last_now=now;
    if(!pending(m)||now>=m->deadline||m->ticket==UINT32_MAX){unknown(m);return false;}
    if(m->send_next){
        if(m->sends>=FR_MASTER_SEND_LIMIT){unknown(m);return false;}
        memcpy(m->tx,fr_client_retry(m->client),FR_SLOT);
    }else{
        fr_frame poll={.type=FR_IDLE,.src=m->local,.dst=m->remote,.epoch=m->client_epoch};
        if(!fr_encode((uint8_t *)m->tx,&poll)){unknown(m);return false;}
    }
    memset(m->rx,0,FR_SLOT);m->prepared_send=m->send_next;m->ticket++;
    m->state=FR_FD_PREPARED;*ticket=m->ticket;*tx=(const uint8_t *)m->tx;*rx=(uint8_t *)m->rx;return true;
}
bool fr_master_queued(fr_master *m,uint32_t ticket){
    if(!m||m->state!=FR_FD_PREPARED||ticket!=m->ticket||!pending(m))return false;
    m->state=FR_FD_QUEUED;
    if(m->prepared_send){m->sends++;m->polls=0;}else m->polls++;
    return true;
}
bool fr_master_complete(fr_master *m,uint32_t ticket,size_t bytes,uint64_t now){
    if(!m||m->state!=FR_FD_QUEUED||ticket!=m->ticket)return false;
    m->state=FR_FD_FREE; /* actual driver ownership has returned */
    if(now<m->last_now||!pending(m)){unknown(m);return false;}
    m->last_now=now;fr_frame reply;
    /* A valid response even after deadline resolves ambiguity. No new send
     * follows a late valid reply. An invalid/short response never advances. */
    if(bytes==FR_SLOT&&fr_client_accept(m->client,(const uint8_t *)m->rx,bytes,&reply)){
        m->result=FR_MASTER_DONE;return true;
    }
    if(now>=m->deadline){unknown(m);return true;}
    if(m->prepared_send){m->send_next=false;}
    else if(m->polls>=FR_MASTER_POLL_LIMIT){
        if(m->sends>=FR_MASTER_SEND_LIMIT)unknown(m);
        else m->send_next=true;
    }
    return true;
}
bool fr_master_abort(fr_master *m,uint32_t ticket,bool confirmed){
    if(!m||!confirmed||m->result!=FR_MASTER_RUNNING||ticket!=m->ticket)return false;
    /* If PREPARED/QUEUED, the caller explicitly confirms driver drain.
     * A possibly executed request remains pending; no new sequence. */
    m->state=FR_FD_FREE;unknown(m);return true;
}
bool fr_master_reply(const fr_master *m,fr_frame *f){
    return m&&f&&m->result==FR_MASTER_DONE&&m->state==FR_FD_FREE&&matches(m)&&
        fr_decode((const uint8_t *)m->rx,FR_SLOT,f);
}
