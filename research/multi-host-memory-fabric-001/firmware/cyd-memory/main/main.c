#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include "sdkconfig.h"
#include "esp_heap_caps.h"
#include "esp_psram.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

enum { CHUNK_WORDS=1024, MAX_CHUNKS=768 };
static int64_t writes[MAX_CHUNKS], reads[MAX_CHUNKS];
static uint32_t pattern(uint32_t i, uint32_t salt) {
    uint32_t x = i ^ salt;
    x ^= x >> 16; x *= UINT32_C(0x7feb352d);
    x ^= x >> 15; x *= UINT32_C(0x846ca68b);
    return x ^ (x >> 16);
}
static int compare_us(const void *a,const void *b) {
    int64_t x=*(const int64_t*)a,y=*(const int64_t*)b;
    return (x>y)-(x<y);
}
static void stats(const char *memory,const char *op,unsigned pass,size_t chunks,int64_t *v) {
    int64_t sum=0;
    for(size_t i=0;i<chunks;i++)sum+=v[i];
    qsort(v,chunks,sizeof(*v),compare_us);
    printf("MEM_TIMING memory=%s op=%s pass=%u chunk_words=%u chunks=%zu total_us=%" PRId64
           " p50_us=%" PRId64 " p95_us=%" PRId64 " p99_us=%" PRId64 " max_us=%" PRId64 "\n",
           memory,op,pass,(unsigned)CHUNK_WORDS,chunks,sum,v[(chunks*50+99)/100-1],v[(chunks*95+99)/100-1],
           v[(chunks*99+99)/100-1],v[chunks-1]);
}
static bool test_alloc(const char *label,uint32_t caps,size_t limit) {
    size_t total=heap_caps_get_free_size(caps),largest=heap_caps_get_largest_free_block(caps);
    printf("MEM_CAP memory=%s free=%zu largest=%zu\n",label,total,largest);
    size_t n=(largest<limit?largest:limit)/sizeof(uint32_t);
    /* Whole 4KiB chunks; leave internal allocation headroom. */
    if(caps&MALLOC_CAP_INTERNAL)n/=2;
    n=(n/CHUNK_WORDS)*CHUNK_WORDS;
    if(!n||n/CHUNK_WORDS>MAX_CHUNKS){puts("MEM_UNAVAILABLE size");return false;}
    volatile uint32_t *p=heap_caps_malloc(n*sizeof(uint32_t),caps);
    if(!p){puts("MEM_UNAVAILABLE alloc");return false;}
    const size_t chunks=n/CHUNK_WORDS;
    bool ok=true;
    for(size_t i=0;i<n;i+=CHUNK_WORDS){
        for(unsigned b=0;b<32;b++){
            uint32_t q=UINT32_C(1)<<b;
            p[i]=q;if(p[i]!=q)ok=false;
            p[i]=~q;if(p[i]!=~q)ok=false;
        }
        if(!ok)break;
        vTaskDelay(1);
    }
    for(unsigned pass=0;pass<2&&ok;pass++){
        for(size_t c=0;c<chunks;c++){
            size_t start=c*CHUNK_WORDS;
            int64_t t=esp_timer_get_time();
            for(size_t i=start;i<start+CHUNK_WORDS;i++){
                uint32_t q=pattern((uint32_t)i,UINT32_C(0x632be59b));
                p[i]=pass?~q:q;
            }
            writes[c]=esp_timer_get_time()-t;
            vTaskDelay(1);
        }
        for(size_t c=0;c<chunks;c++){
            size_t end=n-c*CHUNK_WORDS;
            int64_t t=esp_timer_get_time();
            for(size_t i=end;i>end-CHUNK_WORDS;i--){
                uint32_t q=pattern((uint32_t)(i-1),UINT32_C(0x632be59b));
                uint32_t expected=pass?~q:q;
                if(p[i-1]!=expected){ok=false;break;}
            }
            reads[c]=esp_timer_get_time()-t;
            if(!ok)break;
            vTaskDelay(1);
        }
        if(ok){stats(label,"write",pass,chunks,writes);stats(label,"read_verify_reverse",pass,chunks,reads);}
    }
    free((void*)p);
    printf("MEM_RESULT memory=%s bytes=%zu verified=%s physical_admission=false\n",label,n*sizeof(uint32_t),ok?"true":"false");
    return ok;
}
void app_main(void) {
    puts("ESPLUSTER CYD MEMORY DIAGNOSTIC; DRAFT/HOLD");
    bool internal=test_alloc("internal",MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT,128*1024);
#ifdef CONFIG_SPIRAM
    if(esp_psram_is_initialized()){
        printf("PSRAM_REPORTED_BYTES %zu\n",esp_psram_get_size());
        bool ext=test_alloc("psram",MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT,3*1024*1024);
        printf("MEM_SUMMARY internal=%d external=%d\n",(int)internal,(int)ext);
    }else printf("MEM_SUMMARY internal=%d external=UNAVAILABLE\n",(int)internal);
#else
    printf("MEM_SUMMARY internal=%d external=DISABLED\n",(int)internal);
#endif
}
