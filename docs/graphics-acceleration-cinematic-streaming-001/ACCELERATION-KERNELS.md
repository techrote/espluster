# Graphics kernels and the dedicated S3 accelerator

**Experimental / Draft / HOLD.** The portable implementation, encoded resident
operations and S3 firmware compile and have host correctness evidence. No new
S3 kernel timing, board stability or physical offload speedup was measured in
this cloud mission. A compiled vector instruction is capability evidence, not
proof that the operation is faster.

## Implemented operations

The allocation-free C API is in
`runtime/graphics/kernels/include/gfx_kernels.h`; its implementation is in
`src/gfx_kernels.c`. All RGB565 arguments, including palettes, are byte strings
in display big-endian order. INDEX8 is exact indexing through 256 two-byte
entries, not RGB332 quantisation. The maximum call is 2 MiB or 1,048,576 pixels;
scaling dimensions are limited to 1024. Actual resident allocations and service
admission impose smaller limits where necessary.

| Operation | Reference and candidate | Exactness and ownership rule |
|---|---|---|
| Copy | `memmove`; optional aligned S3 PIE blocks | Arbitrary overlap has memmove semantics; PIE only for disjoint ranges |
| Palette expansion | Scalar; four-pixel unrolling | Output cannot overlap indices or palette |
| RGB565 byte swap | Scalar; packed `memcpy` 32-bit values | Exact in-place permitted; partial overlap rejected |
| XOR reconstruction | Scalar; packed 32-bit; optional S3 PIE | Output may equal either input; partial overlap rejected |
| RGB565 blend | Per-channel scalar division; exact division-by-255 identity | R5/G6/B5 rounded independently; constant alpha 0–255; exact in-place permitted |
| Indexed composition | Scalar transparent-index selection | Background may equal output; indices/palette may not overlap output |
| Nearest scaling | Integer coordinate sampling | Output cannot overlap source |
| Bilinear scaling | Q16 coordinates and 64-bit weighted native-channel sums | Explicit interpolation; not an exact substitute for nearest scaling |
| Block comparison | Differing-byte count | Read-only inputs |
| Dirty tiles | One-byte tile mask | Exact changed pixels and tile-covered pixels reported separately |
| CRC32 | Bitwise reference; 16-entry nibble lookup | Reflected CRC32; byte-identical reference/candidate result |

Zero-length copy/transform calls permit null pointers. Nonzero buffers must
denote valid caller-owned objects. Range arithmetic is checked before access.
Typed unaligned loads and aliasing casts are avoided: the packed C paths use
`memcpy`, and all tails use byte operations. The low-level API has no hidden
allocator, DMA, transport or cancellation side effect. A caller needing a small
execution quantum must partition work; the resident service does so explicitly.

The host test executes **3,177,714 checks**, including all 64×64×256 native green
channel blend combinations, awkward lengths, misaligned starts, in-place use,
forbidden partial overlap, dirty coverage, scaling and an intentionally
corrupted CRC. This establishes host functional correctness for the tested
contracts. It does not establish S3 SIMD correctness or S3 timing.

## Existing resident-compute integration

The extension reuses `CM_SUBMIT`, `CM_POLL`, `CM_CANCEL`, `CM_RELEASE`, object
handles, epochs, framing and bounded service steps. It does not assign a second
RPC protocol. The existing empty CAPS request still returns the v1 catalogue;
the existing RC02 selector still exposes its original catalogue. Clients must
explicitly negotiate the additional **RG01 selector `0x31304752`**, version 3,
before submitting IDs 14–20. Its advertised catalogue mask is `0x1fffff`.
Admission is fenced by the current client epoch and cleared on bank reset.

| ID | Resident operation | Request contract | Completion result |
|---:|---|---|---|
| 14 | Palette expansion | `source` INDEX8, `auxiliary` 512-byte palette, `destination` RGB565_BE, `count` pixels | Output CRC32 |
| 15 | Byte-order conversion | Source and destination 2×`count` bytes | Output CRC32 |
| 16 | XOR reconstruction | Source and auxiliary `count` bytes; destination same extent | Output CRC32 |
| 17 | RGB565 blend | Source/auxiliary/destination 2×`count`; `param0` alpha 0–255 | Output CRC32 |
| 18 | Nearest scaling | `param0` packed source width/height, `param1` packed destination width/height, `count` output pixels | Output CRC32 |
| 19 | Block comparison | Source and auxiliary `count` bytes; no destination | Differing-byte count |
| 20 | Immutable publish | Whole source, offset zero, count equals requested allocation, `param0` expected CRC32 | Verified CRC32 and sealed object |

