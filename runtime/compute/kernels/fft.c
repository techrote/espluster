#include "kernel_internal.h"
static int fft_count_valid(size_t count) {
    return count>=2u&&count<=EC_MAX_FFT&&(count&(count-1u))==0u;
}
ec_status ec_fft_f32(ec_complex32 *data,size_t count,int inverse,ec_metrics *metrics) {
    size_t i,j=0,length,swaps=0,butterflies=0;
    if(data==NULL||(inverse!=0&&inverse!=1)) return EC_BAD_ARGUMENT;
    if(!fft_count_valid(count)) return EC_LIMIT;
    for(i=0;i<count;++i)
        if(!isfinite(data[i].real)||!isfinite(data[i].imag)) return EC_NONFINITE;
    for(i=1;i<count;++i) {
        size_t bit=count>>1;
        while((j&bit)!=0u) { j^=bit; bit>>=1; }
        j^=bit;
        if(i<j) { ec_complex32 tmp=data[i]; data[i]=data[j]; data[j]=tmp; ++swaps; }
    }
    for(length=2u;length<=count;length*=2u) {
        float angle=(inverse!=0?6.2831853071795864769f:-6.2831853071795864769f)/(float)length;
        float step_real=cosf(angle),step_imag=sinf(angle); size_t half=length/2u;
        for(i=0;i<count;i+=length) {
            float w_real=1.0f,w_imag=0.0f;
            for(j=0;j<half;++j) {
                ec_complex32 a=data[i+j],b=data[i+j+half];
                float real=w_real*b.real-w_imag*b.imag;
                float imag=w_real*b.imag+w_imag*b.real;
                float next_real;
                data[i+j].real=a.real+real; data[i+j].imag=a.imag+imag;
                data[i+j+half].real=a.real-real; data[i+j+half].imag=a.imag-imag;
                if(!isfinite(data[i+j].real)||!isfinite(data[i+j].imag)||
                    !isfinite(data[i+j+half].real)||!isfinite(data[i+j+half].imag)) return EC_NONFINITE;
                next_real=w_real*step_real-w_imag*step_imag;
                w_imag=w_real*step_imag+w_imag*step_real; w_real=next_real; ++butterflies;
            }
        }
    }
    if(inverse!=0) {
        float scale=1.0f/(float)count;
        for(i=0;i<count;++i) { data[i].real*=scale; data[i].imag*=scale; }
    }
    ec_metrics_add(metrics,0u,(uint64_t)butterflies*16u+(inverse!=0?count*2u:0u),
        count*sizeof(*data),count*sizeof(*data),
        (uint64_t)(butterflies+swaps)*2u*sizeof(*data),(uint64_t)(butterflies+swaps)*2u*sizeof(*data));
    return EC_OK;
}
ec_status ec_spectrum_accumulate_f32(const ec_complex32 *spectrum,
    float *accumulator,size_t count,ec_metrics *metrics) {
    size_t i; float scale;
    if(spectrum==NULL||accumulator==NULL) return EC_BAD_ARGUMENT;
    if(!fft_count_valid(count)) return EC_LIMIT;
    if(ec_overlaps(spectrum,count*sizeof(*spectrum),accumulator,count*sizeof(*accumulator))) return EC_ALIAS;
    scale=1.0f/((float)count*(float)count);
    /* Bounded atomicity: validate the complete destination before mutation. */
    for(i=0;i<count;++i) {
        float power;
        if(!isfinite(spectrum[i].real)||!isfinite(spectrum[i].imag)||
            !isfinite(accumulator[i])||accumulator[i]<0.0f) return EC_NONFINITE;
        power=(spectrum[i].real*spectrum[i].real+spectrum[i].imag*spectrum[i].imag)*scale;
        if(!isfinite(power)||!isfinite(accumulator[i]+power)) return EC_NONFINITE;
    }
    for(i=0;i<count;++i) {
        float power=(spectrum[i].real*spectrum[i].real+spectrum[i].imag*spectrum[i].imag)*scale;
        accumulator[i]+=power;
    }
    ec_metrics_add(metrics,count*2u,count,count*sizeof(*spectrum),count*sizeof(*accumulator),
        count*sizeof(*accumulator),count*sizeof(*accumulator)); return EC_OK;
}
