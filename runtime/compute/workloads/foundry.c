/* Host resident-bank workload witness. No physical timing or throughput. */
#include "espl_kernels.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct {
    const char *name,*domain,*partition,*numeric;
    uint64_t jobs,calls,resident,sram_state,sram_scratch;
    uint64_t client_input,client_output,peer_payload,stateless_full_state_roundtrip;
    ec_metrics metrics; uint32_t digest,state_digest; unsigned verified; const char *details;
} result;
static void require_status(ec_status status,const char *where) {
    if(status!=EC_OK) { fprintf(stderr,"%s: %s\n",where,ec_status_name(status)); exit(1); }
}
static void require(int condition,const char *where) {
    if(!condition) { fprintf(stderr,"foundry mismatch: %s\n",where); exit(1); }
}
static uint32_t crc_byte(uint32_t crc,uint8_t byte) {
    unsigned j; crc^=byte;
    for(j=0;j<8u;++j) crc=(crc>>1)^((crc&1u)!=0u?UINT32_C(0xedb88320):0u);
    return crc;
}
static uint32_t crc_u8(uint32_t crc,const uint8_t *p,size_t count) {
    size_t i; for(i=0;i<count;++i) crc=crc_byte(crc,p[i]); return crc;
}
static uint32_t crc_u16(uint32_t crc,const uint16_t *p,size_t count) {
    size_t i;
    for(i=0;i<count;++i) { crc=crc_byte(crc,(uint8_t)(p[i]&255u)); crc=crc_byte(crc,(uint8_t)(p[i]>>8)); }
    return crc;
}
static uint32_t crc_i16(uint32_t crc,const int16_t *p,size_t count) {
    size_t i;
    for(i=0;i<count;++i) {
        uint16_t v=(uint16_t)p[i]; crc=crc_byte(crc,(uint8_t)(v&255u)); crc=crc_byte(crc,(uint8_t)(v>>8));
    }
    return crc;
}
static int16_t sample(size_t position,uint32_t salt) {
    return (int16_t)((int32_t)(((uint32_t)position*73u+salt)&65535u)-32768);
}
static int16_t quantize(float value) {
    if(value>=1.0f) return 32767;
    if(value<=-1.0f) return -32768;
    return (int16_t)lroundf(value*32767.0f);
}
static void print_result(const result *r,int first) {
    printf("%s{\"name\":\"%s\",\"domain\":\"%s\",\"partition\":\"%s\",\"numeric\":\"%s\","
        "\"jobs\":%" PRIu64 ",\"kernel_calls\":%" PRIu64 ",\"resident_bytes\":%" PRIu64 ","
        "\"sram_state_bytes\":%" PRIu64 ",\"sram_scratch_bytes\":%" PRIu64 ","
        "\"logical_s3_input_bytes\":%" PRIu64 ",\"logical_s3_output_bytes\":%" PRIu64 ","
        "\"logical_peer_payload_bytes\":%" PRIu64 ",\"stateless_state_transfer_bytes\":%" PRIu64 ","
        "\"macs\":%" PRIu64 ",\"scalar_ops\":%" PRIu64 ",\"logical_kernel_input_bytes\":%" PRIu64 ","
        "\"logical_kernel_output_bytes\":%" PRIu64 ",\"logical_kernel_state_reads\":%" PRIu64 ","
        "\"logical_kernel_state_writes\":%" PRIu64 ",\"result_crc32_le\":\"%08" PRIx32 "\","
        "\"state_crc32_le\":\"%08" PRIx32 "\",\"host_checks_passed\":%s,\"details\":%s}",
        first?"":",\n",r->name,r->domain,r->partition,r->numeric,
        r->jobs,r->calls,r->resident,r->sram_state,r->sram_scratch,
        r->client_input,r->client_output,r->peer_payload,r->stateless_full_state_roundtrip,
        r->metrics.macs,r->metrics.scalar_ops,r->metrics.input_bytes,r->metrics.output_bytes,
        r->metrics.state_read_bytes,r->metrics.state_write_bytes,r->digest,r->state_digest,
        r->verified!=0u?"true":"false",r->details!=NULL?r->details:"{}");
}
static result fir_workload(size_t channels) {
    result r={0}; ec_fir_q15_state state[2],reordered[2];
    int16_t coefficients[32],in[2][256],out[2][256],check[2][256];
    size_t c,block,n; uint32_t crc=UINT32_MAX;
    r.name=channels==1u?"fir32_stream":"fir32_stereo_independent"; r.domain="DSP";
    r.partition=channels==1u?"one_tile":"independent_channels"; r.numeric="integer_exact";
    for(n=0;n<32u;++n) coefficients[n]=1024;
    for(c=0;c<channels;++c) {
        require_status(ec_fir_q15_init(&state[c],32u),"FIR init");
        require_status(ec_fir_q15_init(&reordered[c],32u),"FIR alternate init");
    }
    for(block=0;block<32u;++block) {
        for(c=0;c<channels;++c) {
            for(n=0;n<256u;++n) in[c][n]=sample(block*256u+n,c==0u?17u:1701u);
            require_status(ec_fir_q15_process(&state[c],coefficients,in[c],out[c],256u,&r.metrics),"FIR block");
        }
        for(c=channels;c-- >0u;)
            require_status(ec_fir_q15_process(&reordered[c],coefficients,in[c],check[c],256u,NULL),"FIR reorder");
        for(c=0;c<channels;++c) {
            require(memcmp(out[c],check[c],sizeof(out[c]))==0,"FIR channel ordering");
            crc=crc_i16(crc,out[c],256u);
        }
    }
    r.jobs=r.calls=channels*32u;
    r.sram_state=channels*(sizeof(ec_fir_q15_state)+sizeof(coefficients)); r.sram_scratch=channels*1024u;
    r.client_input=channels*(8192u*2u+sizeof(coefficients)); r.client_output=channels*8192u*2u;
    r.digest=crc^UINT32_MAX; r.verified=1;
    r.details="{\"taps\":32,\"block_samples\":256,\"blocks_per_channel\":32,\"coefficient_q15\":1024}";
    return r;
}
static result delay_workload(void) {
    enum {RING_SAMPLES=262144,BLOCKS=2049}; static int16_t ring[RING_SAMPLES];
    int16_t input[256],output[256]; size_t block,n,position=0; uint32_t crc=UINT32_MAX; result r={0};
    r.name="delay_resident_512k"; r.domain="DSP_memory"; r.partition="one_ring_per_tile"; r.numeric="integer_exact";
    memset(ring,0,sizeof(ring));
    for(block=0;block<BLOCKS;++block) {
        for(n=0;n<256u;++n) input[n]=sample(block*256u+n,29u);
        require_status(ec_delay_q15_chunk(input,ring+position,ring+position,output,256u,16384,24576u,&r.metrics),"resident delay");
        crc=crc_i16(crc,output,256u); position=(position+256u)%RING_SAMPLES;
    }
    r.jobs=r.calls=BLOCKS; r.resident=sizeof(ring); r.sram_state=4u; r.sram_scratch=3u*256u*2u;
    r.client_input=(uint64_t)BLOCKS*256u*2u; r.client_output=r.client_input;
    r.stateless_full_state_roundtrip=(uint64_t)BLOCKS*sizeof(ring)*2u;
    r.digest=crc^UINT32_MAX; r.state_digest=crc_i16(UINT32_MAX,ring,RING_SAMPLES)^UINT32_MAX; r.verified=1;
    r.details="{\"ring_samples\":262144,\"processed_samples\":524544,\"final_cursor\":256,"
        "\"feedback_q15\":16384,\"wet_q15\":24576,\"initial_ring\":\"lazy_zero\"}";
    return r;
}
static void halo_u8(const uint8_t *world,size_t width,size_t height,size_t first,size_t rows,uint8_t *halo) {
    size_t y,x;
    for(y=0;y<rows+2u;++y) for(x=0;x<width+2u;++x)
        halo[y*(width+2u)+x]=world[((first+y+height-1u)%height)*width+(x+width-1u)%width];
}
static void halo_u16(const uint16_t *world,size_t width,size_t height,size_t first,size_t rows,uint16_t *halo) {
    size_t y,x;
    for(y=0;y<rows+2u;++y) for(x=0;x<width+2u;++x)
        halo[y*(width+2u)+x]=world[((first+y+height-1u)%height)*width+(x+width-1u)%width];
}
static result ca_workload(void) {
    enum {W=64,H=64,TICKS=128};
    uint8_t world[W*H],next[W*H],reference[W*H],halo[(W+2)*(H+2)];
    size_t i,tick; uint32_t seed=UINT32_C(0x2468ace1),crc=UINT32_MAX; result r={0};
    r.name="ca_resident_64x64"; r.domain="cellular_simulation";
    r.partition="two_half_worlds_with_halos"; r.numeric="integer_exact";
    for(i=0;i<sizeof(world);++i) {
        seed=seed*UINT32_C(1664525)+UINT32_C(1013904223); world[i]=(uint8_t)((seed>>28)<6u);
    }
    for(tick=0;tick<TICKS;++tick) {
        halo_u8(world,W,H,0u,H,halo);
        require_status(ec_ca_step_halo(halo,W+2u,reference,W,W,H,NULL),"CA monolith");
        halo_u8(world,W,H,0u,H/2u,halo);
        require_status(ec_ca_step_halo(halo,W+2u,next,W,W,H/2u,&r.metrics),"CA RP-A");
        halo_u8(world,W,H,H/2u,H/2u,halo);
        require_status(ec_ca_step_halo(halo,W+2u,next+W*H/2u,W,W,H/2u,&r.metrics),"CA RP-B");
        require(memcmp(next,reference,sizeof(next))==0,"CA peer partition");
        memcpy(world,next,sizeof(world));
        if((tick+1u)%16u==0u) crc=crc_u8(crc,world,sizeof(world));
    }
    r.jobs=TICKS/16u; r.calls=TICKS*2u; r.resident=sizeof(world)*2u;
    r.sram_scratch=(W+2u)*(H/2u+2u)+W*H/2u;
    r.client_input=sizeof(world); r.client_output=(TICKS/16u)*sizeof(world);
    r.peer_payload=(uint64_t)TICKS*W*4u;
    r.stateless_full_state_roundtrip=(uint64_t)TICKS*sizeof(world)*2u;
    r.digest=crc^UINT32_MAX; r.state_digest=crc_u8(UINT32_MAX,world,sizeof(world))^UINT32_MAX; r.verified=1;
    r.details="{\"width\":64,\"height\":64,\"ticks\":128,\"snapshot_every\":16,"
        "\"boundary\":\"toroidal\",\"peer_rows_per_tick_total\":4,\"rule\":\"B3S23\"}";
    return r;
}
static result diffusion_workload(void) {
    enum {W=128,H=128,TICKS=64};
    static uint16_t world[W*H],next[W*H],halo[(W+2)*(H/2+2)];
    size_t x,y,tick; uint32_t crc=UINT32_MAX; result r={0};
    r.name="diffusion_resident_128x128"; r.domain="field_simulation";
    r.partition="two_half_fields_with_halos"; r.numeric="integer_exact";
    for(y=0;y<H;++y) for(x=0;x<W;++x)
        world[y*W+x]=(uint16_t)((x*193u+y*977u+x*y*7u)&65535u);
    for(tick=0;tick<TICKS;++tick) {
        halo_u16(world,W,H,0u,H/2u,halo);
        require_status(ec_diffusion_u16_halo(halo,W+2u,next,W,W,H/2u,&r.metrics),"field RP-A");
        halo_u16(world,W,H,H/2u,H/2u,halo);
        require_status(ec_diffusion_u16_halo(halo,W+2u,next+W*H/2u,W,W,H/2u,&r.metrics),"field RP-B");
        for(y=0;y<H;++y) for(x=0;x<W;++x) {
            int32_t c=world[y*W+x];
            int32_t lap=(int32_t)world[((y+H-1u)%H)*W+x]+world[((y+1u)%H)*W+x]+
                world[y*W+(x+W-1u)%W]+world[y*W+(x+1u)%W]-4*c;
            require(next[y*W+x]==(uint16_t)(c+lap/8),"field scalar oracle");
        }
        memcpy(world,next,sizeof(world));
        if((tick+1u)%32u==0u) crc=crc_u16(crc,world,W*H);
    }
    r.jobs=TICKS/32u; r.calls=TICKS*2u; r.resident=sizeof(world)*2u;
    r.sram_scratch=sizeof(halo)+sizeof(world)/2u;
    r.client_input=sizeof(world); r.client_output=(TICKS/32u)*sizeof(world);
    r.peer_payload=(uint64_t)TICKS*W*4u*sizeof(*world);
    r.stateless_full_state_roundtrip=(uint64_t)TICKS*sizeof(world)*2u;
    r.digest=crc^UINT32_MAX; r.state_digest=crc_u16(UINT32_MAX,world,W*H)^UINT32_MAX; r.verified=1;
    r.details="{\"width\":128,\"height\":128,\"ticks\":64,\"snapshot_every\":32,"
        "\"boundary\":\"toroidal\",\"format\":\"uint16\",\"quantization\":\"signed_truncate_toward_zero\"}";
    return r;
}
static result graphics_workload(void) {
    uint8_t indices[1024],alpha[1024]; uint16_t palette[256],foreground[1024],background[1024];
    size_t i,frame; uint32_t crc=UINT32_MAX; result r={0};
    r.name="field_palette_composite"; r.domain="graphics"; r.partition="independent_tiles"; r.numeric="integer_exact";
    for(i=0;i<256u;++i)
        palette[i]=(uint16_t)(((i&31u)<<11)|(((i*3u)&63u)<<5)|((i*7u)&31u));
    for(i=0;i<1024u;++i) { background[i]=(uint16_t)(i*13u); alpha[i]=(uint8_t)(i&255u); }
    for(frame=0;frame<8u;++frame) {
        require_status(ec_procedural_tile_u8(indices,32u,32u,7u,13u,(uint32_t)(frame*11u),&r.metrics),"field tile");
        require_status(ec_palette_rgb565(indices,palette,foreground,1024u,&r.metrics),"palette");
        require_status(ec_composite_rgb565(foreground,background,alpha,background,1024u,&r.metrics),"composite");
        crc=crc_u16(crc,background,1024u);
    }
    r.jobs=8u; r.calls=24u; r.resident=sizeof(background)+sizeof(palette); r.sram_scratch=6144u;
    r.client_input=r.resident+8u*12u; r.client_output=8u*sizeof(background);
    r.digest=crc^UINT32_MAX; r.state_digest=crc_u16(UINT32_MAX,background,1024u)^UINT32_MAX; r.verified=1;
    r.details="{\"width\":32,\"height\":32,\"frames\":8,\"return_format\":\"RGB565\","
        "\"role\":\"communication_heavy_negative_control\"}";
    return r;
}
static result sdr_workload(void) {
    enum {IQ_PAIRS=262144,PASSES=4}; static int16_t spool[IQ_PAIRS*2];
    static const int16_t sine16[16]={0,7654,14142,18478,20000,18478,14142,7654,
        0,-7654,-14142,-18478,-20000,-18478,-14142,-7654};
    int16_t coefficients[32],decimated[512]; ec_complex32 fft[256];
    float power[256],previous[256]={0}; size_t n,block,pass,got,peak=0;
    double mean_peak=0; static char details[512]; result r={0};
    r.name="sdr_spool_decimate_spectrum"; r.domain="SDR";
    r.partition="FIR_then_FFT_pipeline_model"; r.numeric="float_tolerance";
    for(n=0;n<IQ_PAIRS;++n) {
        spool[n*2u]=sine16[((n>>3)+4u)&15u]; spool[n*2u+1u]=sine16[(n>>3)&15u];
    }
    for(n=0;n<32u;++n) coefficients[n]=1024;
    for(pass=0;pass<PASSES;++pass) {
        ec_iq_decimator_state state;
        require_status(ec_iq_decimator_init(&state,32u,4u),"SDR FIR init"); memset(power,0,sizeof(power));
        for(block=0;block<IQ_PAIRS/1024u;++block) {
            require_status(ec_iq_decimate_q15(&state,coefficients,spool+block*2048u,
                1024u,decimated,256u,&got,&r.metrics),"SDR decimation");
            require(got==256u,"SDR block production");
            for(n=0;n<256u;++n) {
                fft[n].real=(float)decimated[n*2u]/32768.0f;
                fft[n].imag=(float)decimated[n*2u+1u]/32768.0f;
            }
            require_status(ec_fft_f32(fft,256u,0,&r.metrics),"SDR FFT");
            require_status(ec_spectrum_accumulate_f32(fft,power,256u,&r.metrics),"SDR spectrum");
        }
        if(pass!=0u) for(n=0;n<256u;++n)
            require(fabsf(power[n]-previous[n])<=0.00001f,"resident SDR repeated pass");
        memcpy(previous,power,sizeof(power)); peak=0;
        for(n=1;n<256u;++n) if(power[n]>power[peak]) peak=n;
        require(peak==8u,"SDR expected synthetic tone bin");
        mean_peak+=power[peak]/(double)(IQ_PAIRS/1024u);
    }
    r.jobs=PASSES; r.calls=PASSES*(IQ_PAIRS/1024u)*3u; r.resident=sizeof(spool);
    r.sram_state=sizeof(ec_iq_decimator_state)+sizeof(coefficients)+sizeof(power);
    r.sram_scratch=1024u*4u+sizeof(decimated)+sizeof(fft);
    r.client_input=sizeof(spool)+sizeof(coefficients); r.client_output=PASSES*sizeof(power);
    r.peer_payload=(uint64_t)PASSES*IQ_PAIRS/4u*4u;
    r.stateless_full_state_roundtrip=(uint64_t)PASSES*sizeof(spool);
    r.state_digest=crc_i16(UINT32_MAX,spool,IQ_PAIRS*2u)^UINT32_MAX; r.verified=1;
    (void)snprintf(details,sizeof(details),"{\"capture_iq_pairs\":%u,\"analysis_passes\":%u,"
        "\"decimation_factor\":4,\"fir_taps\":32,\"fft_points\":256,\"spectra_per_pass\":256,"
        "\"peak_bin\":%zu,\"mean_peak_power\":%.9g,\"result_crc_applicable\":false,"
        "\"spectrum_return_bytes_per_pass\":1024}",(unsigned)IQ_PAIRS,(unsigned)PASSES,peak,mean_peak/PASSES);
    r.details=details; return r;
}
static result oscillator_workload(void) {
    ec_oscillator voices[8]; int16_t output[256]; size_t v,block; uint32_t crc=UINT32_MAX; result r={0};
    r.name="oscillator_bank8"; r.domain="synthesis"; r.partition="one_voice_bank_per_tile"; r.numeric="integer_exact";
    for(v=0;v<8u;++v) {
        voices[v].phase=(uint32_t)(v*12345u); voices[v].increment=(uint32_t)(v+1u)<<24; voices[v].amplitude=1000;
    }
    for(block=0;block<32u;++block) {
        require_status(ec_oscillator_bank_q15(voices,8u,output,256u,&r.metrics),"oscillator bank");
        crc=crc_i16(crc,output,256u);
    }
    for(v=0;v<8u;++v) require(voices[v].phase==(uint32_t)(v*12345u),"oscillator phase wrap");
    r.jobs=r.calls=32u; r.sram_state=sizeof(voices); r.sram_scratch=sizeof(output);
    r.client_input=sizeof(voices); r.client_output=32u*sizeof(output); r.digest=crc^UINT32_MAX; r.verified=1;
    r.details="{\"voices\":8,\"samples\":8192,\"amplitude_q15_each\":1000,"
        "\"phase_modulus\":4294967296,\"table_bytes\":512}"; return r;
}
static result modal_workload(void) {
    ec_modal_coeff coefficients[8]; ec_modal_state state[8]={{0}};
    float input[256],output[256]; int16_t pcm[256]; size_t mode,n,block;
    uint32_t crc=UINT32_MAX; double energy=0; static char details[256]; result r={0};
    r.name="modal_bank8"; r.domain="synthesis"; r.partition="independent_instruments"; r.numeric="float_tolerance";
    for(mode=0;mode<8u;++mode)
        require_status(ec_modal_coeff_make(&coefficients[mode],220.0f*(1.0f+(float)mode*0.17f),
            0.1f+(float)mode*0.02f,48000.0f,0.0005f),"modal design");
    for(block=0;block<32u;++block) {
        for(n=0;n<256u;++n) input[n]=((block*256u+n)%512u)==0u?1.0f:0.0f;
        require_status(ec_modal_f32_process(coefficients,state,8u,input,output,256u,&r.metrics),"modal bank");
        for(n=0;n<256u;++n) { energy+=(double)output[n]*output[n]; pcm[n]=quantize(output[n]); }
        crc=crc_i16(crc,pcm,256u);
    }
    require(energy>0.01&&energy<100.0,"modal finite energy");
    r.jobs=r.calls=32u; r.sram_state=sizeof(coefficients)+sizeof(state); r.sram_scratch=256u*10u;
    r.client_input=sizeof(coefficients)+16u*4u; r.client_output=32u*sizeof(pcm);
    r.digest=crc^UINT32_MAX; r.verified=1;
    (void)snprintf(details,sizeof(details),"{\"modes\":8,\"samples\":8192,\"impulses\":16,"
        "\"sample_rate_parameter\":48000,\"host_output_energy\":%.9g,\"crc_cross_platform_exact\":false}",energy);
    r.details=details; return r;
}
static result biquad_workload(void) {
    ec_biquad_coeff coefficients[4]={{0.25f,0,0,-0.75f,0},{0.2f,0.1f,0.05f,-0.7f,0.2f},
        {0.5f,0,0,-0.5f,0},{0.15f,0.1f,0.05f,-0.8f,0.1f}};
    ec_biquad_state state[4]={{0}}; float input[256],output[256]; int16_t pcm[256];
    size_t n,block; uint32_t crc=UINT32_MAX; double energy=0; static char details[256]; result r={0};
    r.name="biquad_bank4"; r.domain="DSP"; r.partition="independent_channels"; r.numeric="float_tolerance";
    for(block=0;block<32u;++block) {
        for(n=0;n<256u;++n) input[n]=(float)sample(block*256u+n,71u)/32768.0f;
        require_status(ec_biquad_f32_process(coefficients,state,4u,input,output,256u,&r.metrics),"biquad bank");
        for(n=0;n<256u;++n) { energy+=(double)output[n]*output[n]; pcm[n]=quantize(output[n]); }
        crc=crc_i16(crc,pcm,256u);
    }
    r.jobs=r.calls=32u; r.sram_state=sizeof(coefficients)+sizeof(state); r.sram_scratch=256u*10u;
    r.client_input=sizeof(coefficients)+8192u*2u; r.client_output=8192u*2u;
    r.digest=crc^UINT32_MAX; r.verified=1;
    (void)snprintf(details,sizeof(details),"{\"stages\":4,\"samples\":8192,"
        "\"coefficient_validation\":\"strict_Jury\",\"host_output_energy\":%.9g,"
        "\"crc_cross_platform_exact\":false}",energy);
    r.details=details; return r;
}
int main(void) {
    result r;
    printf("{\"schema\":\"espl.compute.foundry.v1\",\"evidence\":\"deterministic_host_execution\","
        "\"hardware_measured\":false,\"physical_seconds\":null,\"target_cycles\":null,"
        "\"byte_semantics\":\"logical_payload_only_excludes_framing_control_replays\","
        "\"counter_semantics\":\"algorithmic_MACs_and_scalar_ops_exclude_validation_and_CRC\",\"workloads\":[\n");
    r=fir_workload(1u); print_result(&r,1); r=fir_workload(2u); print_result(&r,0);
    r=biquad_workload(); print_result(&r,0); r=delay_workload(); print_result(&r,0);
    r=ca_workload(); print_result(&r,0); r=diffusion_workload(); print_result(&r,0);
    r=graphics_workload(); print_result(&r,0); r=sdr_workload(); print_result(&r,0);
    r=oscillator_workload(); print_result(&r,0); r=modal_workload(); print_result(&r,0);
    puts("\n]}"); return 0;
}
