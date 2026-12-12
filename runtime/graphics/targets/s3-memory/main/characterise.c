#include "memory_app.h"
#include "gfx_memory_console.h"
#include "gfx_codecs.h"
#include "gfx_memory_test.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "driver/temperature_sensor.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static volatile uint32_t observed_sink;
static bool quarantined;
static uint64_t campaign_deadline;
static temperature_sensor_handle_t temperature;
static bool temperature_ready;
static const uint8_t flash_pattern[64]={
    31,78,253,8,16,43,92,201,71,6,149,22,94,126,243,77,
    14,205,117,32,63,81,37,254,187,110,9,174,11,83,234,52,
    39,21,166,47,18,73,148,135,192,53,38,169,15,201,244,78,
    218,82,147,27,19,171,184,23,90,121,58,99,217,131,34,112};

static uint64_t now(void) { return (uint64_t)esp_timer_get_time(); }
static float temperature_celsius(void) {
    float c=0;
    return temperature_ready&&temperature_sensor_get_celsius(temperature,&c)==ESP_OK ? c : -999.0f;
}
static void sample(const char *token,const char *memory,const char *operation,size_t bytes,
    unsigned alignment,unsigned repeat,uint64_t elapsed,uint32_t checksum,bool ok) {
    float temp=temperature_celsius();
    gfx_console_printf("GFX_MEMORY_SAMPLE {\"token\":\"%s\",\"measurement_class\":\"physical_board\","
        "\"memory\":\"%s\",\"operation\":\"%s\",\"bytes\":%u,\"offset_alignment\":%u,"
        "\"repeat\":%u,\"elapsed_us\":%"PRIu64",\"checksum\":%"PRIu32",\"ok\":%s,"
        "\"free_internal\":%u,\"free_psram\":%u,\"minimum_internal\":%u,\"minimum_psram\":%u,"
        "\"largest_psram\":%u,\"stack_high_water_bytes\":%u,\"temperature_c\":",
        token,memory,operation,(unsigned)bytes,alignment,repeat,elapsed,checksum,ok?"true":"false",
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
        (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM),
        (unsigned)uxTaskGetStackHighWaterMark(NULL));
    if(temp>-998.0f) gfx_console_printf("%.3f",(double)temp); else gfx_console_printf("null");
    gfx_console_puts("}");
}
static uint32_t read_sum(const uint8_t *a,size_t n) {
    uint32_t sum=0; const volatile uint8_t *p=a;
    for(size_t i=0;i<n;++i) sum+=p[i];
    observed_sink=sum; return sum;
}
static bool check_equal(const uint8_t *p,size_t n,uint8_t value) {
    for(size_t i=0;i<n;++i) if(p[i]!=value) return false;
    return true;
}
static bool benchmark_pair(const char *token,const char *label,uint32_t caps,size_t n,
    unsigned offset,unsigned repeats) {
    uint8_t *base_a=heap_caps_aligned_alloc(32,n+96,caps),*base_b=heap_caps_aligned_alloc(32,n+96,caps);
    if(!base_a||!base_b) {
        gfx_console_printf("GFX_MEMORY_SKIP {\"token\":\"%s\",\"memory\":\"%s\",\"bytes\":%u,\"reason\":\"two_buffer_allocation_failed\"}\n",token,label,(unsigned)n);
        heap_caps_free(base_a); heap_caps_free(base_b); return true;
    }
    memset(base_a,0xa7,n+96); memset(base_b,0xb9,n+96);
    uint8_t *a=base_a+32+offset,*b=base_b+32+offset;
    bool ok=true;
    for(unsigned pattern=0;pattern<=GFX_MEM_PSEUDORANDOM&&ok;++pattern) {
        unsigned phases=(pattern==GFX_MEM_WALKING_ONE||pattern==GFX_MEM_WALKING_ZERO)?32:1;
        for(unsigned phase=0;phase<phases&&ok;++phase) {
            if(now()>=campaign_deadline||!gfx_console_ok()) { ok=false;break; }
            uint32_t seed=UINT32_C(0x86ef3721)+phase;
            uint64_t began=now();
            ok=gfx_memory_fill(a,n,(enum gfx_memory_pattern)pattern,seed);
            gfx_memory_verification v={0};
            ok=ok&&gfx_memory_verify(a,n,(enum gfx_memory_pattern)pattern,seed,&v);
            char opname[40]; snprintf(opname,sizeof opname,"integrity_pattern_%u_phase_%u",pattern,phase);
            sample(token,label,opname,n,offset,phase,now()-began,v.crc32,ok);
            if(!ok) gfx_console_printf("GFX_MEMORY_CORRUPTION {\"first_offset\":%u,\"mismatches\":%u,\"expected\":%u,\"observed\":%u}\n",
                (unsigned)v.first_offset,(unsigned)v.mismatches,(unsigned)v.expected,(unsigned)v.observed);
            vTaskDelay(1);
        }
    }
    for(unsigned repeat=0;repeat<repeats&&ok&&gfx_console_ok();++repeat) {
        /* Alternating read/copy order avoids assigning all warm samples to one operation. */
        for(unsigned order=0;order<2&&ok;++order) {
            bool copy=((order+repeat)&1u)!=0;
            uint64_t began=now(); uint32_t sum=0;
            if(copy) memcpy(b,a,n); else sum=read_sum(a,n);
            uint64_t elapsed=now()-began;
            if(copy) { ok=memcmp(a,b,n)==0; sum=gfx_codec_crc32(b,n); }
            sample(token,label,copy?"memcpy":"sequential_read",n,offset,repeat,elapsed,sum,ok);
            vTaskDelay(1);
        }
        /* A later successful write must never erase an earlier corruption. */
        if(!ok) break;
        uint64_t began=now(); memset(b,(int)(0x31u+repeat),n); uint64_t elapsed=now()-began;
        ok=check_equal(b,n,(uint8_t)(0x31u+repeat));
        sample(token,label,"memset_write",n,offset,repeat,elapsed,gfx_codec_crc32(b,n),ok);
        uint32_t sum=0,x=UINT32_C(0x19751975); const volatile uint8_t *va=a;
        began=now();
        /* Power-of-two working sets, full-period LCG; no false cache-cold claim. */
        for(size_t i=0;i<n;++i) { x=x*UINT32_C(1664525)+UINT32_C(1013904223); sum+=va[x&(n-1)]; }
        elapsed=now()-began; observed_sink=sum;
        sample(token,label,"random_byte_read",n,offset,repeat,elapsed,sum,true);
        sum=0; began=now();
        for(size_t off=0;off<n;off+=256) for(unsigned j=0;j<32;++j) sum+=va[off+j];
        elapsed=now()-began; observed_sink=sum;
        sample(token,label,"strided_32byte_bursts",n/8,offset,repeat,elapsed,sum,true);
        sum=0; const volatile uint8_t *flash=flash_pattern; began=now();
        for(size_t i=0;i<n;++i) sum+=va[i]^flash[i&63u];
        elapsed=now()-began; observed_sink=sum;
        sample(token,label,"mixed_flash_psram_reads",n,offset,repeat,elapsed,sum,true);
        vTaskDelay(1);
    }
    ok=ok&&check_equal(base_a,32+offset,0xa7)&&check_equal(a+n,64-offset,0xa7)&&
        check_equal(base_b,32+offset,0xb9)&&check_equal(b+n,64-offset,0xb9);
    if(!ok) quarantined=true;
    /* These synchronous CPU accesses own no DMA. Safe to release after return. */
    heap_caps_free(base_a); heap_caps_free(base_b);
    return ok&&gfx_console_ok();
}

