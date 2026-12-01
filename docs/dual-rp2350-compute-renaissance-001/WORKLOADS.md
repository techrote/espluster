# Compute workload foundry and machine-selection evidence

**Draft/HOLD.** Cloud software evidence and transparent modelling. No physical RP2350, PSRAM, S3, electrical, signal-integrity, sustained-speed, power or acoustic qualification.

## Recommendation

Build **two independent resident-state compute tiles** as the default. Each RP owns its PSRAM, objects, epochs, clients and bounded jobs. Put complete dataset-to-result chains beside their owning memory. Use the peer for coordination, coarse transfers and experiments whose full cost model clears the transfer threshold.

The strongest initial identities are **stateful memory appliance** and **simulation/analysis tile**. Dual independent accelerators are a useful mode. Fine-grained cooperative simulation and a permanent memory-versus-compute split are experiments, not the baseline.

Portable kernels, ten deterministic workloads, independent oracles, exact payload accounts and a separate transport model make this conclusion testable. They do not establish that an RP executes a kernel faster than an S3 or host.

## Implementation and numerical contract

- [audio.c](../../runtime/compute/kernels/audio.c): Q15 FIR/direct convolution, IQ FIR/decimation, biquad cascades, modal resonators, resident delay chunks and fixed-table oscillators.
- [fft.c](../../runtime/compute/kernels/fft.c): bounded radix-2 complex FFT/inverse and spectral accumulation.
- [fields.c](../../runtime/compute/kernels/fields.c): Life B3/S23, uint16 diffusion, procedural fields, RGB565 palette mapping and alpha compositing.
- [Public ABI](../../runtime/compute/kernels/espl_kernels.h): bounds, alias rules, state, statuses and counters.

There is no allocator, remote pointer, interpreter, dynamic code loading or threading. The bank service resolves authorized handles and stages bounded spans; owner/epoch/generation checks remain separate. Compiling the catalogue does not expose every primitive through the wire dispatcher: inspect the integration capability list.

FIR/IQ histories are small SRAM state. Delay receives old-ring samples and emits updated-ring/output chunks; the owner splits at wrap and commits successful results. This supports callback-backed PSRAM without a mapped pointer. Field kernels receive explicit halos and never reach another RP's bank.

Q15 rounds nearest, ties away from zero, then saturates. Diffusion truncates signed division toward zero; it preserves uniform fields/range bounds but is **not mass-exact after quantization**. Float filters validate stable denominators and commit state only after a finite whole block. Failed output spans, including partially written FFT spans, must be discarded. **Do not use fast-math.**

Bounds: 1,024 audio samples/call, 64 FIR taps, eight biquads/modal resonators, 16 oscillators, 1,024 FFT points, 256 field columns and 64 rows/slice. Services choose smaller quanta for 960-byte bank operations. Object locks, cancellation and scheduling belong to the service; no hard real-time deadline is asserted.

## Executed accounts

The [runner](../../runtime/compute/workloads/foundry.c) emits [retained JSON](../../runtime/compute/workloads/evidence/foundry.json). S3 figures below are **payload only**, excluding framing, control, retries and READY turnaround. Peer figures model the indicated architecture, not observed transfers. Resident bytes exclude hot state and firmware overhead.

Operation units equal 2*macs + scalar_ops. They exclude validation/CRC, are not target instructions/cycles, and are not interchangeable rates across integer, floating and memory kernels.

| Workload | Resident bytes | S3 input / output bytes | Peer payload bytes | Operation units | Units / S3 byte |
|---|---:|---:|---:|---:|---:|
| fir32_stream | 0 | 16,448 / 16,384 | 0 | 557,056 | 16.97 |
| fir32_stereo_independent | 0 | 32,896 / 32,768 | 0 | 1,114,112 | 16.97 |
| biquad_bank4 | 0 | 16,464 / 16,384 | 0 | 294,912 | 8.98 |
| delay_resident_512k | 524,288 | 1,049,088 / 1,049,088 | 0 | 5,245,440 | 2.50 |
| ca_resident_64x64 | 8,192 | 4,096 / 32,768 | 32,768 | 6,815,744 | 184.89 |
| diffusion_resident_128x128 | 65,536 | 32,768 / 65,536 | 65,536 | 8,388,608 | 85.33 |
| field_palette_composite | 2,560 | 2,656 / 16,384 | 0 | 385,024 | 20.22 |
| sdr_spool_decimate_spectrum | 1,048,576 | 1,048,640 / 4,096 | 1,048,576 | 55,836,672 | 53.04 |
| oscillator_bank8 | 0 | 96 / 16,384 | 0 | 671,744 | 40.76 |
| modal_bank8 | 0 | 160 / 16,384 | 0 | 393,216 | 23.77 |

