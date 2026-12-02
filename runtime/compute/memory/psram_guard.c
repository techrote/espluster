#include "psram_guard.h"
#include <string.h>
bool cm_psram_make_profile(uint32_t hz,uint32_t requested,cm_psram_profile *out){
    if(!out||hz<120000000u||hz>150000000u||requested<5000000u||requested>25000000u)return false;
    memset(out,0,sizeof *out);
    out->sys_hz=hz;out->requested_hz=requested;
    out->memory_div=(uint16_t)((hz+requested-1u)/requested);
    out->direct_div=(uint16_t)((hz+24999999u)/25000000u);
    out->nominal_hz=hz/out->memory_div;
    out->max_select=1;out->min_deselect=8;return true;
}
bool cm_psram_init(cm_psram *m,const cm_psram_io *io,const cm_psram_profile *profile){
    cm_psram_profile expected;
    if(!m||!io||!io->probe||!io->read||!io->write||!io->stop||!profile||
       !cm_psram_make_profile(profile->sys_hz,profile->requested_hz,&expected)||
       profile->memory_div!=expected.memory_div||profile->direct_div!=expected.direct_div||
       profile->nominal_hz!=expected.nominal_hz||profile->max_select!=expected.max_select||
       profile->min_deselect!=expected.min_deselect)return false;
    cm_psram_io copied=*io;cm_psram_profile p=*profile;
    memset(m,0,sizeof *m);m->io=copied;m->profile=p;m->state=CM_PSRAM_IDLE;
    m->first_bad_address=UINT32_MAX;return true;
}
bool cm_psram_arm(cm_psram *m,uint32_t key,bool admitted){
    if(!m||m->state!=CM_PSRAM_IDLE||key!=CM_PSRAM_ARM_KEY||!admitted)return false;
    m->state=CM_PSRAM_ARMED;return true;
}
void cm_psram_quarantine(cm_psram *m){
    if(m&&m->state!=CM_PSRAM_QUARANTINED){
        m->errors++;m->verified_bytes=0;m->state=CM_PSRAM_QUARANTINED;m->io.stop(m->io.ctx);
    }
}
void cm_psram_stop(cm_psram *m){
    if(m){m->verified_bytes=0;m->state=CM_PSRAM_STOPPED;m->io.stop(m->io.ctx);}
}
bool cm_psram_probe(cm_psram *m){
    if(!m||m->state!=CM_PSRAM_ARMED)return false;
    if(!m->io.probe(m->io.ctx,&m->profile,m->id)||
       m->id[1]!=0x5du||(m->id[2]>>5)!=2u){
        cm_psram_quarantine(m);return false;
    }
    m->state=CM_PSRAM_IDENTIFIED;return true;
}
uint8_t cm_psram_pattern(uint32_t a,uint32_t seed,unsigned pass){
    uint32_t v=a*UINT32_C(0x9e3779b1)^seed;
    v^=v>>16;v*=UINT32_C(0x85ebca6b);v^=v>>13;
    return (uint8_t)(pass?~v:v);
}
static bool transfer(cm_psram *m,uint32_t off,uint8_t *out,const uint8_t *in,uint32_t n){
    bool ok;m->transactions++;
    if(out){ok=m->io.read(m->io.ctx,off,out,n);if(ok)m->read_bytes+=n;}
    else {ok=m->io.write(m->io.ctx,off,in,n);if(ok)m->write_bytes+=n;}
    if(!ok)cm_psram_quarantine(m);
    return ok;
}
bool cm_psram_verify(cm_psram *m,uint32_t bytes,uint32_t seed){
    if(!m||m->state!=CM_PSRAM_IDENTIFIED||!bytes||bytes>CM_PSRAM_BYTES||bytes%CM_PSRAM_TEST_BLOCK)return false;
    uint8_t block[CM_PSRAM_TEST_BLOCK];
    for(unsigned pass=0;pass<2;pass++){
        for(uint32_t a=0;a<bytes;a+=sizeof block){
            for(uint32_t i=0;i<sizeof block;i++)block[i]=cm_psram_pattern(a+i,seed,pass);
            if(!transfer(m,a,NULL,block,sizeof block))return false;
        }
        for(uint32_t a=0;a<bytes;a+=sizeof block){
            if(!transfer(m,a,block,NULL,sizeof block))return false;
            for(uint32_t i=0;i<sizeof block;i++){
                uint8_t e=cm_psram_pattern(a+i,seed,pass);
                if(block[i]!=e){m->first_bad_address=a+i;m->expected=e;m->observed=block[i];cm_psram_quarantine(m);return false;}
            }
            m->verified_words+=sizeof block/4u;
        }
    }
    uint32_t random=seed;
    for(unsigned i=0;i<512;i++){
        random=random*UINT32_C(1664525)+UINT32_C(1013904223);
        uint32_t a=random%bytes;
        if(!transfer(m,a,block,NULL,1))return false;
        uint8_t e=cm_psram_pattern(a,seed,1);
        if(block[0]!=e){m->first_bad_address=a;m->expected=e;m->observed=block[0];cm_psram_quarantine(m);return false;}
    }
    m->verified_bytes=bytes;m->state=CM_PSRAM_READY;return true;
}
static bool span(const cm_psram *m,uint32_t off,uint32_t n){
    return m&&m->state==CM_PSRAM_READY&&n&&n<=FR_BLOCK&&
        off<=m->verified_bytes&&n<=m->verified_bytes-off;
}
static bool backend_read(void *ctx,uint32_t off,uint8_t *out,uint32_t n){
    cm_psram *m=(cm_psram *)ctx;
    return out&&span(m,off,n)&&transfer(m,off,out,NULL,n);
}
static bool backend_write(void *ctx,uint32_t off,const uint8_t *in,uint32_t n){
    cm_psram *m=(cm_psram *)ctx;
    return in&&span(m,off,n)&&transfer(m,off,NULL,in,n);
}
bool cm_psram_storage(cm_psram *m,fr_storage *out,uint32_t *capacity){
    if(!m||!out||!capacity||m->state!=CM_PSRAM_READY||!m->verified_bytes)return false;
    out->ctx=m;out->read=backend_read;out->write=backend_write;*capacity=m->verified_bytes;return true;
}