typedef struct { EventGroupHandle_t events; uint8_t *memory; size_t bytes; unsigned id; uint64_t elapsed; uint32_t crc; bool completed; } dual_job;
static dual_job jobs[2];
static void dual_worker(void *argument) {
    dual_job *j=argument;
    xEventGroupSetBits(j->events,(EventBits_t)(1u<<j->id));
    if((xEventGroupWaitBits(j->events,16,pdFALSE,pdTRUE,pdMS_TO_TICKS(10000))&16u)==0) {
        xEventGroupSetBits(j->events,(EventBits_t)(4u<<j->id));
        vTaskDelete(NULL);return;
    }
    uint64_t start=now();
    for(unsigned r=0;r<8;++r) {
        memset(j->memory,(int)(17+j->id+r),j->bytes);
        j->crc=gfx_codec_crc32(j->memory,j->bytes);
        vTaskDelay(1);
    }
    j->elapsed=now()-start;
    j->completed=true;
    xEventGroupSetBits(j->events,(EventBits_t)(4u<<j->id));
    vTaskDelete(NULL);
}
static bool dual_core(const char *token,uint32_t caps,size_t bytes) {
    EventGroupHandle_t events=xEventGroupCreate();
    if(!events) return false;
    memset(jobs,0,sizeof jobs);
    for(unsigned i=0;i<2;++i) { jobs[i].events=events; jobs[i].bytes=bytes; jobs[i].id=i; jobs[i].memory=heap_caps_malloc(bytes,caps); }
    if(!jobs[0].memory||!jobs[1].memory) {
        heap_caps_free(jobs[0].memory);heap_caps_free(jobs[1].memory);vEventGroupDelete(events);
        gfx_console_puts("GFX_MEMORY_SKIP {\"operation\":\"dual_core\",\"reason\":\"allocation_failed\"}"); return true;
    }
    unsigned created=0;
    for(unsigned i=0;i<2;++i) {
        if(xTaskCreatePinnedToCore(dual_worker,"gfx_mem_core",4096,&jobs[i],2,NULL,(BaseType_t)i)!=pdPASS) break;
        ++created;
    }
    if(created!=2) {
        /* Permit any created task to finish; it retains its own storage. */
        xEventGroupSetBits(events,16); quarantined=true;
        gfx_console_puts("GFX_MEMORY_QUARANTINE {\"reason\":\"partial_worker_creation\",\"release_buffers\":false}"); return false;
    }
    EventBits_t ready=xEventGroupWaitBits(events,3,pdFALSE,pdTRUE,pdMS_TO_TICKS(5000));
    xEventGroupSetBits(events,16);
    if((ready&3u)!=3u || (xEventGroupWaitBits(events,12,pdFALSE,pdTRUE,pdMS_TO_TICKS(10000))&12u)!=12u) {
        quarantined=true;
        gfx_console_puts("GFX_MEMORY_QUARANTINE {\"reason\":\"unretired_worker\",\"release_buffers\":false}"); return false;
    }
    bool ok=true;
    for(unsigned i=0;i<2;++i) {
        bool equal=jobs[i].completed&&check_equal(jobs[i].memory,bytes,(uint8_t)(24+i)); ok=ok&&equal;
        sample(token,"psram","dual_core_write_crc_including_yields",bytes*8,0,i,jobs[i].elapsed,jobs[i].crc,equal);
        heap_caps_free(jobs[i].memory);jobs[i].memory=NULL;
    }
    vEventGroupDelete(events);return ok&&gfx_console_ok();
}