The [independent checker](../../runtime/compute/workloads/check_foundry.py) verifies accounts and digests. SRAM fields are budgeting aids: stereo FIR sums both channel contexts, halo scratch is per half-tile, and SDR lists a whole local chain. They omit transport pools, bank metadata, stacks and linked code/constants. Use linker/live-stack evidence for target admission.


## Workload findings

### DSP and synthesis

FIR processes 8,192 samples/channel with 32 taps in 256-sample blocks. Reversing dual-channel service order gives identical output and needs no peer traffic. Its roughly 17 arithmetic units per S3 payload byte establishes service semantics, not a strong acceleration case.

Four biquads have still less arithmetic per byte. Oscillator/modal banks need small control inputs but return audio streams. Their plausible role is an independently scheduled instrument or freeing client CPU capacity; physical deadlines and listening are unqualified.

The 512 KiB delay processes 524,544 samples across two full wraps. Persistence avoids transferring its whole state per call. Tiny per-sample work makes this a **memory-capacity service**; a client with suitable local RAM may be preferable. The extravagant stateless whole-ring comparison explains persistence, not a realistic baseline or speedup.

### Graphics and simulation

CA evolves a 64 by 64 toroidal world for 128 ticks and returns eight snapshots. Host halves exactly match monolithic state. Diffusion evolves a 128 by 128 uint16 field for 64 steps and returns twice; every result also matches a separate scalar recurrence.

Many local steps between observations reduce S3 movement. That establishes retained-state value, **not** the value of splitting every step: the split adds peer transactions absent from whole-world-local execution.

Eight 32 by 32 procedural/palette/composite frames deliberately expose a weak offload case. Cheap generation and palette lookup can spend their budget moving RGB565 pixels. A larger retained scene or shared composition service might justify them; standalone palette mapping is not an acceleration target.

### SDR analysis

A 1 MiB synthetic IQ spool remains resident for four analyses. Each uses 32-tap FIR, decimation by four, 256-point FFTs and 256-frame spectral accumulation, returning only 1 KiB of spectrum/pass. No radio/ADC or SDR8266 dependency is involved.

Direct double DFT predicts peak bin 8 and mean peak power about 0.300016265; C gives about 0.300016463 within tolerance. Four identical passes intentionally prove retention/reset semantics, not four distinct scientific products. Different bounded analyses can later reuse the object.

One subsequent pass has 13,959,168 operation units for 1,024 returned bytes before command/memory costs. This is a stronger locality opportunity than short streamed filters. Keep the entire chain **on one RP** initially: splitting FIR and FFT moves 256 KiB of IQ/pass, or 1 MiB over the witness. Split only if measured overlap exceeds that transfer/synchronization cost.

## Four architectures

| Architecture | Evidence or serious model | Decision |
|---|---|---|
| Independent memory tiles | Separate datasets, channel-order equivalence, owned bank objects | Default; ordinary local service needs no peer |
| Cooperative dual-RP | CA/diffusion half-world equivalence and toroidal halo accounts | Numerically valid; current fixed slots make cheap fine-grained exchange unattractive |
| Memory plus compute split | SDR intermediate payload and whole-local-chain comparison | Defer permanent asymmetry; moving hot data can cost more than keeping the full chain local |
| Dual independent accelerators | Independent channels, or analysis plus world/instrument | Useful without a distributed scheduler |

The peer remains message passing. One RP's object is not an address in the other. Reset invalidates its epoch; coupled jobs discard stale halos and restart/fail visibly. Independent jobs should survive peer absence. No cross-bank coherence or collective atomic update is claimed.

## Fixed slots change the answer

The inherited contract has 1,024-byte slots and 960-byte maximum operation payload. Ordinary request+reply needs **2,048 byte-times**, even for a 64-byte row. The peer implementation adds READY turnaround and one ACK rising edge after 8,192 payload clocks; pure slot time is only a lower bound.

