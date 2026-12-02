# Deterministic compute workload replay

Draft/HOLD. Host software evidence, not physical performance.

From repository root:

~~~sh
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow \
  -Iruntime/compute/kernels runtime/compute/tests/test_kernels.c \
  runtime/compute/kernels/audio.c runtime/compute/kernels/fields.c \
  runtime/compute/kernels/fft.c -lm -o /tmp/espl_kernel_tests
/tmp/espl_kernel_tests
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow \
  -Iruntime/compute/kernels runtime/compute/workloads/foundry.c \
  runtime/compute/kernels/audio.c runtime/compute/kernels/fields.c \
  runtime/compute/kernels/fft.c -lm -o /tmp/espl_foundry
/tmp/espl_foundry > /tmp/espl_foundry.json
python runtime/compute/workloads/check_foundry.py --report /tmp/espl_foundry.json
~~~

The checker can instead take the executable directly. For ASan/UBSan use -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer and the same oracle. Do not use fast-math. Local LeakSanitizer was disabled after a ptrace incompatibility; ordinary CI should retain available leak checking.

## JSON contract

Schema espl.compute.foundry.v1; hardware_measured=false; physical_seconds and target_cycles=null. Ten unique workload names are required.

| Fields | Meaning |
|---|---|
| jobs, kernel_calls | Logical batches/calls, not wire transactions |
| resident_bytes | Dataset allocation excluding hot state and firmware overhead |
| sram_state_bytes, sram_scratch_bytes | Budget aids: stereo sums channels; halo scratch is per half; SDR lists a whole local chain |
| logical_s3_input_bytes, logical_s3_output_bytes | Payload only; separately model 1024-byte slots, 960-byte operations, control/READY/ACK/retries |
| logical_peer_payload_bytes | Indicated architecture's model, not physical transfers |
| stateless_state_transfer_bytes | Explanatory whole-state movement: ring/world roundtrips, SDR repeated reloads; not speedup |
| macs, scalar_ops | Algorithmic units=2*macs+scalar_ops; validation/CRC/instruction costs excluded |
| logical_kernel_input_bytes, logical_kernel_output_bytes, logical_kernel_state_reads, logical_kernel_state_writes | Sample accesses, not QMI/cache/DMA traffic |
| result_crc32_le, state_crc32_le | Little-endian integer digests; numeric marks exact integer vs float tolerance |
| host_checks_passed, details | Host checks and deterministic parameters |

SDR result CRC is inapplicable. Float-derived PCM CRCs are informative, not cross-platform acceptance criteria. See the [report](../../../docs/dual-rp2350-compute-renaissance-001/WORKLOADS.md).

The library has no allocation/hardware access. The foundry's host arrays represent retained datasets; it is not an RP entry point. Target services link the same kernels with bounded object access.
