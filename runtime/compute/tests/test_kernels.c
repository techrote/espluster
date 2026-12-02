#include "espl_kernels.h"
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned long checks;
#define CHECK(p) do { ++checks; if(!(p)) { \
    fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#p); exit(1); } } while(0)
static uint32_t rng=UINT32_C(0x13579bdf);
static uint32_t random32(void) { rng^=rng<<13; rng^=rng>>17; rng^=rng<<5; return rng; }
static int16_t random16(void) { return (int16_t)((int32_t)(random32()&65535u)-32768); }
static int16_t reference_round(int64_t sum) {
    int64_t value=sum<0?-((16384-sum)/32768):(sum+16384)/32768;
    if(value< -32768) return -32768;
    if(value>32767) return 32767;
    return (int16_t)value;
}
static int16_t reference_saturate(int64_t value) {
    return value>32767?32767:(value< -32768?-32768:(int16_t)value);
}
static void test_fir(void) {
    static const uint16_t taps_cases[]={1,2,3,7,16,32,64};
    int16_t in[257],out[257],split[257],coefficients[EC_MAX_FIR_TAPS]; size_t c,i,j;
    for(i=0;i<257u;++i) in[i]=random16();
    for(c=0;c<sizeof(taps_cases)/sizeof(taps_cases[0]);++c) {
        ec_fir_q15_state state,part; ec_metrics metrics={0}; uint16_t taps=taps_cases[c];
        for(i=0;i<taps;++i) coefficients[i]=(int16_t)(random16()/(int)(taps+1u));
        CHECK(ec_fir_q15_init(&state,taps)==EC_OK); CHECK(ec_fir_q15_init(&part,taps)==EC_OK);
        CHECK(ec_fir_q15_process(&state,coefficients,in,out,257u,&metrics)==EC_OK);
        CHECK(metrics.macs==257u*taps);
        CHECK(ec_fir_q15_process(&part,coefficients,in,split,93u,NULL)==EC_OK);
        CHECK(ec_fir_q15_process(&part,coefficients,in+93u,split+93u,164u,NULL)==EC_OK);
        CHECK(memcmp(&part,&state,sizeof(state))==0);
        for(i=0;i<257u;++i) {
            int64_t sum=0;
            for(j=0;j<taps&&j<=i;++j) sum+=(int64_t)in[i-j]*coefficients[j];
            CHECK(out[i]==reference_round(sum)); CHECK(split[i]==out[i]);
        }
    }
    {
        ec_fir_q15_state state; int16_t c1=16384,x[]={1,-1,32767,-32768};
        CHECK(ec_fir_q15_init(&state,1u)==EC_OK);
        CHECK(ec_fir_q15_process(&state,&c1,x,x,4u,NULL)==EC_OK);
        CHECK(x[0]==1&&x[1]==-1&&x[2]==16384&&x[3]==-16384);
        CHECK(ec_fir_q15_process(&state,&c1,in,in+1,4u,NULL)==EC_ALIAS);
        CHECK(ec_fir_q15_process(&state,&c1,in,out,EC_MAX_AUDIO_BLOCK+1u,NULL)==EC_LIMIT);
        CHECK(ec_fir_q15_process(&state,&c1,state.history,out,1u,NULL)==EC_ALIAS);
        CHECK(ec_fir_q15_process(&state,&c1,in,out,0u,NULL)==EC_BAD_ARGUMENT);
        CHECK(ec_fir_q15_init(&state,EC_MAX_FIR_TAPS+1u)==EC_LIMIT);
        CHECK(ec_fir_q15_init(NULL,1u)==EC_BAD_ARGUMENT);
    }
    {
        ec_fir_q15_state state;
        for(i=0;i<64u;++i) coefficients[i]=32767;
        for(i=0;i<257u;++i) in[i]=32767;
        CHECK(ec_fir_q15_init(&state,64u)==EC_OK);
        CHECK(ec_fir_q15_process(&state,coefficients,in,out,257u,NULL)==EC_OK);
        CHECK(out[63]==32767);
        for(i=0;i<257u;++i) in[i]=-32768;
        CHECK(ec_fir_q15_init(&state,64u)==EC_OK);
        CHECK(ec_fir_q15_process(&state,coefficients,in,out,257u,NULL)==EC_OK);
        CHECK(out[63]==-32768);
    }
}
static void test_iq(void) {
    static const uint16_t factors[]={1,2,3,4,16,64};
    int16_t in[514],out[514],split[514],coefficients[17]; size_t i,f,got,got_part,total,j;
    for(i=0;i<514u;++i) in[i]=random16();
    for(i=0;i<17u;++i) coefficients[i]=1024;
    for(f=0;f<sizeof(factors)/sizeof(factors[0]);++f) {
        ec_iq_decimator_state state,part,before;
        CHECK(ec_iq_decimator_init(&state,17u,factors[f])==EC_OK);
        CHECK(ec_iq_decimator_init(&part,17u,factors[f])==EC_OK); before=state;
        CHECK(ec_iq_decimate_q15(&state,coefficients,in,257u,out,0u,&got,NULL)==EC_LIMIT);
        CHECK(memcmp(&state,&before,sizeof(state))==0);
        CHECK(ec_iq_decimate_q15(&state,coefficients,in,257u,out,257u,&got,NULL)==EC_OK);
        CHECK(got==257u/factors[f]);
        CHECK(ec_iq_decimate_q15(&part,coefficients,in,17u,split,257u,&got_part,NULL)==EC_OK);
        total=got_part;
        CHECK(ec_iq_decimate_q15(&part,coefficients,in+34u,61u,split+total*2u,257u-total,&got_part,NULL)==EC_OK);
        total+=got_part;
        CHECK(ec_iq_decimate_q15(&part,coefficients,in+156u,179u,split+total*2u,257u-total,&got_part,NULL)==EC_OK);
        total+=got_part;
        CHECK(total==got&&memcmp(&state,&part,sizeof(state))==0);
        for(i=0;i<got;++i) {
            size_t position=(i+1u)*factors[f]-1u; int64_t re=0,im=0;
            for(j=0;j<17u&&j<=position;++j) {
                re+=(int64_t)in[(position-j)*2u]*coefficients[j];
                im+=(int64_t)in[(position-j)*2u+1u]*coefficients[j];
            }
            CHECK(out[i*2u]==reference_round(re));
            CHECK(out[i*2u+1u]==reference_round(im));
            CHECK(split[i*2u]==out[i*2u]&&split[i*2u+1u]==out[i*2u+1u]);
        }
    }
    {
        ec_iq_decimator_state state;
        CHECK(ec_iq_decimator_init(&state,17u,64u)==EC_OK);
        CHECK(ec_iq_decimate_q15(&state,coefficients,in,1u,NULL,0u,&got,NULL)==EC_OK);
        CHECK(got==0u&&state.phase==1u);
        CHECK(ec_iq_decimate_q15(&state,coefficients,in,256u,in,256u,&got,NULL)==EC_ALIAS);
        CHECK(ec_iq_decimator_init(&state,0u,1u)==EC_BAD_ARGUMENT);
        CHECK(ec_iq_decimator_init(&state,1u,65u)==EC_LIMIT);
    }
}
static void test_biquads_and_modes(void) {
    float input[256],output[256],split[256];
    ec_biquad_coeff coefficient[2]={{0.25f,0.0f,0.0f,-0.75f,0.0f},{0.2f,0.1f,0.05f,-0.7f,0.2f}};
    ec_biquad_state state[2]={{0}},part[2]={{0}},before[2]; size_t n,k;
    double z1[2]={0},z2[2]={0};
    for(n=0;n<256u;++n) input[n]=(float)random16()/32768.0f;
    CHECK(ec_biquad_f32_process(coefficient,state,2u,input,output,256u,NULL)==EC_OK);
    CHECK(ec_biquad_f32_process(coefficient,part,2u,input,split,91u,NULL)==EC_OK);
    CHECK(ec_biquad_f32_process(coefficient,part,2u,input+91u,split+91u,165u,NULL)==EC_OK);
    CHECK(memcmp(state,part,sizeof(state))==0);
    for(n=0;n<256u;++n) {
        double x=input[n];
        for(k=0;k<2u;++k) {
            double y=coefficient[k].b0*x+z1[k];
            z1[k]=coefficient[k].b1*x-coefficient[k].a1*y+z2[k];
            z2[k]=coefficient[k].b2*x-coefficient[k].a2*y; x=y;
        }
        CHECK(fabs(output[n]-x)<0.000002); CHECK(output[n]==split[n]);
    }
    memset(state,0,sizeof(state));
    for(n=0;n<256u;++n) input[n]=1.0f;
    CHECK(ec_biquad_f32_process(coefficient,state,1u,input,output,256u,NULL)==EC_OK);
    for(n=0;n<256u;++n) CHECK(fabs(output[n]-(1.0-pow(0.75,(double)n+1.0)))<0.000002);
    memcpy(before,state,sizeof(state)); input[255]=NAN; output[0]=123.0f;
    CHECK(ec_biquad_f32_process(coefficient,state,1u,input,output,256u,NULL)==EC_NONFINITE);
    CHECK(output[0]==123.0f&&memcmp(state,before,sizeof(state))==0);
    input[255]=1.0f; coefficient[0].a2=1.0f;
    CHECK(ec_biquad_f32_process(coefficient,state,1u,input,output,256u,NULL)==EC_BAD_ARGUMENT);
    coefficient[0].a2=0.0f; coefficient[0].b0=FLT_MAX; input[0]=FLT_MAX;
    CHECK(ec_biquad_f32_process(coefficient,state,1u,input,output,256u,NULL)==EC_NONFINITE);
    CHECK(memcmp(state,before,sizeof(state))==0);
    {
        ec_modal_coeff modes[2]; ec_modal_state mode_state[2]={{0}},mode_part[2]={{0}};
        double y1[2]={0},y2[2]={0};
        CHECK(ec_modal_coeff_make(&modes[0],440.0f,0.1f,48000.0f,0.2f)==EC_OK);
        CHECK(ec_modal_coeff_make(&modes[1],660.0f,0.2f,48000.0f,0.1f)==EC_OK);
        CHECK(ec_modal_coeff_make(&modes[1],24000.0f,0.2f,48000.0f,0.1f)==EC_BAD_ARGUMENT);
        for(n=0;n<256u;++n) input[n]=n==0u?1.0f:0.0f;
        CHECK(ec_modal_f32_process(modes,mode_state,2u,input,output,256u,NULL)==EC_OK);
        CHECK(ec_modal_f32_process(modes,mode_part,2u,input,split,13u,NULL)==EC_OK);
        CHECK(ec_modal_f32_process(modes,mode_part,2u,input+13u,split+13u,243u,NULL)==EC_OK);
        for(n=0;n<256u;++n) {
            double sum=0.0;
            for(k=0;k<2u;++k) {
                double y=modes[k].gain*input[n]-modes[k].a1*y1[k]-modes[k].a2*y2[k];
                y2[k]=y1[k]; y1[k]=y; sum+=y;
            }
            CHECK(fabs(output[n]-sum)<0.0005); CHECK(output[n]==split[n]);
        }
        CHECK(memcmp(mode_state,mode_part,sizeof(mode_state))==0);
    }
}
static void run_delay(int16_t *ring,size_t length,const int16_t *input,
    int16_t *output,size_t total,size_t block) {
    size_t at=0,cursor=0;
    while(at<total) {
        size_t n=total-at;
        if(n>block) n=block;
        if(n>length-cursor) n=length-cursor;
        CHECK(ec_delay_q15_chunk(input+at,ring+cursor,ring+cursor,output+at,n,16384,24576u,NULL)==EC_OK);
        at+=n; cursor=(cursor+n)%length;
    }
}
static void test_delay_and_oscillators(void) {
    int16_t ring[17]={0},ring_part[17]={0},oracle_ring[17]={0};
    int16_t input[513],out[513],split[513]; size_t n;
    for(n=0;n<513u;++n) input[n]=random16();
    run_delay(ring,17u,input,out,513u,64u); run_delay(ring_part,17u,input,split,513u,7u);
    for(n=0;n<513u;++n) {
        int16_t old=oracle_ring[n%17u];
        int16_t expected=reference_round((int64_t)input[n]*8192+(int64_t)old*24576);
        oracle_ring[n%17u]=reference_saturate((int64_t)input[n]+reference_round((int64_t)old*16384));
        CHECK(out[n]==expected&&split[n]==expected);
    }
    CHECK(memcmp(ring,oracle_ring,sizeof(ring))==0); CHECK(memcmp(ring,ring_part,sizeof(ring))==0);
    CHECK(ec_delay_q15_chunk(input,ring,ring,out,17u,0,0u,NULL)==EC_OK);
    for(n=0;n<17u;++n) CHECK(out[n]==input[n]);
    CHECK(ec_delay_q15_chunk(input,ring,ring,input,17u,0,32768u,NULL)==EC_OK);
    CHECK(ec_delay_q15_chunk(input,ring,out,out,17u,0,0u,NULL)==EC_ALIAS);
    CHECK(ec_delay_q15_chunk(input,ring,ring,out,17u,0,32769u,NULL)==EC_BAD_ARGUMENT);
    {
        ec_oscillator voice={0u,UINT32_C(1)<<24,32767};
        CHECK(ec_oscillator_bank_q15(&voice,1u,out,256u,NULL)==EC_OK); CHECK(voice.phase==0u);
        for(n=0;n<256u;++n) {
            double sine=sin(6.2831853071795864769*(double)n/256.0);
            long ideal=lround(sine*32767.0*32767.0/32768.0);
            CHECK(labs((long)out[n]-ideal)<=1);
        }
    }
    {
        ec_oscillator voices[3]={{UINT32_C(1234567),UINT32_C(23012345),12000},
            {UINT32_C(4000000000),UINT32_C(57890123),11000},{0,UINT32_C(9876543),-6000}},parts[3];
        memcpy(parts,voices,sizeof(voices));
        CHECK(ec_oscillator_bank_q15(voices,3u,out,513u,NULL)==EC_OK);
        CHECK(ec_oscillator_bank_q15(parts,3u,split,17u,NULL)==EC_OK);
        CHECK(ec_oscillator_bank_q15(parts,3u,split+17u,496u,NULL)==EC_OK);
        CHECK(memcmp(voices,parts,sizeof(voices))==0); CHECK(memcmp(out,split,sizeof(out))==0);
        CHECK(ec_oscillator_bank_q15(voices,EC_MAX_OSCILLATORS+1u,out,1u,NULL)==EC_LIMIT);
    }
}
static void test_fft(void) {
    ec_complex32 data[EC_MAX_FFT],original[EC_MAX_FFT]; float power[EC_MAX_FFT]={0};
    size_t count,n,k;
    for(count=2u;count<=32u;count*=2u) {
        for(n=0;n<count;++n) { data[n].real=(float)random16()/32768.0f; data[n].imag=(float)random16()/32768.0f; }
        memcpy(original,data,count*sizeof(*data)); CHECK(ec_fft_f32(data,count,0,NULL)==EC_OK);
        for(k=0;k<count;++k) {
            double real=0,imag=0;
            for(n=0;n<count;++n) {
                double angle=-6.2831853071795864769*(double)(k*n)/(double)count;
                real+=original[n].real*cos(angle)-original[n].imag*sin(angle);
                imag+=original[n].real*sin(angle)+original[n].imag*cos(angle);
            }
            CHECK(fabs(data[k].real-real)<0.0001); CHECK(fabs(data[k].imag-imag)<0.0001);
        }
        CHECK(ec_fft_f32(data,count,1,NULL)==EC_OK);
        for(n=0;n<count;++n) {
            CHECK(fabsf(data[n].real-original[n].real)<0.00001f);
            CHECK(fabsf(data[n].imag-original[n].imag)<0.00001f);
        }
    }
    for(count=256u;count<=EC_MAX_FFT;count*=2u) {
        for(n=0;n<count;++n) {
            double angle=6.2831853071795864769*(double)(17u*n)/(double)count;
            data[n].real=(float)cos(angle); data[n].imag=(float)sin(angle);
        }
        CHECK(ec_fft_f32(data,count,0,NULL)==EC_OK);
        CHECK(fabsf(data[17].real-(float)count)<(float)count*0.0001f);
        for(n=0;n<count;++n) if(n!=17u) {
            CHECK(fabsf(data[n].real)<(float)count*0.0001f);
            CHECK(fabsf(data[n].imag)<(float)count*0.0001f);
        }
        memset(power,0,sizeof(power));
        CHECK(ec_spectrum_accumulate_f32(data,power,count,NULL)==EC_OK);
        CHECK(ec_spectrum_accumulate_f32(data,power,count,NULL)==EC_OK);
        CHECK(fabsf(power[17]-2.0f)<0.0002f);
        power[count-1u]=FLT_MAX; data[count-1u].real=FLT_MAX;
        CHECK(ec_spectrum_accumulate_f32(data,power,count,NULL)==EC_NONFINITE);
        CHECK(fabsf(power[17]-2.0f)<0.0002f);
    }
    data[0].real=NAN; CHECK(ec_fft_f32(data,8u,0,NULL)==EC_NONFINITE);
    CHECK(ec_fft_f32(data,3u,0,NULL)==EC_LIMIT); CHECK(ec_fft_f32(data,8u,2,NULL)==EC_BAD_ARGUMENT);
    CHECK(ec_spectrum_accumulate_f32(data,(float *)data,8u,NULL)==EC_ALIAS);
}
static void halo8(const uint8_t *world,size_t width,size_t height,size_t first,size_t rows,uint8_t *halo) {
    size_t y,x;
    for(y=0;y<rows+2u;++y) for(x=0;x<width+2u;++x)
        halo[y*(width+2u)+x]=world[((first+y+height-1u)%height)*width+(x+width-1u)%width];
}
static void halo16(const uint16_t *world,size_t width,size_t height,size_t first,size_t rows,uint16_t *halo) {
    size_t y,x;
    for(y=0;y<rows+2u;++y) for(x=0;x<width+2u;++x)
        halo[y*(width+2u)+x]=world[((first+y+height-1u)%height)*width+(x+width-1u)%width];
}
static void ca_reference(const uint8_t *world,size_t width,size_t height,uint8_t *out) {
    size_t y,x;
    for(y=0;y<height;++y) for(x=0;x<width;++x) {
        int dy,dx,neighbors=0;
        for(dy=-1;dy<=1;++dy) for(dx=-1;dx<=1;++dx) {
            size_t yy=(size_t)((int)y+(int)height+dy)%height;
            size_t xx=(size_t)((int)x+(int)width+dx)%width;
            if(dy!=0||dx!=0) neighbors+=world[yy*width+xx]!=0u;
        }
        out[y*width+x]=(uint8_t)(neighbors==3||(neighbors==2&&world[y*width+x]!=0u));
    }
}
static void test_cells_and_fields(void) {
    enum {W=17,H=13,CELLS=W*H};
    uint8_t world[CELLS],full[CELLS],partition[CELLS],reference[CELLS],halo[(W+2)*(H+2)];
    uint16_t field[CELLS],next[CELLS],split[CELLS],padded[(W+2)*(H+2)];
    size_t i,tick,y,x;
    for(i=0;i<CELLS;++i) world[i]=(uint8_t)((random32()%10u)<4u);
    for(tick=0;tick<37u;++tick) {
        halo8(world,W,H,0u,H,halo);
        CHECK(ec_ca_step_halo(halo,W+2u,full,W,W,H,NULL)==EC_OK);
        halo8(world,W,H,0u,5u,halo);
        CHECK(ec_ca_step_halo(halo,W+2u,partition,W,W,5u,NULL)==EC_OK);
        halo8(world,W,H,5u,8u,halo);
        CHECK(ec_ca_step_halo(halo,W+2u,partition+W*5u,W,W,8u,NULL)==EC_OK);
        ca_reference(world,W,H,reference);
        for(i=0;i<CELLS;++i) CHECK(full[i]==reference[i]&&partition[i]==reference[i]);
        memcpy(world,full,sizeof(world));
    }
    memset(world,0,sizeof(world));
    world[1]=1; world[W+2]=1; world[2*W]=1; world[2*W+1]=1; world[2*W+2]=1;
    for(tick=0;tick<4u;++tick) {
        halo8(world,W,H,0u,H,halo); CHECK(ec_ca_step_halo(halo,W+2u,full,W,W,H,NULL)==EC_OK);
        memcpy(world,full,sizeof(world));
    }
    memset(reference,0,sizeof(reference));
    reference[W+2]=1; reference[2*W+3]=1; reference[3*W+1]=1; reference[3*W+2]=1; reference[3*W+3]=1;
    CHECK(memcmp(world,reference,sizeof(world))==0);
    CHECK(ec_ca_step_halo(halo,W+2u,halo,W,W,H,NULL)==EC_ALIAS);
    CHECK(ec_ca_step_halo(halo,W,full,W,W,H,NULL)==EC_BAD_ARGUMENT);
    CHECK(ec_ca_step_halo(halo,259u,full,W,W,H,NULL)==EC_LIMIT);
    for(i=0;i<CELLS;++i) field[i]=(uint16_t)(random32()&65535u);
    for(tick=0;tick<29u;++tick) {
        uint16_t minimum=65535,maximum=0;
        for(i=0;i<CELLS;++i) { if(field[i]<minimum) minimum=field[i]; if(field[i]>maximum) maximum=field[i]; }
        halo16(field,W,H,0u,H,padded);
        CHECK(ec_diffusion_u16_halo(padded,W+2u,next,W,W,H,NULL)==EC_OK);
        halo16(field,W,H,0u,5u,padded);
        CHECK(ec_diffusion_u16_halo(padded,W+2u,split,W,W,5u,NULL)==EC_OK);
        halo16(field,W,H,5u,8u,padded);
        CHECK(ec_diffusion_u16_halo(padded,W+2u,split+W*5u,W,W,8u,NULL)==EC_OK);
        for(y=0;y<H;++y) for(x=0;x<W;++x) {
            int32_t c=field[y*W+x];
            int32_t delta=(int32_t)field[((y+H-1u)%H)*W+x]+field[((y+1u)%H)*W+x]+
                field[y*W+(x+W-1u)%W]+field[y*W+(x+1u)%W]-4*c;
            CHECK(next[y*W+x]==(uint16_t)(c+delta/8));
            CHECK(next[y*W+x]==split[y*W+x]);
            CHECK(next[y*W+x]>=minimum&&next[y*W+x]<=maximum);
        }
        memcpy(field,next,sizeof(field));
    }
    for(i=0;i<CELLS;++i) field[i]=50000u;
    halo16(field,W,H,0u,H,padded);
    CHECK(ec_diffusion_u16_halo(padded,W+2u,next,W,W,H,NULL)==EC_OK);
    for(i=0;i<CELLS;++i) CHECK(next[i]==50000u);
}
static void test_graphics(void) {
    uint8_t indices[256],alpha[256],field[256],split[256],moved[256];
    uint16_t palette[256],output[256],background[256]; size_t i,y;
    for(i=0;i<256u;++i) {
        indices[i]=(uint8_t)i;
        palette[i]=(uint16_t)(((i&31u)<<11)|(((i*3u)&63u)<<5)|((i*7u)&31u));
        background[i]=(uint16_t)~palette[i]; alpha[i]=(uint8_t)i;
    }
    CHECK(ec_palette_rgb565(indices,palette,output,256u,NULL)==EC_OK);
    for(i=0;i<256u;++i) CHECK(output[i]==palette[i]);
    CHECK(ec_palette_rgb565(indices,palette,palette,256u,NULL)==EC_ALIAS);
    CHECK(ec_composite_rgb565(palette,background,alpha,output,256u,NULL)==EC_OK);
    for(i=0;i<256u;++i) {
        unsigned shift;
        for(shift=0;shift<=11u;shift+=shift==0u?5u:6u) {
            unsigned mask=shift==5u?63u:31u; double ratio=(double)alpha[i]/255.0;
            unsigned expected=(unsigned)floor(((palette[i]>>shift)&mask)*ratio+
                ((background[i]>>shift)&mask)*(1.0-ratio)+0.5);
            CHECK(((output[i]>>shift)&mask)==expected);
        }
    }
    CHECK(output[0]==background[0]&&output[255]==palette[255]);
    CHECK(ec_composite_rgb565(palette,background,alpha,palette,256u,NULL)==EC_OK);
    CHECK(memcmp(output,palette,sizeof(output))==0);
    CHECK(ec_procedural_tile_u8(field,16u,16u,19u,7u,11u,NULL)==EC_OK);
    for(y=0;y<16u;++y) {
        CHECK(ec_procedural_tile_u8(split+y*16u,7u,1u,19u,(uint32_t)(7u+y),11u,NULL)==EC_OK);
        CHECK(ec_procedural_tile_u8(split+y*16u+7u,9u,1u,26u,(uint32_t)(7u+y),11u,NULL)==EC_OK);
    }
    CHECK(ec_procedural_tile_u8(moved,16u,16u,275u,263u,11u,NULL)==EC_OK);
    CHECK(memcmp(field,split,sizeof(field))==0&&memcmp(field,moved,sizeof(field))==0);
    CHECK(ec_procedural_tile_u8(field,256u,17u,0u,0u,0u,NULL)==EC_LIMIT);
}
int main(void) {
    test_fir(); test_iq(); test_biquads_and_modes(); test_delay_and_oscillators();
    test_fft(); test_cells_and_fields(); test_graphics();
    CHECK(strcmp(ec_status_name(EC_OK),"ok")==0);
    printf("kernel tests PASS: %lu assertions; integer oracles, double DFT/filter references, partition and persistence checks\n",checks);
    return 0;
}
