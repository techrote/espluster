#include "gfx_block_store.h"
#include <string.h>

static bool bounds(const gfx_block_store *s, uint32_t gen, uint32_t off, uint32_t n) {
    return s && s->generation && s->generation==gen && n && n<=GFX_STORE_BLOCK &&
        off<=s->capacity && n<=s->capacity-off;
}
bool gfx_store_read(gfx_block_store *s, uint32_t g, uint32_t off, uint8_t *out, uint32_t n) {
    return out && bounds(s,g,off,n) && s->read && s->read(s->context,off,out,n);
}
bool gfx_store_write(gfx_block_store *s, uint32_t g, uint32_t off, const uint8_t *in, uint32_t n) {
    return in && bounds(s,g,off,n) && !s->readonly && s->write && s->write(s->context,off,in,n);
}
bool gfx_cache_init(gfx_read_cache *c, gfx_block_store *s) {
    if(!c) return false;
    memset(c,0,sizeof *c);
    if(!s || !s->generation || !s->capacity || !s->read) return false;
    c->store=s; return true;
}
void gfx_cache_invalidate(gfx_read_cache *c) {
    if(c) for(unsigned i=0;i<GFX_STORE_CACHE_LINES;++i) c->lines[i].valid=false;
}
static gfx_cache_line *line(gfx_read_cache *c, uint32_t gen, uint32_t address) {
    if(!c || !c->store || c->quarantined || c->store->generation!=gen || address>=c->store->capacity) return NULL;
    uint32_t base=address/GFX_STORE_BLOCK*GFX_STORE_BLOCK;
    for(unsigned i=0;i<GFX_STORE_CACHE_LINES;++i) {
        gfx_cache_line *l=&c->lines[i];
        if(l->valid && l->generation==gen && l->address==base) { ++c->hits; return l; }
    }
    ++c->misses;
    gfx_cache_line *l=&c->lines[c->next]; c->next=(c->next+1u)%GFX_STORE_CACHE_LINES;
    l->valid=false; l->address=base; l->generation=gen;
    l->size=c->store->capacity-base; if(l->size>GFX_STORE_BLOCK) l->size=GFX_STORE_BLOCK;
    if(!gfx_store_read(c->store,gen,base,l->data,l->size)) {
        ++c->faults; c->quarantined=true; gfx_cache_invalidate(c); return NULL;
    }
    c->backend_bytes+=l->size; l->valid=true; return l;
}
bool gfx_cache_read(gfx_read_cache *c, uint32_t gen, uint32_t off, uint8_t *out, uint32_t n) {
    if(!c || !out || !bounds(c->store,gen,off,n) || c->quarantined) return false;
    while(n) {
        gfx_cache_line *l=line(c,gen,off); if(!l) return false;
        uint32_t at=off-l->address, take=l->size-at; if(take>n) take=n;
        memcpy(out,l->data+at,take); out+=take; off+=take; n-=take;
    }
    return true;
}
bool gfx_cache_prefetch(gfx_read_cache *c, uint32_t gen, uint32_t off) {
    if(!c) return false;
    ++c->prefetches; return line(c,gen,off)!=NULL;
}
bool gfx_stream_open(gfx_block_stream *s, gfx_read_cache *c, uint32_t gen,
    uint32_t cancel, uint32_t off, uint32_t n) {
    if(!s) return false;
    s->valid=false;
    if(!c || !c->store || c->quarantined || !cancel || !gen || c->store->generation!=gen ||
        !n || off>c->store->capacity || n>c->store->capacity-off) return false;
    memset(s,0,sizeof *s); s->cache=c; s->generation=gen; s->cancellation_generation=cancel;
    s->start=off; s->size=n; s->crc_state=UINT32_MAX; s->valid=true; return true;
}
bool gfx_stream_next(gfx_block_stream *s, uint32_t cancel, uint8_t *out, uint32_t cap, uint32_t *written) {
    if(written) *written=0;
    if(!s || !written || !out || !cap) return false;
    if(!s->valid || cancel!=s->cancellation_generation) { s->valid=false; return false; }
    if(s->complete) return true;
    uint32_t n=s->size-s->consumed; if(n>GFX_STORE_BLOCK) n=GFX_STORE_BLOCK; if(n>cap) n=cap;
    if(!gfx_cache_read(s->cache,s->generation,s->start+s->consumed,out,n)) { s->valid=false; return false; }
    for(uint32_t i=0;i<n;++i) {
        s->crc_state^=out[i];
        for(unsigned bit=0;bit<8;++bit)
            s->crc_state=(s->crc_state>>1)^(UINT32_C(0xedb88320)&(uint32_t)-(int32_t)(s->crc_state&1u));
    }
    s->consumed+=n; *written=n; s->complete=s->consumed==s->size; return true;
}
bool gfx_stream_verified(const gfx_block_stream *s, uint32_t crc) {
    return s && s->valid && s->complete && (s->crc_state^UINT32_MAX)==crc;
}
void gfx_stream_cancel(gfx_block_stream *s) { if(s) s->valid=false; }
