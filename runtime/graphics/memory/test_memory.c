#include "gfx_memory_test.h"
#include "gfx_block_store.h"
#include "gfx_codecs.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct { uint8_t bytes[4096]; unsigned calls; bool fail; } backend;
static bool read_block(void *p,uint32_t off,uint8_t *out,uint32_t n) {
    backend *b=p;++b->calls;if(b->fail)return false;
    assert(off<=sizeof b->bytes&&n<=sizeof b->bytes-off);memcpy(out,b->bytes+off,n);return true;
}
static bool write_block(void *p,uint32_t off,const uint8_t *in,uint32_t n) {
    backend *b=p;++b->calls;if(b->fail)return false;
    assert(off<=sizeof b->bytes&&n<=sizeof b->bytes-off);memcpy(b->bytes+off,in,n);return true;
}
int main(void) {
    uint8_t buf[4100],out[4096];gfx_memory_verification v;
    for(unsigned pattern=0;pattern<=GFX_MEM_PSEUDORANDOM;++pattern) {
        memset(buf,0x7e,sizeof buf);
        assert(gfx_memory_fill(buf+1,4097,(enum gfx_memory_pattern)pattern,0x12345678));
        assert(gfx_memory_verify(buf+1,4097,(enum gfx_memory_pattern)pattern,0x12345678,&v));
        assert(v.crc32==gfx_codec_crc32(buf+1,4097));
        assert(buf[0]==0x7e&&buf[4098]==0x7e);
        buf[1+3073]^=1;
        assert(!gfx_memory_verify(buf+1,4097,(enum gfx_memory_pattern)pattern,0x12345678,&v));
        assert(v.mismatches==1&&v.first_offset==3073);
    }
    backend b={0};for(unsigned i=0;i<sizeof b.bytes;++i)b.bytes[i]=(uint8_t)(i*17+3);
    gfx_block_store store={.context=&b,.capacity=4096,.generation=7,.readonly=false,.read=read_block,.write=write_block};
    gfx_read_cache cache;assert(gfx_cache_init(&cache,&store));
    assert(gfx_cache_read(&cache,7,850,out,300));assert(!memcmp(out,b.bytes+850,300));
    assert(b.calls==2);
    assert(gfx_cache_read(&cache,7,850,out,300)&&b.calls==2);
    assert(!gfx_cache_read(&cache,6,0,out,10));
    assert(!gfx_cache_read(&cache,7,4000,out,100));
    assert(!gfx_store_write(&store,7,UINT32_MAX,out,100));
    store.readonly=true;assert(!gfx_store_write(&store,7,0,out,100));store.readonly=false;
    gfx_cache_invalidate(&cache);memset(out,0x83,12);assert(gfx_store_write(&store,7,10,out,12));
    assert(gfx_cache_read(&cache,7,10,out,12)&&out[0]==0x83);
    gfx_block_stream stream;assert(gfx_stream_open(&stream,&cache,7,2,0,4096));
    unsigned total=0;uint32_t n=0;
    while(!stream.complete) { assert(gfx_stream_next(&stream,2,out+total,130,&n));total+=n; }
    assert(total==4096&&!memcmp(out,b.bytes,4096));
    assert(gfx_stream_verified(&stream,gfx_codec_crc32(b.bytes,4096)));
    assert(!gfx_stream_verified(&stream,gfx_codec_crc32(b.bytes,4096)^1));
    assert(gfx_stream_next(&stream,2,out,130,&n)&&n==0);
    assert(!gfx_stream_open(&stream,&cache,7,2,UINT32_MAX,2)&&!stream.valid);
    assert(gfx_stream_open(&stream,&cache,7,2,0,4096));
    assert(!gfx_stream_next(&stream,3,out,130,&n)&&!stream.valid&&n==0);
    assert(gfx_stream_open(&stream,&cache,7,4,0,4096));gfx_stream_cancel(&stream);
    assert(!gfx_stream_next(&stream,4,out,130,&n));
    gfx_cache_invalidate(&cache);b.fail=true;
    assert(!gfx_cache_read(&cache,7,0,out,10)&&cache.quarantined);
    b.fail=false;assert(!gfx_cache_read(&cache,7,0,out,10));
    ++store.generation;assert(gfx_cache_init(&cache,&store));
    assert(gfx_cache_read(&cache,8,0,out,10));assert(gfx_cache_prefetch(&cache,8,960));
    puts("{\"suite\":\"gfx-memory\",\"measurement_class\":\"host_functional\",\"negative_controls\":[\"bitflip\",\"wrong_generation\",\"bounds\",\"readonly_write\",\"cancel\",\"backend_fault\",\"bad_stream_crc\"],\"status\":\"pass\"}");
    return 0;
}
