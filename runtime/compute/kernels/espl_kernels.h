#ifndef ESPL_KERNELS_H
#define ESPL_KERNELS_H
/* Bounded portable static kernels. Caller owns buffers, authorization, epochs,
 * staging and cancellation boundaries. No remote addresses or dynamic allocation.
 * Draft/HOLD: no physical or throughput qualification. Do not use fast-math. */
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define EC_MAX_AUDIO_BLOCK 1024u
#define EC_MAX_FIR_TAPS 64u
#define EC_MAX_BIQUADS 8u
#define EC_MAX_OSCILLATORS 16u
#define EC_MAX_FFT 1024u
#define EC_MAX_TILE_WIDTH 256u
#define EC_MAX_TILE_ROWS 64u
#define EC_MAX_PIXELS 4096u
typedef enum { EC_OK=0, EC_BAD_ARGUMENT=1, EC_LIMIT=2, EC_NONFINITE=3, EC_ALIAS=4 } ec_status;
/* Algorithmic MACs (multiply+add), scalar ops and logical sample accesses.
 * Excludes validation/CRC overhead; not cycles, bus transactions or wire bytes.
 * Caller resets bounded-job counters; never interpret them as physical timing. */
typedef struct { uint64_t macs, scalar_ops, input_bytes, output_bytes,
    state_read_bytes, state_write_bytes; } ec_metrics;
const char *ec_status_name(ec_status status);
typedef struct { uint16_t taps, cursor; int16_t history[EC_MAX_FIR_TAPS]; } ec_fir_q15_state;
ec_status ec_fir_q15_init(ec_fir_q15_state *state,uint16_t taps);
/* Newest-first coefficients. Q15 nearest rounding, ties away from zero,
 * then saturation. Exact input==output allowed; other overlapping spans fail. */
ec_status ec_fir_q15_process(ec_fir_q15_state *state,const int16_t *coefficients,
    const int16_t *input,int16_t *output,size_t samples,ec_metrics *metrics);
typedef struct { uint16_t taps,cursor,factor,phase;
    int16_t history_i[EC_MAX_FIR_TAPS],history_q[EC_MAX_FIR_TAPS]; } ec_iq_decimator_state;
ec_status ec_iq_decimator_init(ec_iq_decimator_state *state,uint16_t taps,uint16_t factor);
/* Interleaved IQ. Capacity/count are complex pairs. phase persists; emit after
 * each factor inputs beginning at factor-1. No input/output overlap. */
ec_status ec_iq_decimate_q15(ec_iq_decimator_state *state,const int16_t *coefficients,
    const int16_t *iq_input,size_t input_pairs,int16_t *iq_output,
    size_t output_capacity_pairs,size_t *output_pairs,ec_metrics *metrics);
typedef struct { float b0,b1,b2,a1,a2; } ec_biquad_coeff;
typedef struct { float z1,z2; } ec_biquad_state;
/* Denominator 1+a1*z^-1+a2*z^-2; strict Jury stability required.
 * State commits only after whole block remains finite. NONFINITE invalidates
 * the complete output span (possibly partially written); never publish it. */
ec_status ec_biquad_f32_process(const ec_biquad_coeff *coefficients,
    ec_biquad_state *state,size_t stages,const float *input,float *output,
    size_t samples,ec_metrics *metrics);
typedef struct { float a1,a2,gain; } ec_modal_coeff;
typedef struct { float y1,y2; } ec_modal_state;
ec_status ec_modal_coeff_make(ec_modal_coeff *coefficient,float frequency_hz,
    float decay_seconds,float sample_rate_hz,float gain);
ec_status ec_modal_f32_process(const ec_modal_coeff *coefficients,
    ec_modal_state *state,size_t modes,const float *excitation,float *output,
    size_t samples,ec_metrics *metrics);
/* Resident ring primitive; caller splits at wrap, stages old delayed samples
 * and commits ring_update only on success. wet 0..32768; signed Q15 feedback.
 * delayed==ring_update and input==output allowed. */
ec_status ec_delay_q15_chunk(const int16_t *input,const int16_t *delayed,
    int16_t *ring_update,int16_t *output,size_t samples,int16_t feedback,
    uint16_t wet,ec_metrics *metrics);
typedef struct { uint32_t phase,increment; int16_t amplitude; } ec_oscillator;
/* Phase modulo 2^32; increment=Hz*2^32/sample_rate. Fixed-table interpolation. */
ec_status ec_oscillator_bank_q15(ec_oscillator *voices,size_t voice_count,
    int16_t *output,size_t samples,ec_metrics *metrics);
typedef struct { float real,imag; } ec_complex32;
/* In-place radix-2 SRAM transform, 2..1024 points; inverse normalizes by N.
 * Nonfinite output invalidates the complete transformed span. */
ec_status ec_fft_f32(ec_complex32 *data,size_t count,int inverse,ec_metrics *metrics);
/* Add normalized |X|^2/N^2. Entire accumulator checked before mutation. */
ec_status ec_spectrum_accumulate_f32(const ec_complex32 *spectrum,
    float *accumulator,size_t count,ec_metrics *metrics);
/* Caller supplies halos and boundary policy. Source has rows+2 rows with
 * width+2 elements, destination rows*width (strides in elements). Disjoint
 * spans; at most 256 columns and 64 rows. CA treats nonzero as alive.
 * Diffusion signed division truncates toward zero; not mass-exact. */
ec_status ec_ca_step_halo(const uint8_t *source,size_t source_stride,
    uint8_t *output,size_t output_stride,size_t width,size_t rows,ec_metrics *metrics);
ec_status ec_diffusion_u16_halo(const uint16_t *source,size_t source_stride,
    uint16_t *output,size_t output_stride,size_t width,size_t rows,ec_metrics *metrics);
ec_status ec_palette_rgb565(const uint8_t *indices,const uint16_t *palette,
    uint16_t *output,size_t pixels,ec_metrics *metrics);
ec_status ec_composite_rgb565(const uint16_t *foreground,const uint16_t *background,
    const uint8_t *alpha,uint16_t *output,size_t pixels,ec_metrics *metrics);
ec_status ec_procedural_tile_u8(uint8_t *output,size_t width,size_t rows,
    uint32_t origin_x,uint32_t origin_y,uint32_t phase,ec_metrics *metrics);
#ifdef __cplusplus
}
#endif
#endif
