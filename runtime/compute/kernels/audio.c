#include "kernel_internal.h"

const char *ec_status_name(ec_status status) {
    switch(status) {
    case EC_OK:return "ok"; case EC_BAD_ARGUMENT:return "bad_argument";
    case EC_LIMIT:return "limit"; case EC_NONFINITE:return "nonfinite";
    case EC_ALIAS:return "alias"; default:return "unknown";
    }
}
ec_status ec_fir_q15_init(ec_fir_q15_state *state,uint16_t taps) {
    if(state==NULL||taps==0u) return EC_BAD_ARGUMENT;
    if(taps>EC_MAX_FIR_TAPS) return EC_LIMIT;
    memset(state,0,sizeof(*state)); state->taps=taps; return EC_OK;
}
ec_status ec_fir_q15_process(ec_fir_q15_state *state,const int16_t *coefficients,
    const int16_t *input,int16_t *output,size_t samples,ec_metrics *metrics) {
    size_t n,k,bytes; uint16_t cursor;
    if(state==NULL||coefficients==NULL||input==NULL||output==NULL||
        samples==0u||state->taps==0u||state->cursor>=state->taps) return EC_BAD_ARGUMENT;
    if(samples>EC_MAX_AUDIO_BLOCK||state->taps>EC_MAX_FIR_TAPS) return EC_LIMIT;
    bytes=samples*sizeof(*input);
    if((input!=output&&ec_overlaps(input,bytes,output,bytes))||
        ec_overlaps(state,sizeof(*state),input,bytes)||
        ec_overlaps(state,sizeof(*state),output,bytes)||
        ec_overlaps(state,sizeof(*state),coefficients,state->taps*sizeof(*coefficients))||
        ec_overlaps(output,bytes,coefficients,state->taps*sizeof(*coefficients))) return EC_ALIAS;
    cursor=state->cursor;
    for(n=0;n<samples;++n) {
        int64_t sum=0; uint16_t history_index=cursor;
        state->history[cursor]=input[n];
        for(k=0;k<state->taps;++k) {
            sum+=(int64_t)coefficients[k]*state->history[history_index];
            history_index=history_index==0u?(uint16_t)(state->taps-1u):(uint16_t)(history_index-1u);
        }
        output[n]=ec_sat16(ec_round_q15(sum));
        ++cursor; if(cursor==state->taps) cursor=0;
    }
    state->cursor=cursor;
    ec_metrics_add(metrics,(uint64_t)samples*state->taps,(uint64_t)samples*4u,
        bytes,bytes,(uint64_t)samples*state->taps*4u,bytes);
    return EC_OK;
}
ec_status ec_iq_decimator_init(ec_iq_decimator_state *state,uint16_t taps,uint16_t factor) {
    if(state==NULL||taps==0u||factor==0u) return EC_BAD_ARGUMENT;
    if(taps>EC_MAX_FIR_TAPS||factor>64u) return EC_LIMIT;
    memset(state,0,sizeof(*state)); state->taps=taps; state->factor=factor; return EC_OK;
}
ec_status ec_iq_decimate_q15(ec_iq_decimator_state *state,const int16_t *coefficients,
    const int16_t *iq_input,size_t input_pairs,int16_t *iq_output,
    size_t output_capacity_pairs,size_t *output_pairs,ec_metrics *metrics) {
    size_t expected,n,k,produced=0,input_bytes,output_bytes; uint16_t cursor,phase;
    if(state==NULL||coefficients==NULL||iq_input==NULL||output_pairs==NULL||
        input_pairs==0u||state->taps==0u||state->factor==0u||
        state->cursor>=state->taps||state->phase>=state->factor) return EC_BAD_ARGUMENT;
    if(input_pairs>EC_MAX_AUDIO_BLOCK||state->taps>EC_MAX_FIR_TAPS||state->factor>64u) return EC_LIMIT;
    expected=(state->phase+input_pairs)/state->factor;
    if(output_capacity_pairs<expected) return EC_LIMIT;
    if(expected!=0u&&iq_output==NULL) return EC_BAD_ARGUMENT;
    input_bytes=input_pairs*2u*sizeof(*iq_input); output_bytes=expected*2u*sizeof(*iq_output);
    if(ec_overlaps(iq_input,input_bytes,iq_output,output_bytes)||
        ec_overlaps(state,sizeof(*state),iq_input,input_bytes)||
        ec_overlaps(state,sizeof(*state),iq_output,output_bytes)||
        ec_overlaps(state,sizeof(*state),coefficients,state->taps*sizeof(*coefficients))||
        ec_overlaps(iq_output,output_bytes,coefficients,state->taps*sizeof(*coefficients))||
        ec_overlaps(output_pairs,sizeof(*output_pairs),state,sizeof(*state))||
        ec_overlaps(output_pairs,sizeof(*output_pairs),iq_input,input_bytes)||
        ec_overlaps(output_pairs,sizeof(*output_pairs),iq_output,output_bytes)) return EC_ALIAS;
    cursor=state->cursor; phase=state->phase;
    for(n=0;n<input_pairs;++n) {
        state->history_i[cursor]=iq_input[n*2u]; state->history_q[cursor]=iq_input[n*2u+1u];
        ++phase;
        if(phase==state->factor) {
            int64_t sum_i=0,sum_q=0; uint16_t history_index=cursor; phase=0;
            for(k=0;k<state->taps;++k) {
                int16_t c=coefficients[k];
                sum_i+=(int64_t)c*state->history_i[history_index];
                sum_q+=(int64_t)c*state->history_q[history_index];
                history_index=history_index==0u?(uint16_t)(state->taps-1u):(uint16_t)(history_index-1u);
            }
            iq_output[produced*2u]=ec_sat16(ec_round_q15(sum_i));
            iq_output[produced*2u+1u]=ec_sat16(ec_round_q15(sum_q)); ++produced;
        }
        ++cursor; if(cursor==state->taps) cursor=0;
    }
    state->cursor=cursor; state->phase=phase; *output_pairs=produced;
    ec_metrics_add(metrics,(uint64_t)produced*state->taps*2u,
        (uint64_t)input_pairs*3u+(uint64_t)produced*4u,input_bytes,output_bytes,
        (uint64_t)produced*state->taps*6u,input_bytes);
    return EC_OK;
}
static int biquad_valid(const ec_biquad_coeff *c) {
    return isfinite(c->b0)&&isfinite(c->b1)&&isfinite(c->b2)&&ec_stable_denominator(c->a1,c->a2);
}
ec_status ec_biquad_f32_process(const ec_biquad_coeff *coefficients,
    ec_biquad_state *state,size_t stages,const float *input,float *output,
    size_t samples,ec_metrics *metrics) {
    ec_biquad_state local[EC_MAX_BIQUADS]; size_t n,k,bytes;
    if(coefficients==NULL||state==NULL||input==NULL||output==NULL||stages==0u||samples==0u)
        return EC_BAD_ARGUMENT;
    if(stages>EC_MAX_BIQUADS||samples>EC_MAX_AUDIO_BLOCK) return EC_LIMIT;
    bytes=samples*sizeof(*input);
    if((input!=output&&ec_overlaps(input,bytes,output,bytes))||
        ec_overlaps(state,stages*sizeof(*state),input,bytes)||
        ec_overlaps(state,stages*sizeof(*state),output,bytes)||
        ec_overlaps(state,stages*sizeof(*state),coefficients,stages*sizeof(*coefficients))||
        ec_overlaps(output,bytes,coefficients,stages*sizeof(*coefficients))) return EC_ALIAS;
    for(k=0;k<stages;++k) {
        if(!biquad_valid(&coefficients[k])) return EC_BAD_ARGUMENT;
        if(!isfinite(state[k].z1)||!isfinite(state[k].z2)) return EC_NONFINITE;
        local[k]=state[k];
    }
    for(n=0;n<samples;++n) if(!isfinite(input[n])) return EC_NONFINITE;
    for(n=0;n<samples;++n) {
        float x=input[n];
        for(k=0;k<stages;++k) {
            const ec_biquad_coeff *c=&coefficients[k];
            float y=c->b0*x+local[k].z1;
            float z1=c->b1*x-c->a1*y+local[k].z2;
            float z2=c->b2*x-c->a2*y;
            if(!isfinite(y)||!isfinite(z1)||!isfinite(z2)) return EC_NONFINITE;
            local[k].z1=z1; local[k].z2=z2; x=y;
        }
        output[n]=x;
    }
    memcpy(state,local,stages*sizeof(*state));
    ec_metrics_add(metrics,(uint64_t)samples*stages*4u,(uint64_t)samples*stages,
        bytes,bytes,(uint64_t)samples*stages*(sizeof(*state)+sizeof(*coefficients)),
        (uint64_t)samples*stages*sizeof(*state));
    return EC_OK;
}
ec_status ec_modal_coeff_make(ec_modal_coeff *coefficient,float frequency_hz,
    float decay_seconds,float sample_rate_hz,float gain) {
    ec_modal_coeff c; float radius;
    if(coefficient==NULL||!isfinite(frequency_hz)||!isfinite(decay_seconds)||
        !isfinite(sample_rate_hz)||!isfinite(gain)||frequency_hz<=0.0f||
        sample_rate_hz<=0.0f||frequency_hz>=sample_rate_hz*0.5f||decay_seconds<=0.0f)
        return EC_BAD_ARGUMENT;
    radius=expf(-1.0f/(decay_seconds*sample_rate_hz));
    c.a1=-2.0f*radius*cosf(6.2831853071795864769f*frequency_hz/sample_rate_hz);
    c.a2=radius*radius; c.gain=gain;
    if(!ec_stable_denominator(c.a1,c.a2)) return EC_BAD_ARGUMENT;
    *coefficient=c; return EC_OK;
}
ec_status ec_modal_f32_process(const ec_modal_coeff *coefficients,
    ec_modal_state *state,size_t modes,const float *excitation,float *output,
    size_t samples,ec_metrics *metrics) {
    ec_modal_state local[EC_MAX_BIQUADS]; size_t n,k,bytes;
    if(coefficients==NULL||state==NULL||excitation==NULL||output==NULL||modes==0u||samples==0u)
        return EC_BAD_ARGUMENT;
    if(modes>EC_MAX_BIQUADS||samples>EC_MAX_AUDIO_BLOCK) return EC_LIMIT;
    bytes=samples*sizeof(*excitation);
    if((excitation!=output&&ec_overlaps(excitation,bytes,output,bytes))||
        ec_overlaps(state,modes*sizeof(*state),excitation,bytes)||
        ec_overlaps(state,modes*sizeof(*state),output,bytes)||
        ec_overlaps(state,modes*sizeof(*state),coefficients,modes*sizeof(*coefficients))||
        ec_overlaps(output,bytes,coefficients,modes*sizeof(*coefficients))) return EC_ALIAS;
    for(k=0;k<modes;++k) {
        if(!isfinite(coefficients[k].gain)||!ec_stable_denominator(coefficients[k].a1,coefficients[k].a2))
            return EC_BAD_ARGUMENT;
        if(!isfinite(state[k].y1)||!isfinite(state[k].y2)) return EC_NONFINITE;
        local[k]=state[k];
    }
    for(n=0;n<samples;++n) if(!isfinite(excitation[n])) return EC_NONFINITE;
    for(n=0;n<samples;++n) {
        float sum=0.0f;
        for(k=0;k<modes;++k) {
            const ec_modal_coeff *c=&coefficients[k];
            float y=c->gain*excitation[n]-c->a1*local[k].y1-c->a2*local[k].y2;
            if(!isfinite(y)) return EC_NONFINITE;
            local[k].y2=local[k].y1; local[k].y1=y; sum+=y;
            if(!isfinite(sum)) return EC_NONFINITE;
        }
        output[n]=sum;
    }
    memcpy(state,local,modes*sizeof(*state));
    ec_metrics_add(metrics,(uint64_t)samples*modes*3u,0u,bytes,bytes,
        (uint64_t)samples*modes*(sizeof(*state)+sizeof(*coefficients)),
        (uint64_t)samples*modes*sizeof(*state));
    return EC_OK;
}
ec_status ec_delay_q15_chunk(const int16_t *input,const int16_t *delayed,
    int16_t *ring_update,int16_t *output,size_t samples,int16_t feedback,
    uint16_t wet,ec_metrics *metrics) {
    size_t i,bytes;
    if(input==NULL||delayed==NULL||ring_update==NULL||output==NULL||samples==0u||wet>32768u)
        return EC_BAD_ARGUMENT;
    if(samples>EC_MAX_AUDIO_BLOCK) return EC_LIMIT;
    bytes=samples*sizeof(*input);
    if((input!=output&&ec_overlaps(input,bytes,output,bytes))||
        (delayed!=ring_update&&ec_overlaps(delayed,bytes,ring_update,bytes))||
        ec_overlaps(output,bytes,ring_update,bytes)||ec_overlaps(output,bytes,delayed,bytes)||
        ec_overlaps(ring_update,bytes,input,bytes)) return EC_ALIAS;
    for(i=0;i<samples;++i) {
        int16_t x=input[i],old=delayed[i];
        ring_update[i]=ec_sat16((int64_t)x+ec_round_q15((int64_t)old*feedback));
        output[i]=ec_sat16(ec_round_q15((int64_t)x*(32768u-wet)+(int64_t)old*wet));
    }
    ec_metrics_add(metrics,(uint64_t)samples*3u,(uint64_t)samples*4u,bytes,bytes,bytes,bytes);
    return EC_OK;
}
#include "sine_table.h"
ec_status ec_oscillator_bank_q15(ec_oscillator *voices,size_t voice_count,
    int16_t *output,size_t samples,ec_metrics *metrics) {
    size_t n,v;
    if(voices==NULL||output==NULL||voice_count==0u||samples==0u) return EC_BAD_ARGUMENT;
    if(voice_count>EC_MAX_OSCILLATORS||samples>EC_MAX_AUDIO_BLOCK) return EC_LIMIT;
    if(ec_overlaps(voices,voice_count*sizeof(*voices),output,samples*sizeof(*output))) return EC_ALIAS;
    for(n=0;n<samples;++n) {
        int64_t sum=0;
        for(v=0;v<voice_count;++v) {
            uint32_t index=voices[v].phase>>24;
            uint32_t fraction=(voices[v].phase>>8)&UINT32_C(65535);
            int32_t a=ec_sine_q15[index],b=ec_sine_q15[(index+1u)&255u];
            int64_t interpolation=(int64_t)(b-a)*fraction;
            int32_t sine=a+(int32_t)(interpolation>=0?(interpolation+32768)/65536:
                -((-interpolation+32768)/65536));
            sum+=(int64_t)sine*voices[v].amplitude;
            voices[v].phase+=voices[v].increment;
        }
        output[n]=ec_sat16(ec_round_q15(sum));
    }
    ec_metrics_add(metrics,(uint64_t)samples*voice_count,(uint64_t)samples*(voice_count*8u+2u),
        0u,samples*sizeof(*output),(uint64_t)samples*voice_count*14u,
        (uint64_t)samples*voice_count*4u);
    return EC_OK;
}
