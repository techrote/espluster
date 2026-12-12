#include "memory_app.h"
#include "gfx_memory_console.h"
#include "fabric.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

/* Diagnostic envelope only; enclosed bytes are unchanged ESPluster v0. */
static fr_bank bank_state;
static uint8_t request_slot[FR_SLOT],reply_slot[FR_SLOT];
static char slot_line[2+FR_SLOT*2+1];
static int nibble(char c) {
    if(c>='0'&&c<='9')return c-'0';
    if(c>='a'&&c<='f')return c-'a'+10;
    return -1;
}
bool gfx_memory_appliance(const char *token,uint16_t client,uint16_t bank,
    uint32_t client_epoch,uint32_t bank_epoch,uint32_t capacity) {
    uint32_t caps=heap_caps_get_free_size(MALLOC_CAP_SPIRAM)>=capacity?
        (MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT):(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    uint8_t *memory=heap_caps_malloc(capacity,caps);
    if(!memory || !fr_bank_init(&bank_state,bank,bank_epoch,memory,capacity) ||
        !fr_bank_bind(&bank_state,client,client_epoch)) { heap_caps_free(memory);return false; }
    gfx_console_printf("GFX_APPLIANCE_ARMED {\"token\":\"%s\",\"bank\":%u,\"bank_epoch\":%"PRIu32","
        "\"client\":%u,\"client_epoch\":%"PRIu32",\"capacity\":%"PRIu32","
        "\"storage\":\"%s\",\"transport\":\"console_hex_espl_v0\",\"max_block\":960,"
        "\"duration_limit_s\":600,\"role_features\":255,\"physical_admission\":false}\n",
        token,(unsigned)bank,bank_epoch,(unsigned)client,client_epoch,capacity,
        (caps&MALLOC_CAP_SPIRAM)?"native_psram":"internal_sram");gfx_console_flush();
    uint64_t start=(uint64_t)esp_timer_get_time(),line_started=0;
    unsigned count=0;bool overflow=false,ok=true;uint32_t exchanges=0,rejected=0;
    while(gfx_console_ok()&&(uint64_t)esp_timer_get_time()-start<UINT64_C(600000000)) {
        uint64_t current=(uint64_t)esp_timer_get_time();
        if(count&&current-line_started>UINT64_C(5000000)) { ok=false;gfx_console_puts("GFX_APPLIANCE_STOP truncated_slot_timeout");break; }
        int ch=gfx_console_getchar();if(ch==EOF){vTaskDelay(1);continue;}
        if(ch=='\n'||ch=='\r') {
            if(!count&&!overflow)continue;
            slot_line[count]=0;
            if(!overflow&&!strcmp(slot_line,"STOP"))break;
            bool valid=!overflow&&count==2+FR_SLOT*2&&slot_line[0]=='X'&&slot_line[1]==' ';
            if(valid) for(unsigned i=0;i<FR_SLOT;++i) {
                int hi=nibble(slot_line[2+2*i]),lo=nibble(slot_line[3+2*i]);
                if(hi<0||lo<0){valid=false;break;}request_slot[i]=(uint8_t)((hi<<4)|lo);
            }
            if(valid&&fr_bank_exchange(&bank_state,client,request_slot,FR_SLOT,reply_slot)) {
                static const char hex[]="0123456789abcdef";
                for(unsigned i=0;i<FR_SLOT;++i){slot_line[2+2*i]=hex[reply_slot[i]>>4];slot_line[3+2*i]=hex[reply_slot[i]&15];}
                slot_line[0]='Y';slot_line[1]=' ';slot_line[2+FR_SLOT*2]=0;
                gfx_console_puts(slot_line);++exchanges;
            } else { gfx_console_puts("GFX_APPLIANCE_REFUSED invalid_or_out_of_sequence_slot");++rejected; }
            gfx_console_flush();count=0;overflow=false;
        } else if(!overflow&&ch>=32&&ch<=126&&count<sizeof slot_line-1) {
            if(!count)line_started=current;
            slot_line[count++]=(char)ch;
        } else overflow=true;
    }
    gfx_console_printf("GFX_APPLIANCE_RESULT {\"token\":\"%s\",\"exchanges\":%"PRIu32",\"rejected\":%"PRIu32","
        "\"read_bytes\":%"PRIu64",\"write_bytes\":%"PRIu64",\"replayed\":%"PRIu64",\"ok\":%s}\n",
        token,exchanges,rejected,bank_state.stats.read_bytes,bank_state.stats.write_bytes,bank_state.stats.replayed,ok?"true":"false");
    /* Console exchange is synchronous. No DMA ownership remains at release. */
    heap_caps_free(memory);return ok&&gfx_console_ok();
}