Two horizontal halves of a toroidal world each send both border rows:

- CA useful peer payload is four times 64 = **256 bytes/tick**.
- Naive source READ plus destination WRITE costs four slots/row: **16 slots = 16,384 byte-times/tick**.
- A future explicit halo operation could bundle both rows/direction. Two operations would still need **four slots = 4,096 byte-times/tick**. This is not an implemented bulk/window scheme.

Illustrative arithmetic, excluding turnaround/processing:

| Assumed clock | Naive 16-slot exchange | Hypothetical four-slot exchange |
|---|---:|---:|
| 1 MHz | 131.072 ms | 32.768 ms |
| 5 MHz | 26.2144 ms | 6.5536 ms |

These are **not qualified clocks or measured times**. Payload-only ratios hide this cost. Do not widen Rev-A's peer to rescue an unproven cheap halo workload. First compare whole-world-local execution, coarse work quanta, infrequent exchange, correctly widened multi-step halos and a measured bounded protocol. A memory/compute split also owes every intermediate transfer and duplicated staging cost.


## Break-even model

Let useful work be O, effective target/client rates C_RP/C_S3, framed wire byte-times F, line byte-time rate R, queue time Tq and bank/staging cost Tm.

- T_remote = F/R + Tq + Tm + O/C_RP
- T_local = O/C_S3

If C_RP <= C_S3, positive transfer costs cannot yield a pure compute-latency win. Capacity, independent service/fault domains, proximity to capture or freeing client CPU may still justify the board, but must be named separately.

If C_RP > C_S3, the minimum work is:

**O > (F/R + Tq + Tm) / (1/C_S3 - 1/C_RP)**

Use rates for the actual kernel and memory placement. Validation, CRC, callbacks, cancellation polling, DMA wait and caches belong in measured cost. A floating butterfly and integer field update do not share generic MIPS.

Resident reuse amortizes upload/pass to dataset_bytes/passes. For cooperative halves, compare O/(2*C_RP)+T_peer+T_sync with O/C_RP. Saved compute must exceed every peer/synchronization cost.

## Evidence and recovery

The first workspace passed 40,369 C assertions, the foundry, its independent oracle and ASan/UBSan, then disconnected before publication. Code was reconstructed from retained tool context into new GitHub blobs. Old execution is not silently assigned to a new source revision.

Fresh recovered-source checks again passed strict GCC C11 with -Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow, all **40,369 assertions**, seven exact integer output/state CRCs, three float references and ten workload accounts. Recovered tests and foundry also passed ASan/UBSan. LeakSanitizer was disabled after the runtime reported ptrace incompatibility; the kernel library allocates no heap.

The [qualification record](../../runtime/compute/workloads/evidence/qualification.json) binds observations to recovered source blobs. Later integration-head CI, target compilation and physical acceptance remain separate evidence.

Tests include direct noncircular convolution, arbitrary streaming splits, capacity rejection without state change, saturation, nonfinite/stability rejection, ring wrapping, oscillator phase wrap, double DFT/inverse, graphics endpoints, glider evolution, dual partitions, field bounds and uniform invariance. Python uses moving sums and direct DFT rather than duplicating the C algorithms. See [replay commands](../../runtime/compute/workloads/README.md). Never replace a failed oracle by accepting a new checksum.

## First-article implications

Retain independent memory domains, recovery/debug access and primary client ports. These workloads do not justify coherent-memory hardware or a wider peer yet.

After electrical and memory-integrity admission:

1. Run small known FIR/CA objects on one bank; compare exact output and state.
2. Span bank chunks/boundaries; verify owner/generation checks, staging and publication.
3. Increase delay/capture sizes only within admitted memory and deadlines.
4. Cancel/reset/timeout one job while another client retains an unrelated object; verify epoch rejection and isolation.
5. Run independent datasets on both RPs before any coupled peer workload.
6. Compare monolithic versus split CA/SDR with identical numerical results and full wire/queue/compute logs.

Two RPs offer separately owned memory/service domains and potential concurrent service capacity. Advantage over one S3 depends on its actual memory/CPU budget. The host comparison is embedded deployment/locality, not demonstrated arithmetic superiority. **Start with a dual resident-state appliance; measured end-to-end evidence must earn the word accelerator.**
