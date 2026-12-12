/* No display pins, flash writes, networking, transport GPIO or self-started runs. */
#include "memory_app.h"
#include "gfx_memory_console.h"
#include "fabric.h"
#include "esp_chip_info.h"
#include "esp_heap_caps.h"
#include "esp_idf_version.h"
#include "esp_psram.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#ifndef GFX_SOURCE_SHA
#define GFX_SOURCE_SHA "unverified-local-build"
#endif
#ifndef GFX_MEMORY_PROFILE
#define GFX_MEMORY_PROFILE "conditional-s3-internal-control"
#endif
#ifndef GFX_MEMORY_APPLIANCE
#define GFX_MEMORY_APPLIANCE 0
#endif
#ifndef CONFIG_SPIRAM_SPEED
#define CONFIG_SPIRAM_SPEED 0
#endif
#ifndef CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL
#define CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL 0
#endif
#if defined(CONFIG_SPIRAM_MODE_OCT)
#define MEMORY_MODE "octal_ddr"
#elif defined(CONFIG_SPIRAM_MODE_QUAD)
#define MEMORY_MODE "quad_sdr"
#else
#define MEMORY_MODE "none"
#endif

void gfx_memory_identify(const char *token) {
    esp_chip_info_t chip; esp_chip_info(&chip);
    size_t detected=0;
#if defined(CONFIG_SPIRAM)
    if(esp_psram_is_initialized()) detected=esp_psram_get_size();
#endif
    gfx_console_printf("GFX_MEMORY_ID {\"token\":\"%s\",\"source\":\"%s\",\"sdk\":\"%s\",\"profile\":\"%s\","
        "\"role\":\"%s\",\"chip_revision\":%u,\"cores\":%u,\"memory_mode\":\"%s\","
        "\"requested_psram_mhz\":%u,\"measured_psram_mhz\":null,\"detected_psram_bytes\":%u,"
        "\"allocator_psram_bytes\":%u,\"free_psram_bytes\":%u,\"largest_psram_block\":%u,"
        "\"free_internal_bytes\":%u,\"largest_internal_block\":%u,\"reserved_internal_config_bytes\":%u,"
        "\"fabric_bank_metadata_bytes\":%u,\"physical_admission\":false}\n",
        token,GFX_SOURCE_SHA,esp_get_idf_version(),GFX_MEMORY_PROFILE,
        GFX_MEMORY_APPLIANCE?"appliance":"characterise",(unsigned)chip.revision,(unsigned)chip.cores,MEMORY_MODE,
        (unsigned)CONFIG_SPIRAM_SPEED,(unsigned)detected,
        (unsigned)heap_caps_get_total_size(MALLOC_CAP_SPIRAM),(unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM),
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        (unsigned)CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL,(unsigned)sizeof(fr_bank));
    gfx_console_flush();
}
static bool token_valid(const char *s) {
    if(strlen(s)!=16) return false;
    for(unsigned i=0;i<16;++i) if(!((s[i]>='0'&&s[i]<='9')||(s[i]>='a'&&s[i]<='f'))) return false;
    return true;
}
static bool numbers(const char *s,uint32_t *v,unsigned count) {
    for(unsigned i=0;i<count;++i) {
        if(i && *s++!=' ') return false;
        if(*s<'0'||*s>'9') return false;
        uint32_t n=0;
        while(*s>='0'&&*s<='9') { uint32_t d=(uint32_t)(*s++-'0'); if(n>(UINT32_MAX-d)/10u)return false; n=n*10+d; }
        v[i]=n;
    }
    return *s==0;
}
void app_main(void) {
    if(!gfx_console_init()) return;
    char line[160],token[17]={0}; unsigned n=0; bool overflow=false;
    gfx_console_puts("ESPL GRAPHICS MEMORY LAB DRAFT/HOLD; idle. IDENT <16 lowercase hex>.");
    gfx_console_puts(GFX_MEMORY_APPLIANCE ?
        "ARMM <token> CLIENT BANK CLIENT_EPOCH BANK_EPOCH CAPACITY_BYTES (finite session)." :
        "BENCH <token> REPEATS MAX_BLOCK_BYTES (1..5, 4096..4194304; finite campaign).");
    /* Startup text fits the owned TX ring. Do not wait for a USB reader before
     * its first IDENT command: the board may boot before the host opens it. */
    for(;;) {
        int ch=gfx_console_getchar(); if(ch==EOF) {  vTaskDelay(1); continue; }
        if(ch=='\n'||ch=='\r') {
            if(!n&&!overflow) continue;
            line[n]=0;
            if(!overflow&&!strncmp(line,"IDENT ",6)&&token_valid(line+6)) {
                memcpy(token,line+6,17); gfx_memory_identify(token);
            } else if(!overflow&&token_valid(token)&&!strncmp(line,"BENCH ",6)&&
                strlen(line)>23&&!memcmp(line+6,token,16)&&line[22]==' '&&!GFX_MEMORY_APPLIANCE) {
                uint32_t v[2];
                if(numbers(line+23,v,2)&&v[0]>=1&&v[0]<=5&&v[1]>=4096&&v[1]<=4194304) {
                    bool ok=gfx_memory_run(token,v[0],v[1])&&gfx_console_ok();
                    gfx_console_printf("GFX_MEMORY_END {\"token\":\"%s\",\"ok\":%s,\"physical_admission\":false}\n",token,ok?"true":"false");
                } else gfx_console_puts("GFX_MEMORY_REFUSED invalid_bounded_parameters");
            } else if(!overflow&&token_valid(token)&&!strncmp(line,"ARMM ",5)&&
                strlen(line)>22&&!memcmp(line+5,token,16)&&line[21]==' '&&GFX_MEMORY_APPLIANCE) {
                uint32_t v[5];
                if(numbers(line+22,v,5)&&v[0]&&v[0]<=UINT16_MAX&&v[1]&&v[1]<=UINT16_MAX&&
                    v[0]!=v[1]&&v[2]&&v[3]&&v[4]>=256&&v[4]<=FR_CAPACITY&&v[4]%FR_PAGE==0) {
                    bool ok=gfx_memory_appliance(token,(uint16_t)v[0],(uint16_t)v[1],v[2],v[3],v[4]);
                    gfx_console_printf("GFX_APPLIANCE_END {\"token\":\"%s\",\"ok\":%s}\n",token,ok?"true":"false");
                    /* Endpoint epochs are externally owned. Never silently rearm/reuse. */
                    for(;;) vTaskDelay(pdMS_TO_TICKS(1000));
                } else gfx_console_puts("GFX_MEMORY_REFUSED invalid_appliance_parameters");
            } else gfx_console_puts("GFX_MEMORY_REFUSED");
            n=0;overflow=false;gfx_console_flush();
        } else if(!overflow&&ch>=32&&ch<=126&&n<sizeof line-1) line[n++]=(char)ch;
        else overflow=true;
    }
}
