#include "gfx_flash_bank.h"

static bool read_flash(void *context,uint32_t address,uint8_t *out,uint32_t count) {
    gfx_flash_source *s=context;
    return s&&out&&count&&address<=s->bytes&&count<=s->bytes-address&&s->read_flash(s->context,address,out,count);
}
static bool refuse_write(void *context,uint32_t address,const uint8_t *in,uint32_t count) {
    (void)context;(void)address;(void)in;(void)count;return false;
}
static enum fr_status admit(void *context,const fr_frame *request) {
    (void)context;
    switch(request->type) {
        case FR_READ:case FR_CRC:case FR_STATUS:return FR_OK;
        default:return FR_DENIED;
    }
}
bool gfx_flash_bank_init(fr_bank *b,uint16_t bank_id,uint32_t bank_epoch,
    uint16_t owner,uint32_t owner_epoch,gfx_flash_source *s,fr_handle *handle) {
    if(!b||!handle||!s||!s->read_flash||!s->bytes||s->bytes>FR_CAPACITY) return false;
    uint32_t capacity=(s->bytes+FR_PAGE-1u)/FR_PAGE*FR_PAGE;
    fr_storage storage={.ctx=s,.read=read_flash,.write=refuse_write};
    if(!fr_bank_init_backend(b,bank_id,bank_epoch,&storage,capacity)||
        !fr_bank_bind(b,owner,owner_epoch)||
        fr_bank_local_alloc(b,owner,bank_epoch,s->bytes,FR_PAGE,handle)!=FR_OK) return false;
    /* A newly allocated first object is at zero. Import marks existing flash
     * pages initialized instead of invoking RAM lazy-zero writes. No raw pointer
     * crosses the storage abstraction; only explicitly addressed reads occur. */
    fr_object *object=&b->objects[handle->id-1u];
    if(object->base!=0) return false;
    for(uint32_t page=0;page<object->pages;++page) b->initialized[page/8u]|=(uint8_t)(1u<<(page%8u));
    if(fr_bank_local_seal(b,owner,bank_epoch,*handle)!=FR_OK) return false;
    fr_bank_set_extension(b,s,NULL,admit);return true;
}