Packed dimensions use width in the low 16 bits and height in the high 16 bits.
Resident nearest scaling admits source width at most 512 because it stages one
source row; other edges are at most 1024. Work is limited to 240 output pixels or
512 bytes per service step. These bounds preserve polling, cancellation and
deadline checks between work quanta. One quantum is not a measured microsecond
deadline, especially when memory stalls.

Destination admission calls `fr_bank_local_writable` before execution. Sealed
or DMA-borrowed destinations fail admission without dropping an existing output.
Publish verifies the whole object incrementally, then seals only after exact
CRC agreement. The service's active-job guards exclude overlapping writers;
the higher-level resident frame store adds coverage, publication and sequence
ownership. Failed/cancelled provisional destinations remain unpublished and
follow inherited service retirement rules. A CRC failure does not publish a
partially checked object.

`runtime/compute/tests/test_graphics_service.c` passes **602 encoded-RPC host
checks**. These include old/new capability negotiation, exact independent
outputs for all seven operations, bounds, a lost-reply replay, cancellation,
corrupt publication, sealed destination rejection and epoch renewal. This is
more than a direct function-call test: requests and replies traverse the actual
1024-byte ESPL codec and existing compute service.

## Isolated S3 PIE candidate

The ordinary build uses portable C. `sdkconfig.pie` enables
`CONFIG_GFX_ENABLE_S3_PIE` only in the dedicated S3 accelerator project. The
private `gfx_kernels_s3.S` functions implement aligned 16-byte XOR and copy with
`EE.VLD.128.IP`, `EE.XORQ` and `EE.VST.128.IP`. C validates all ranges and alias
rules first. All participating addresses must be 16-byte aligned; otherwise the
portable implementation runs. Complete blocks use assembly and any byte tail
uses scalar code. Copy with overlapping source/destination always retains the
portable memmove path.

