#include <Arduino.h>
#include <algorithm>
#include <esp_heap_caps.h>
#include <esp_rom_crc.h>
#include <esp_timer.h>
#include <soc/soc_memory_layout.h>
#include <freertos/queue.h>
#include "gfx_codecs.h"
#include "authentic_clip.h"
static constexpr uint32_t npx=76800, cap=800;
static constexpr char id[]="ESPL-S3-LZ4-PALETTE-004";
struct Work { unsigned frame,slot; };
struct Done { Work job; uint32_t copyUs,decodeUs; bool exact; };
struct Config { unsigned psSource,stageInput,intOutput,romCrc; };
static Config c{};
static uint8_t *cached{}, *staged{}, *out[2]{};
alignas(4) static uint32_t wireWords[256];
alignas(4) static uint16_t pal16[256];
static unsigned paletteMode{};
static bool paletteOK{};
static QueueHandle_t jq{}, dq{};
static uint32_t table[256], workTail[cap], readyInterval[cap], lateList[cap];
static unsigned serialRun{};
static bool hold{}, romOK{}, ready{};
static auto &clip=gd_rom_clips[0];
static uint64_t now(){return esp_timer_get_time();}
static void emit(const char* fmt, ...){
    char line[244];
    va_list ap;va_start(ap,fmt); int n=vsnprintf(line,sizeof line,fmt,ap);va_end(ap);
    if(n<=0||n>=(int)sizeof line){Serial.println("{\"k\":\"format-overflow\"}");return;}
    size_t off=0;
    while(off<(size_t)n){
        auto bytes=std::min<size_t>(64,n-off);
        if(Serial.write((const uint8_t*)line+off,bytes)!=bytes)break;
        off+=bytes;
        Serial.flush();
    }
    delay(3);
}
static uint32_t crcTable(uint32_t prev,const uint8_t *p,size_t count){
    uint32_t a=~prev;
    while(count--) a=table[(a^*p++)&255]^(a>>8);
    return ~a;
}
static uint32_t crc(uint32_t prev,const uint8_t *p,size_t n){
    return c.romCrc ? esp_rom_crc32_le(prev,p,n):crcTable(prev,p,n);
}
static void producer(void*){
    Work w{};
    while(xQueueReceive(jq,&w,portMAX_DELAY)==pdTRUE){
        const uint8_t *input=(c.psSource?cached:clip.payload)+clip.offsets[w.frame];
        size_t pack=clip.lengths[w.frame], written=0;
        auto t=now(); 
        if(c.stageInput){memcpy(staged,input,pack);input=staged;}
        auto copied=now();
        auto st=gfx_codec_decode(GFX_CODEC_LZ4_BLOCK,input,pack,out[w.slot],npx,npx,nullptr,0,&written);
        Done d{w,(uint32_t)(copied-t),(uint32_t)(now()-copied),st==GFX_CODEC_OK&&written==npx};
        xQueueSend(dq,&d,portMAX_DELAY);
    }
    vTaskDelete(nullptr);
}
// High byte then low byte per RGB565 pixel on the wire.
static uint8_t *wireBytes(){return reinterpret_cast<uint8_t *>(wireWords);}
static void expandScalar(const uint8_t *p){
    auto *w=wireBytes();
    for(unsigned j=0;j<512;j++){
        unsigned off=2u*p[j];w[2*j]=clip.palette_rgb565_be[off];w[2*j+1]=clip.palette_rgb565_be[off+1];
    }
}
static void expandLut(const uint8_t *p){
    auto *w=wireBytes();
    for(unsigned j=0;j<512;j++){
        auto v=pal16[p[j]];
        w[2*j]=(uint8_t)v;w[2*j+1]=(uint8_t)(v>>8);
    }
}
static inline uint32_t pair16(const uint8_t *p){
    return (uint32_t)pal16[p[0]] | ((uint32_t)pal16[p[1]]<<16);
}
static void expandPacked(const uint8_t *p){
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error Packed RGB565 byte path requires a little-endian target
#endif
    for(unsigned j=0;j<512;j+=8){
        wireWords[j/2]=pair16(p+j);
        wireWords[j/2+1]=pair16(p+j+2);
        wireWords[j/2+2]=pair16(p+j+4);
        wireWords[j/2+3]=pair16(p+j+6);
    }
}
static bool verifyPaletteExpansions(){
    uint8_t p[512], gold[1024];
    for(unsigned k=0;k<256;k++){
        unsigned off=2*k;
        pal16[k]=(uint16_t)clip.palette_rgb565_be[off] | ((uint16_t)clip.palette_rgb565_be[off+1]<<8);
    }
    for(unsigned pattern=0;pattern<3;pattern++){
        for(unsigned i=0;i<512;i++)p[i]=(uint8_t)(pattern==0?i:pattern==1?i*121u+(i/256u)*27u:255u-i);
        expandScalar(p); memcpy(gold,wireBytes(),sizeof gold);
        expandLut(p); if(memcmp(gold,wireBytes(),sizeof gold))return false;
        expandPacked(p); if(memcmp(gold,wireBytes(),sizeof gold))return false;
    }
    return true;
}
static bool consume(Done d,uint32_t &us){
    if(!d.exact)return false;
    auto t=now();
    const auto p=out[d.job.slot];
    uint32_t ix=crc(0,p,npx), rgb=0;
    for(unsigned i=0;i<npx;i+=512){
      if(paletteMode==2)expandPacked(p+i);
      else if(paletteMode==1)expandLut(p+i);
      else expandScalar(p+i);
      rgb=crc(rgb,wireBytes(),sizeof wireWords);
    }
    us=(uint32_t)(now()-t);
    return ix==clip.decoded_crc32[d.job.frame] && rgb==clip.reference_crc32[d.job.frame];
}
static void config(Config q){
    if(hold||(q.romCrc&&!romOK)){emit("{\"k\":\"refused\",\"why\":\"hold-or-ROM-CRC\"}\n");return;}
    if(q.psSource&&!cached){
        cached=(uint8_t*)heap_caps_malloc(clip.payload_bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        if(!cached){emit("{\"k\":\"refused\",\"why\":\"compressed-PSRAM-allocation\"}\n");return;}
        memcpy(cached,clip.payload,clip.payload_bytes);
        if(memcmp(cached,clip.payload,clip.payload_bytes)){hold=true;emit("{\"k\":\"hold\",\"why\":\"source-copy\"}\n");return;}
    }
    if(ready&&q.intOutput==c.intOutput){
       c=q;
    }else{
       ready=false;
       for(auto &b:out) {if(b)free(b);b=nullptr;}
       unsigned caps=(q.intOutput?MALLOC_CAP_INTERNAL:MALLOC_CAP_SPIRAM)|MALLOC_CAP_8BIT;
       for(auto &b:out)b=(uint8_t*)heap_caps_malloc(npx,caps);
       if(!out[0]||!out[1]){
          for(auto &b:out){if(b)free(b);b=nullptr;}
          emit("{\"k\":\"refused\",\"why\":\"two-output-allocation\",\"largest_internal\":%u}\n",(unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));
          return;
       }
       c=q;ready=true;
    }
    emit("{\"k\":\"cfg\",\"ps_source\":%u,\"int_stage\":%u,\"int_output\":%u,\"rom_crc\":%u,\"o0_ps\":%u,\"o1_ps\":%u,\"psfree\":%u,\"intfree\":%u,\"intlargest\":%u}\n",
        c.psSource,c.stageInput,c.intOutput,c.romCrc,esp_ptr_external_ram(out[0]),esp_ptr_external_ram(out[1]),
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),(unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));
}
static bool issue(unsigned frame,unsigned slot){Work w{frame,slot};return xQueueSend(jq,&w,pdMS_TO_TICKS(150))==pdTRUE;}
static uint32_t pct(const uint32_t *a,unsigned n,unsigned percent){return n?a[(n*percent+99)/100-1]:0;}
static void bench(unsigned b,unsigned target,unsigned count,unsigned start,bool preroll){
    if(hold||!ready){emit("{\"k\":\"refused\",\"why\":\"no-admitted-configuration\"}\n");return;}
    bool two=b==2;
    unsigned pass=0, miss=0, wrap=0, firstUs=0, lastFrame=0, dig=0, copySum=0, decodeSum=0, consumSum=0, waitSum=0;
    unsigned decodeMax=0,consumMax=0,waitMax=0;
    const auto enqueueAt=now(); auto epoch=enqueueAt, prev=epoch; unsigned preUs=0;
    if(!issue(start,0)){hold=true;return;}
    for(unsigned i=0;i<count;i++){
      unsigned f=(start+i)%clip.frame_count, s=two?(i&1):0, cu=0;
      auto workStart=now(); Done d{};
      if(xQueueReceive(dq,&d,pdMS_TO_TICKS(1200))!=pdTRUE||d.job.frame!=f||d.job.slot!=s){hold=true;break;}
      unsigned waiting=(unsigned)(now()-workStart);
      if(i==0&&preroll) { epoch=prev=workStart=now(); preUs=(unsigned)(epoch-enqueueAt); }
      if(two&&i+1<count && !issue((f+1)%clip.frame_count,1-s)){hold=true;break;}
      if(!consume(d,cu)){hold=true;break;}
      auto finish=now();
      if(i==0)firstUs=(unsigned)(finish-epoch);
      if(i&&f==0)++wrap;
      lastFrame=f;++pass;
      dig=(dig<<1)|(dig>>31);dig^=clip.reference_crc32[f];
      copySum+=d.copyUs;decodeSum+=d.decodeUs;consumSum+=cu;waitSum+=waiting;
      decodeMax=std::max(decodeMax,d.decodeUs);consumMax=std::max(consumMax,cu);waitMax=std::max(waitMax,waiting);
      workTail[i]=(uint32_t)(finish-workStart); readyInterval[i]=(uint32_t)(finish-prev);prev=finish;
      lateList[i]=0;
      if(target){
        auto deadline=epoch+(uint64_t)(i+1)*1000000u/target;
        if(finish>deadline){++miss;lateList[i]=(uint32_t)(finish-deadline);}
        else {
          if(deadline-finish>2300u)delay((uint32_t)(deadline-finish-1300u)/1000u);
          while(now()<deadline)taskYIELD();
        }
      }
      if(!two&&i+1<count && !issue((f+1)%clip.frame_count,0)){hold=true;break;}
      if(!target&&count>1&&(i&15)==15)delay(1);
    }
    unsigned elapsed=(unsigned)(now()-epoch), run=++serialRun;
    std::sort(workTail,workTail+pass);std::sort(readyInterval,readyInterval+pass);std::sort(lateList,lateList+pass);
    emit("{\"k\":\"bench\",\"r\":%u,\"b\":%u,\"t\":%u,\"n\":%u,\"s\":%u,\"last\":%u,\"wrap\":%u,\"miss\":%u,\"us\":%u,\"seek\":%u,\"digest\":%u,\"hold\":%u}\n",run,b,target,pass,start,lastFrame,wrap,miss,elapsed,firstUs,dig,hold);
    emit("{\"k\":\"cpu\",\"r\":%u,\"copy_sum\":%u,\"decode_sum\":%u,\"verify_sum\":%u,\"wait_sum\":%u,\"decode_max\":%u,\"verify_max\":%u,\"wait_max\":%u}\n",run,copySum,decodeSum,consumSum,waitSum,decodeMax,consumMax,waitMax);
    emit("{\"k\":\"startup\",\"r\":%u,\"preroll\":%u,\"prefill_us\":%u,\"cold_first_verified_us\":%u}\n",run,preroll,preUs,preUs+firstUs);
    emit("{\"k\":\"tail\",\"r\":%u,\"work50\":%u,\"work95\":%u,\"work99\":%u,\"workmax\":%u,\"interval95\":%u,\"interval99\":%u,\"late95\":%u,\"latemax\":%u}\n",
        run,pct(workTail,pass,50),pct(workTail,pass,95),pct(workTail,pass,99),pct(workTail,pass,100),pct(readyInterval,pass,95),pct(readyInterval,pass,99),pct(lateList,pass,95),pct(lateList,pass,100));
}
static void identity(){
    emit("{\"k\":\"id\",\"id\":\"%s\",\"psram_heap\":%u,\"psram_free\":%u,\"flash\":%u,\"frames\":%u,\"pack\":%u,\"rom_exact\":%u,\"hold\":%u}\n",
      id,(unsigned)heap_caps_get_total_size(MALLOC_CAP_SPIRAM),(unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),ESP.getFlashChipSize(),clip.frame_count,(unsigned)clip.payload_bytes,romOK,hold);
}
void setup(){
    Serial.setRxBufferSize(1024);Serial.begin(115200);
    for(unsigned i=0;i<256;i++){auto v=i;for(unsigned k=0;k<8;k++)v=(v&1)?0xedb88320u^(v>>1):v>>1;table[i]=v;}
    const uint8_t s[]={'1','2','3','4','5','6','7','8','9'};
    romOK=esp_rom_crc32_le(0,s,9)==0xcbf43926u
      &&esp_rom_crc32_le(esp_rom_crc32_le(0,s,4),s+4,5)==0xcbf43926u;
    size_t m=0;
    for(unsigned i=0;i<clip.frame_count;i++)m=std::max(m,(size_t)clip.lengths[i]);
    staged=(uint8_t*)heap_caps_malloc(m,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    paletteOK=verifyPaletteExpansions();
    jq=xQueueCreate(1,sizeof(Work));dq=xQueueCreate(1,sizeof(Done));
    TaskHandle_t h{};
    hold=!staged||!paletteOK||!jq||!dq||xTaskCreatePinnedToCore(producer,"s3-decode",6144,nullptr,2,&h,0)!=pdPASS;
}
void loop(){
    static char line[84];static unsigned n=0;
    if(!Serial.available()){delay(1);return;}
    int ch=Serial.read(); if(ch=='\r')return;
    if(ch!='\n'){if(ch>=32&&ch<127&&n+1<sizeof line)line[n++]=ch;return;}
    line[n]=0;n=0;unsigned a,b,c,d;
    if(!strcmp(line,"id")){identity();return;}
    if(sscanf(line,"pal %u",&a)==1&&a<=2){
      paletteMode=a;
      emit("{\"k\":\"pal\",\"m\":%u,\"selftest\":%u}\n",paletteMode,paletteOK);
      return;
    }
    if(sscanf(line,"cfg %u %u %u %u",&a,&b,&c,&d)==4&&a<=1&&b<=1&&c<=1&&d<=1){config({a,b,c,d});return;}
    if(sscanf(line,"bench %u %u %u %u",&a,&b,&c,&d)==4&&(a==1||a==2)&&b<=100&&c>0&&c<=cap&&d<clip.frame_count){bench(a,b,c,d,false);return;}
    if(sscanf(line,"arm %u %u %u %u",&a,&b,&c,&d)==4&&(a==1||a==2)&&b<=100&&c>0&&c<=cap&&d<clip.frame_count){bench(a,b,c,d,true);return;}
    emit("{\"k\":\"refused\",\"why\":\"syntax-or-bounds\"}\n");
}
