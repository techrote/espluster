/* Stock ESP8266 UART memory/immutable flash appliance; no Wi-Fi or GPIO fabric.
 * Runs no writes to flash, no autoformat, no reset, no native PSRAM assumptions.
 * The only wire RPC is inherited ESPluster v0 inside an inspectable hex envelope.
 */
#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <esp8266_peri.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
extern "C" {
#include "fabric.h"
#include "gfx_flash_bank.h"
}

#ifndef GFX_SOURCE_SHA
#define GFX_SOURCE_SHA "unverified-local-build"
#endif
#ifndef GFX_ESP8266_PROFILE
#define GFX_ESP8266_PROFILE "conditional-esp12e"
#endif
#ifndef GFX_ESP8266_FLASH_ROLE
#define GFX_ESP8266_FLASH_ROLE 0
#endif

/* Fallback: eight tiny deterministic 16x16 INDEX8 diagnostic frames. Each frame
 * contains two 128-byte PackBits runs; this boot control is
 * explicitly synthetic, not evidence for authentic cinematic compression.
 * Native authentic corpora remain reproducible in the host corpus/package tools.
 */
#if GFX_ESP8266_FLASH_ROLE
#if __has_include("generated_flash_sequence.h")
#include "generated_flash_sequence.h"
#define GFX_FLASH_CORPUS_LABEL "generated-native-authentic-sequence"
#else
static const uint8_t flash_data[] PROGMEM={
    129,0x11,129,0x22,129,0x33,129,0x44,129,0x55,129,0x66,129,0x77,129,0x88,
    129,0x18,129,0x28,129,0x38,129,0x48,129,0x58,129,0x68,129,0x78,129,0x88};
#define GFX_FLASH_CORPUS_LABEL "synthetic-16x16-smoke-only"
#define GFX_FLASH_CORPUS_SHA "unverified-smoke-control"
#endif
#define GFX_FLASH_PAYLOAD_BYTES ((unsigned)sizeof flash_data)
#else
#define GFX_FLASH_PAYLOAD_BYTES 0u
#endif
static fr_bank bank_state;
static uint8_t request_slot[FR_SLOT],reply_slot[FR_SLOT];
#if !GFX_ESP8266_FLASH_ROLE
static uint8_t resident[8192];
#endif
static char line[FR_SLOT*2+3],token[17],formatted[768];
static uint16_t owner_id;
static bool armed,finished,telemetry_failed;
static unsigned line_size;
static bool line_overflow;
static uint32_t session_start,line_start,exchanges,rejected;
#if GFX_ESP8266_FLASH_ROLE
static gfx_flash_source flash_source;
#endif
static fr_handle flash_handle;

/* Core3.1.2 HardwareSerial write waits in an unbounded FIFO loop. This sole-owner
 * adapter uses the documented FIFO registers and an explicit absolute deadline.
 * Debug logging is disabled before use. No Serial.write/printf/flush is called.
 */
