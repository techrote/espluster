#include "gfx_flash_bank.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint8_t source[2001];
static bool reading(void *context,uint32_t offset,uint8_t *out,uint32_t count) {
    (void)context;assert(offset<=sizeof source&&count<=sizeof source-offset);memcpy(out,source+offset,count);return true;
}
int main(void) {
    for(unsigned i=0;i<sizeof source;++i)source[i]=(uint8_t)(i*29);
    gfx_flash_source flash={.context=NULL,.bytes=sizeof source,.read_flash=reading};
    fr_bank bank;fr_handle handle;
    assert(gfx_flash_bank_init(&bank,2,5,1,9,&flash,&handle));
    uint8_t out[FR_BLOCK],body[16],reply[FR_SLOT];
    assert(fr_bank_local_read(&bank,1,5,handle,1980,out,21)==FR_OK&&!memcmp(out,source+1980,21));
    assert(fr_bank_local_read(&bank,1,5,handle,1980,out,22)==FR_BOUNDS);
    assert(fr_bank_local_write(&bank,1,5,handle,0,out,20)==FR_DENIED);
    fr_client c;assert(fr_client_init(&c,1,2,9,5));
    fr_put32(body,1024);fr_put32(body+4,256);
    assert(fr_client_begin(&c,FR_ALLOC,body,8,1));
    assert(fr_bank_exchange(&bank,1,c.request,FR_SLOT,reply));fr_frame f;
    assert(fr_client_accept(&c,reply,FR_SLOT,&f)&&fr_get16(f.payload)==FR_DENIED);
    fr_put32(body,handle.id);fr_put32(body+4,handle.generation);fr_put32(body+8,940);fr_put32(body+12,960);
    assert(fr_client_begin(&c,FR_READ,body,16,2));assert(fr_bank_exchange(&bank,1,c.request,FR_SLOT,reply));
    assert(fr_client_accept(&c,reply,FR_SLOT,&f)&&fr_get16(f.payload)==FR_OK);
    assert(f.len==964&&!memcmp(f.payload+4,source+940,960));
    uint8_t saved[FR_SLOT];memcpy(saved,reply,FR_SLOT);
    assert(fr_bank_exchange(&bank,1,c.request,FR_SLOT,reply)&&!memcmp(saved,reply,FR_SLOT));
    assert(bank.stats.replayed==1);
    puts("{\"suite\":\"gfx-flash-bank\",\"measurement_class\":\"host_functional\",\"status\":\"pass\",\"cases\":[\"immutable_import\",\"unaligned_tail_read\",\"bounds\",\"mutation_denial\",\"wire_read\",\"exact_replay\"]}");
    return 0;
}