static void ring_capacity(const char *token,uint32_t caps,size_t frame_bytes) {
    void *frames[64]={0}; unsigned count=0; size_t start_free=heap_caps_get_free_size(caps);
    while(count<64 && heap_caps_get_free_size(caps)>=frame_bytes+65536) {
        frames[count]=heap_caps_malloc(frame_bytes,caps); if(!frames[count]) break;
        memset(frames[count],0,frame_bytes); ++count;
    }
    gfx_console_printf("GFX_MEMORY_CAPACITY {\"token\":\"%s\",\"mode\":\"standalone_lab_no_network\","
        "\"frame_bytes\":%u,\"allocated_frames\":%u,\"frame_payload_bytes\":%u,"
        "\"allocator_consumption_bytes\":%u,\"reserve_floor_bytes\":65536,\"capped_at_64_frames\":%s}\n",
        token,(unsigned)frame_bytes,count,(unsigned)(count*frame_bytes),
        (unsigned)(start_free-heap_caps_get_free_size(caps)),count==64?"true":"false");
    for(unsigned i=0;i<count;++i) heap_caps_free(frames[i]);
}
static bool decode_psram(const char *token,uint32_t caps) {
    const size_t n=153600; size_t bound=gfx_codec_bound(GFX_CODEC_PACKBITS,n),encoded=0,written=0;
    uint8_t *source=heap_caps_malloc(n,caps),*dest=heap_caps_malloc(n,caps),*packed=heap_caps_malloc(bound,caps);
    if(!source||!dest||!packed) {
        heap_caps_free(source);heap_caps_free(dest);heap_caps_free(packed);
        gfx_console_puts("GFX_MEMORY_SKIP {\"operation\":\"psram_decode\",\"reason\":\"allocation_failed\"}");return true;
    }
    for(size_t i=0;i<n;++i) source[i]=(uint8_t)((i/640u)%251u);
    bool ok=gfx_codec_encode(GFX_CODEC_PACKBITS,source,n,packed,bound,NULL,0,&encoded)==GFX_CODEC_OK;
    for(unsigned r=0;r<3&&ok;++r) {
        uint64_t began=now();
        ok=gfx_codec_decode(GFX_CODEC_PACKBITS,packed,encoded,dest,n,n,NULL,0,&written)==GFX_CODEC_OK;
        uint64_t elapsed=now()-began;ok=ok&&written==n&&!memcmp(source,dest,n);
        sample(token,"psram","packbits_psram_to_psram_synthetic",n,0,r,elapsed,gfx_codec_crc32(dest,n),ok);
    }
    heap_caps_free(source);heap_caps_free(dest);heap_caps_free(packed);return ok&&gfx_console_ok();
}

