/* ESPluster graphics lab: opt-in ESP32-S3 PIE candidate, ESP-IDF 5.5.1.
 * No ISR use. Q0-Q2 are caller-saved in the S3 Xtensa ABI. The pinned IDF
 * CP3 handler preserves task state on preemption and pins coprocessor users.
 * Private helpers: all pointers aligned16, count is 16-byte blocks. C wrapper
 * validates bounds/alias rules and handles every tail or unaligned fallback.
 * EE.VLD.128.IP rounds addresses down; the wrapper's gate is mandatory.
 */
    .section .text.gxk_s3_xor_blocks,"ax",@progbits
    .align 4
    .global gxk_s3_xor_blocks
    .type gxk_s3_xor_blocks,@function
gxk_s3_xor_blocks:
    entry a1,32
    beqz a5,.Lxor_done
.Lxor_loop:
    ee.vld.128.ip q0,a2,16
    ee.vld.128.ip q1,a3,16
    ee.xorq q2,q0,q1
    ee.vst.128.ip q2,a4,16
    addi a5,a5,-1
    bnez a5,.Lxor_loop
.Lxor_done:
    retw.n
    .size gxk_s3_xor_blocks,.-gxk_s3_xor_blocks

    .section .text.gxk_s3_copy_blocks,"ax",@progbits
    .align 4
    .global gxk_s3_copy_blocks
    .type gxk_s3_copy_blocks,@function
gxk_s3_copy_blocks:
    entry a1,32
    beqz a4,.Lcopy_done
.Lcopy_loop:
    ee.vld.128.ip q0,a2,16
    ee.vst.128.ip q0,a3,16
    addi a4,a4,-1
    bnez a4,.Lcopy_loop
.Lcopy_done:
    retw.n
    .size gxk_s3_copy_blocks,.-gxk_s3_copy_blocks
