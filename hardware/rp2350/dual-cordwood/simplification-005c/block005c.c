#include "block005c.h"
#include <string.h>
/* Single serialized owner; never publish data from a failed read. No physical
 * guarantees are inferred from this block adapter. A terminal fault requires
 * a new externally admitted session; no in-place recovery or replay. */
bool b005c_init(b005c_storage *s,const b005c_bus *bus){
    if(!s||!bus||!bus->identify||!bus->read16||!bus->write12||!bus->stop)return false;
    b005c_bus copied=*bus;memset(s,0,sizeof *s);s->bus=copied;return true;
}
void b005c_stop(b005c_storage *s){
    if(s&&!s->terminal){s->terminal=true;s->identified=false;s->bus.stop(s->bus.ctx);}
}
bool b005c_identify(b005c_storage *s,uint8_t id[8]){
    if(!s||!id||s->terminal||s->identified)return false;
    if(!s->bus.identify(s->bus.ctx,id)||id[1]!=0x5d||(id[2]>>5)!=2u){b005c_stop(s);return false;}
    s->identified=true;return true;
}
static bool span(b005c_storage *s,uint32_t off,uint32_t n){return s&&s->identified&&!s->terminal&&off<=B005C_CAPACITY&&n<=B005C_CAPACITY-off;}
static uint32_t block_base(uint32_t off,uint32_t width){uint32_t page=off-(off%B005C_PAGE),base=page+((off-page)/width)*width,limit=page+B005C_PAGE-width;return base>limit?limit:base;}
bool b005c_read(b005c_storage *s,uint32_t off,uint8_t *out,uint32_t n){
    if(!span(s,off,n)||(!out&&n))return false;
    while(n){uint8_t b[16];uint32_t base=block_base(off,16),skip=off-base,take=16-skip;if(take>n)take=n;
        if(!s->bus.read16(s->bus.ctx,base,b)){b005c_stop(s);return false;}
        memcpy(out,b+skip,take);out+=take;off+=take;n-=take;}
    return true;
}
bool b005c_write(b005c_storage *s,uint32_t off,const uint8_t *in,uint32_t n){
    if(!span(s,off,n)||(!in&&n))return false;
    while(n){uint8_t b[12];uint32_t base=block_base(off,12),skip=off-base,take=12-skip;if(take>n)take=n;
        if((skip||take!=12)&&!b005c_read(s,base,b,12))return false;
        memcpy(b+skip,in,take);
        if(!s->bus.write12(s->bus.ctx,base,b)){b005c_stop(s);return false;}
        in+=take;off+=take;n-=take;}
    return true;
}
