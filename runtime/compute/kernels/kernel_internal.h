#ifndef ESPL_KERNEL_INTERNAL_H
#define ESPL_KERNEL_INTERNAL_H
#include "espl_kernels.h"
#include <limits.h>
#include <math.h>
#include <string.h>
static inline int ec_overlaps(const void *a,size_t a_bytes,const void *b,size_t b_bytes) {
    uintptr_t aa=(uintptr_t)a,bb=(uintptr_t)b;
    if(a_bytes==0u||b_bytes==0u) return 0;
    return aa<=bb ? (bb-aa<a_bytes) : (aa-bb<b_bytes);
}
static inline int16_t ec_sat16(int64_t value) {
    if(value>INT16_MAX) return INT16_MAX;
    if(value<INT16_MIN) return INT16_MIN;
    return (int16_t)value;
}
/* All callers bound magnitude far below INT64_MAX. No signed right shift. */
static inline int64_t ec_round_q15(int64_t value) {
    return value>=0 ? (value+16384)/32768 : -((-value+16384)/32768);
}
static inline int ec_stable_denominator(float a1,float a2) {
    return isfinite(a1)&&isfinite(a2)&&fabsf(a2)<1.0f&&
        1.0f+a1+a2>0.000001f&&1.0f-a1+a2>0.000001f;
}
static inline void ec_metrics_add(ec_metrics *m,uint64_t macs,uint64_t ops,
    uint64_t in,uint64_t out,uint64_t reads,uint64_t writes) {
    if(m!=NULL) {
        m->macs+=macs; m->scalar_ops+=ops; m->input_bytes+=in;
        m->output_bytes+=out; m->state_read_bytes+=reads; m->state_write_bytes+=writes;
    }
}
#endif