bool gfx_memory_run(const char *token,unsigned repeats,uint32_t max_bytes) {
    if(quarantined) { gfx_console_puts("GFX_MEMORY_REFUSED quarantined"); return false; }
    temperature_sensor_config_t cfg=TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10,80);
    temperature_ready=temperature_sensor_install(&cfg,&temperature)==ESP_OK;
    if(temperature_ready) temperature_ready=temperature_sensor_enable(temperature)==ESP_OK;
    uint64_t deadline=now()+UINT64_C(300000000);
    campaign_deadline=deadline;
    static const size_t sizes[]={4096,16384,65536,262144,1048576,2097152,4194304};
    const uint32_t caps[]={MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT};
    const char *labels[]={"internal_sram","psram"}; bool ok=true;
    for(unsigned memory=0;memory<2&&ok;++memory) {
        if(!heap_caps_get_total_size(caps[memory])) {
            gfx_console_printf("GFX_MEMORY_SKIP {\"memory\":\"%s\",\"reason\":\"not_available\"}\n",labels[memory]);continue;
        }
        for(unsigned i=0;i<sizeof sizes/sizeof sizes[0]&&ok;++i) {
            if(sizes[i]>max_bytes) continue;
            for(unsigned align=0;align<2&&ok;++align) {
                if(now()>deadline||!gfx_console_ok()) { gfx_console_puts("GFX_MEMORY_STOP campaign_deadline");ok=false;break; }
                ok=benchmark_pair(token,labels[memory],caps[memory],sizes[i],align,repeats);
            }
        }
    }
    if(ok&&heap_caps_get_total_size(MALLOC_CAP_SPIRAM)) {
        size_t dual_bytes=max_bytes<262144?max_bytes:262144;
        ok=dual_core(token,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT,dual_bytes);
        if(ok) ok=decode_psram(token,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        if(ok) { ring_capacity(token,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT,153600);ring_capacity(token,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT,76800); }
    }
    if(temperature) { if(temperature_ready)temperature_sensor_disable(temperature);temperature_sensor_uninstall(temperature);temperature=NULL;temperature_ready=false; }
    if(!ok) quarantined=true;
    gfx_console_flush();return ok&&gfx_console_ok();
}