The alignment gate is mandatory because the S3 vector load's address semantics
discard low address bits. Instruction semantics are from the official
[ESP32-S3 Technical Reference Manual](https://documentation.espressif.com/esp32-s3_technical_reference_manual_en.pdf),
PIE instruction descriptions. No host SIMD code is substituted as S3 evidence.

The ABI and preemption review is pinned to **ESP-IDF v5.5.1,
`fcae32885b0296b32044cb99ecbdc50d98dddb83`**:

- `components/xtensa/esp32s3/include/xtensa/config/tie-asm.h` identifies CP3
  custom state as caller-saved and its `xchal_cp3_store`/`load` macros include
  Q0–Q7. These helpers therefore may clobber Q0–Q2 across a C call.
- `components/xtensa/xtensa_vectors.S` dispatches coprocessor-disabled exceptions
  by coprocessor index, saves the old owner's full state and restores the new
  owner's state through those macros.
- `components/freertos/FreeRTOS-Kernel/portable/xtensa/portasm.S`,
  `_frxt_coproc_exc_hook`, pins a coprocessor-using task to its current core;
  `_frxt_task_coproc_state` supplies its save area only in task context.

The project invokes the kernels only from the foreground application task.
**This opt-in profile is forbidden in interrupt handlers.** It does not install
an ISR using Q registers, change CPENABLE, bypass SDK context management or
manually migrate its task. Porting to another SDK/RTOS requires repeating this
ABI/context review. Physical preemption and endurance testing still remain a
qualification gate; source review is not a physical stability measurement.

The S3 preflight built both profiles successfully. At that preflight source
state, the ordinary application binary was `0x3a650` bytes and the opt-in PIE
application `0x3a6f0` bytes. Final source-matched build receipts are authoritative
over these preliminary sizes. `runtime/graphics/kernels/inspect_target.py`
checks actual linked ELF disassembly and records ELF SHA256. It confirmed both
PIE helpers' instructions and calls from the public wrappers. It explicitly
records `physically_executed=false` and `speedup_demonstrated=false`.

The delivered source61a714 ELFs were rechecked independently. The portable ELF
SHA-256 is `0a6e59f2522e62de1064c945805645b3c4c649e59821dd629530a1b7fea2af3f`;
the PIE ELF is `0c85e70a5fe39f07c3dfe61d26a02ac7e5eb827269ced96bbb9bdff7657ad112`.
The portable image has no PIE symbols, while the optional image has both helpers,
their expected vector instructions and public-wrapper calls. Exact disassembly
and commands are retained in `evidence/final-ci/instructions-s3-accelerator*/`.
Use `xtensa-esp32s3-elf-objdump`, the chip-specific frontend: the generic Xtensa
frontend can render the extension bytes as `excw`. That initial tool-selection
failure is retained separately and required no firmware change.

Before either `BENCHG` or `ARMG`, firmware runs **1,024 bounded self-test cases**
covering aligned/unaligned source and destination, lengths 0–129 around vector
boundaries, canaries, exact in-place XOR and overlapping copy. These are
implemented target tests, **not yet executed board observations**. The benchmark
allocates aligned storage, alternates candidate/control order, checks exactness
outside timing, and emits every raw sample. Its copy control is the SDK/compiler
`memcpy`, not an artificially slowed byte loop.

## Standalone accelerator and finite transport

See `runtime/graphics/targets/s3-accelerator/README.md` for build-only commands
and the owner-authorised future console workflow. It needs no display. The
default profile is conditional UART0, CPU 240 MHz, DIO flash 40 MHz/4 MiB, no
PSRAM bank, and a 64 KiB resident bank. Board identity and UART connector/pins
must be confirmed; this is not an admission of every SuperMini variant.

The separately compiled `s3-accelerator-quad40` candidate selects 40 MHz quad
PSRAM and a 1 MiB resident bank, using the memory lab's allocator reserve
settings. Identified FH4R2 Matrix / RH2 GEEK populations are the conditional
hardware targets. This capacity admits a complete native INDEX8 input, palette
and RGB565 output together. Its preflight application was `0x3b5f0` bytes.
Allocation admission, actual available memory, UART connector and physical
integrity remain board-specific gates. `GFX_ACCEL_PROFILE`, bank memory mode,
allocatable PSRAM total/free space and requested PSRAM clock are reported by
firmware; requested clocks are not observed physical clocks.

UART0 at 115200 is a diagnostic/control baseline. Bulk work uses the **same
1024-byte ESPL slot**, not a new stream envelope. The explicit arm command
requires a session token, owner/bank identities, fresh externally allocated
nonzero client/bank epochs and a finite 1–600 second run. At most one arm attempt
that starts allocation is allowed per boot. Epoch persistence is still the
external authority's responsibility. An ordinary stop does not reset handle
generations and permit an in-place rearm.

The pinned public `uart_tx_chars()` implementation takes its TX mutex with
`portMAX_DELAY`; it is not used here. The small shared
`targets/common/gfx_uart_console.h` adapter uses the already configured UART's
FIFO through pinned HAL/LL functions, a single foreground owner and finite
64-bit deadlines. It installs no UART driver, changes no pins and does no VFS
or stdio transmit after startup. TX copies into FIFO; it never DMA-borrows a
resident buffer. Partial-slot and TX failures terminate/recover within explicit
bounds. Lost benchmark telemetry aborts the run as inconclusive rather than
emitting a misleading successful aggregate.

## Measured host offload crossover

`kernels/benchmark.c` and `tools/crossover_bench.py` execute an actual local C
control and the real encoded native C worker. Both executables were built with
the same GCC 14.2 `-O2` settings; the earlier Debug test executable was excluded
from this performance comparison. The build receipt captures compiler commands,
source hashes and both executable hashes. The timing run covers palette
expansion, copy and XOR at 7, 239, 320, 4,097 and 76,800 pixels, three repetitions,
alternating candidate/control order, eight local warm-up calls and one recorded
warm-up for each remote mode. All **225 measured samples and 45 remote warm-ups**
are retained in `build/crossover-host/results.json` and `raw-samples.csv`.

Local timings exclude process startup and measure warmed C calls in a batch.
The additional local kernel-plus-CRC control uses the same bitwise CRC algorithm
as the resident service; otherwise CRC overhead would make the comparison
misleading. Remote checksum mode includes command submission, bounded polling,
job release and checked output CRC. Legacy CM_COPY requires an additional
existing CM_CRC job, recorded explicitly. Fresh-transfer mode also includes
allocation, input upload/publication, output publication/readback and freeing.
Resident setup and final publication are separate recorded costs; the output
remains mutable throughout the repeated transformations and is sealed only at
the end. Byte equality checks outside timing still gate every readback.

The native-sized 320×240 operation medians were:

| Host operation | Local C kernel | Local kernel + matching CRC | Fresh transfer pipeline | Resident checksum only | Resident plus readback |
|---|---:|---:|---:|---:|---:|
| Palette expansion | 0.0384 ms | 1.4767 ms | 22.7449 ms | 3.7104 ms | 11.2243 ms |
| Copy | 0.00267 ms | 1.4991 ms | 26.4528 ms | 3.7287 ms | 11.0997 ms |
| XOR | 0.0161 ms | 1.4684 ms | 44.6835 ms | 4.2163 ms | 13.1237 ms |

**No measured host offload case beat the matched local kernel-plus-CRC control.**
Keeping inputs resident and returning only a checksum improved this host
pipeline by approximately 6.13× for palette expansion, 7.09× for copy and 10.60×
for XOR compared with the fresh-transfer pipeline. Returning the whole output
again consumed much of that advantage. These ratios compare complete defined
pipelines, including different allocation/publication costs, rather than
isolating only the link.

Resident operation is not free of protocol traffic: the native worker advances
four service quanta between requests. Native palette/copy/XOR checksum cases
therefore used 82/84/77 round trips and 167,936/172,032/157,696 bytes of bidirectional
fixed-slot traffic even though no frame payload was returned. Fresh cases used
449/562/794 round trips and 919,552/1,150,976/1,626,112 wire bytes. Polling and fixed
slot size are significant design variables. The physical S3 foreground loop
progresses independently while waiting on UART, so these host polling counts
must not be substituted for physical transport observations.

All reported samples passed the independently generated output reference and
no retry occurred. The median separately measured worker startup/handshake was
1.226 ms. Minimum/maximum and every raw run are retained; three repetitions and
batched local averages are not a characterisation of per-call p99 latency.
The host's warmed cache, ordinary memory and Python pipe coordinator differ
from S3/PSRAM/SPI. **These are host crossover observations, not predicted target
FPS or a physical decision to retain/discard S3 acceleration.** The bitwise
integrity pass dominating cheap local transforms is a concrete reason to
measure checksum strategy separately in later target optimisation.

A second retained 225-sample cohort, `build/crossover-host-confirm`, followed a
failure-cleanup change outside the measured path. It again showed no host
crossover: native palette/copy/XOR resident-checksum medians were
3.761/3.813/3.966 ms, versus local-plus-CRC 1.873/1.453/1.450 ms. Both cohorts,
including their variation and all raw samples, are retained. Each evidence
folder has verified source snapshots matching its recorded generator hashes;
the first cohort is not relabelled as having executed a later script revision.

Reproduce with independently built matched-optimisation executables:

```sh
python runtime/graphics/tools/crossover_bench.py \
  --worker build/crossover-bin/graphics_native_worker \
  --local build/crossover-bin/graphics_kernel_benchmark \
  --build-receipt build/crossover-bin/build-receipt.json \
  --out build/crossover-host --runs 3
```

`graphics_kernel_benchmark` is also a CMake target. A fresh common Release
configuration builds both executables with matching flags. Windows uses
QueryPerformanceCounter for the C timer and binary stdin/stdout for worker
slots. The Python tool opens no serial port and retains finite argument,
request, process and repetition bounds.

## Decisions and remaining qualification

Palette reuse, resident XOR reconstruction, repeated blends/scales and local
checksums are plausible accelerator uses because input data or output can stay
resident. Byte swapping or copying a frame after sending it out and receiving
it back is unlikely to justify a slow interconnect. The actual decision depends
on measured command, transfer, execution and synchronisation times; use the
separate crossover report and raw samples, not host ratios.

No operation has yet demonstrated a dedicated-S3 **physical end-to-end speedup**
in this mission. This is the principal negative qualification result. The lab
now supplies correct scalar controls, packed candidates, an actual compiled
S3 ISA candidate, bounded firmware and the encoded service needed to measure
that question. Dual-core graphics splitting, DMA-assisted movement, IRAM
placement, SIMD palette gather and accelerated bilinear scaling remain future
experiments, not advertised implementations.