static bool send_bytes(const char *data,size_t n) {
    if(telemetry_failed)return false;
    uint32_t began=millis();
    for(size_t i=0;i<n;++i) {
        while(((USS(0)>>USTXC)&0xffu)>=127u) {
            if((uint32_t)(millis()-began)>=1000u){telemetry_failed=true;return false;}
            yield();
        }
        USF(0)=(uint8_t)data[i];
    }
    return true;
}
static bool log_line(const char *fmt,...) {
    va_list args;va_start(args,fmt);int n=vsnprintf(formatted,sizeof formatted,fmt,args);va_end(args);
    if(n<0||(size_t)n>=sizeof formatted){telemetry_failed=true;return false;}
    return send_bytes(formatted,(size_t)n)&&send_bytes("\n",1);
}
static bool valid_token(const char *s) {
    if(strlen(s)!=16)return false;
    for(unsigned i=0;i<16;++i)if(!((s[i]>='0'&&s[i]<='9')||(s[i]>='a'&&s[i]<='f')))return false;
    return true;
}
static bool numbers(const char *s,uint32_t *v,unsigned count) {
    for(unsigned i=0;i<count;++i){
        if(i&&*s++!=' ')return false;
        if(*s<'0'||*s>'9')return false;
        uint32_t n=0;while(*s>='0'&&*s<='9'){uint32_t d=(uint32_t)(*s++-'0');if(n>(UINT32_MAX-d)/10u)return false;n=n*10+d;}v[i]=n;
    }return *s==0;
}
#if GFX_ESP8266_FLASH_ROLE
static bool flash_read(void *,uint32_t offset,uint8_t *out,uint32_t count) {
    if(offset>sizeof flash_data||count>sizeof flash_data-offset)return false;
    memcpy_P(out,flash_data+offset,count);return true;
}
#endif
static void identify(void) {
    log_line("GFX_ESP8266_ID {\"token\":\"%s\",\"source\":\"%s\",\"profile\":\"%s\",\"sdk\":\"Arduino-ESP8266-3.1.2\",\"role\":\"%s\",\"cpu_mhz\":%u,\"flash_detected_bytes\":%u,\"flash_configured_bytes\":%u,\"free_heap\":%u,\"largest_free_block\":%u,\"bank_metadata_bytes\":%u,\"native_psram\":false,\"physical_admission\":false}",
        token,GFX_SOURCE_SHA,GFX_ESP8266_PROFILE,GFX_ESP8266_FLASH_ROLE?"immutable_flash":"sram_bank",
        (unsigned)ESP.getCpuFreqMHz(),(unsigned)ESP.getFlashChipRealSize(),(unsigned)ESP.getFlashChipSize(),
        (unsigned)ESP.getFreeHeap(),(unsigned)ESP.getMaxFreeBlockSize(),(unsigned)sizeof bank_state);
#if GFX_ESP8266_FLASH_ROLE
    log_line("GFX_ESP8266_CORPUS {\"label\":\"%s\",\"sha256\":\"%s\",\"bytes\":%u}",GFX_FLASH_CORPUS_LABEL,GFX_FLASH_CORPUS_SHA,GFX_FLASH_PAYLOAD_BYTES);
#endif
}
static void end_session(const char *reason) {
    log_line("GFX_ESP8266_END {\"token\":\"%s\",\"reason\":\"%s\",\"exchanges\":%u,\"rejected\":%u,\"read_bytes\":%llu,\"write_bytes\":%llu,\"telemetry_ok\":%s}",
        token,reason,(unsigned)exchanges,(unsigned)rejected,(unsigned long long)bank_state.stats.read_bytes,
        (unsigned long long)bank_state.stats.write_bytes,telemetry_failed?"false":"true");
    armed=false;finished=true;
}
static int nibble(char c) { if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;return -1; }
static void process_line(void) {
    line[line_size]=0;
    if(line_overflow){++rejected;log_line("GFX_ESP8266_REFUSED oversized_line");return;}
    if(!strncmp(line,"IDENT ",6)&&valid_token(line+6)) {
        if(armed||finished){log_line("GFX_ESP8266_REFUSED immutable_session_identity");return;}
        memcpy(token,line+6,17);identify();return;
    }
    if(!armed&&!finished&&!strncmp(line,"ARMM ",5)&&strlen(line)>22&&valid_token(token)&&
        !memcmp(line+5,token,16)&&line[21]==' ') {
        uint32_t v[4];
        if(!numbers(line+22,v,4)||!v[0]||v[0]>UINT16_MAX||!v[1]||v[1]>UINT16_MAX||v[0]==v[1]||!v[2]||!v[3]) {
            log_line("GFX_ESP8266_REFUSED invalid_identity");return;
        }
        bool ok;
#if GFX_ESP8266_FLASH_ROLE
        flash_source={nullptr,sizeof flash_data,flash_read};
        ok=gfx_flash_bank_init(&bank_state,(uint16_t)v[1],v[3],(uint16_t)v[0],v[2],&flash_source,&flash_handle);
#else
        ok=fr_bank_init(&bank_state,(uint16_t)v[1],v[3],resident,sizeof resident)&&fr_bank_bind(&bank_state,(uint16_t)v[0],v[2]);
#endif
        if(!ok){log_line("GFX_ESP8266_REFUSED allocation_or_initialization");finished=true;return;}
        owner_id=(uint16_t)v[0];armed=true;session_start=millis();
        log_line("GFX_ESP8266_ARMED {\"token\":\"%s\",\"capacity\":%u,\"flash_object_bytes\":%u,\"flash_handle\":[%u,%u],\"role_features\":%u,\"write_permitted\":%s,\"transport\":\"uart115200_hex_espl_v0\",\"max_block\":960,\"duration_limit_s\":600}",
            token,(unsigned)bank_state.capacity,GFX_FLASH_PAYLOAD_BYTES,
            (unsigned)flash_handle.id,(unsigned)flash_handle.generation,
            (unsigned)(GFX_ESP8266_FLASH_ROLE?GFX_FLASH_ROLE_FEATURES:FR_FEATURES),GFX_ESP8266_FLASH_ROLE?"false":"true");return;
    }
    if(armed&&!strcmp(line,"STOP")){end_session("owner_stop");return;}
    if(!armed||line_size!=FR_SLOT*2+2||line[0]!='X'||line[1]!=' '){++rejected;log_line("GFX_ESP8266_REFUSED not_armed_or_bad_slot");return;}
    for(unsigned i=0;i<FR_SLOT;++i){int hi=nibble(line[2+i*2]),lo=nibble(line[3+i*2]);if(hi<0||lo<0){++rejected;log_line("GFX_ESP8266_REFUSED bad_hex");return;}request_slot[i]=(uint8_t)((hi<<4)|lo);}
    if(!fr_bank_exchange(&bank_state,owner_id,request_slot,FR_SLOT,reply_slot)){++rejected;log_line("GFX_ESP8266_REFUSED fabric_rejected");return;}
    static const char hex[]="0123456789abcdef";line[0]='Y';line[1]=' ';
    for(unsigned i=0;i<FR_SLOT;++i){line[2+i*2]=hex[reply_slot[i]>>4];line[3+i*2]=hex[reply_slot[i]&15];}
    send_bytes(line,FR_SLOT*2+2);send_bytes("\n",1);++exchanges;
}
void setup(void) {
    WiFi.persistent(false);WiFi.mode(WIFI_OFF);WiFi.forceSleepBegin();
    Serial.begin(115200,SERIAL_8N1);Serial.setDebugOutput(false);
    log_line("ESPL ESP8266 GRAPHICS APPLIANCE DRAFT/HOLD; IDENT <16hex>; ARMM token CLIENT BANK CLIENT_EPOCH BANK_EPOCH; X <1024bytehex>; STOP.");
}
void loop(void) {
    if(armed&&((uint32_t)(millis()-session_start)>=600000u||telemetry_failed)){end_session(telemetry_failed?"telemetry_failed":"finite_session_complete");}
    if(armed&&line_size&&(uint32_t)(millis()-line_start)>=5000u){end_session("truncated_slot_timeout");}
    unsigned budget=128;
    while(budget--&&Serial.available()) {
        int ch=Serial.read();
        if(ch=='\n'||ch=='\r') { if(line_size||line_overflow)process_line();line_size=0;line_overflow=false; }
        else if(!line_overflow&&ch>=32&&ch<=126&&line_size<sizeof line-1) { if(!line_size)line_start=millis();line[line_size++]=(char)ch; }
        else line_overflow=true;
    }
    yield();
}
