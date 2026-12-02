# Compute, residency and transport cost model

**Disposition: Draft / HOLD. All times below are arithmetic sensitivity examples. No board, PSRAM, S3 or peer-link rate has been measured or qualified.**

The current evidence supports two independently owned resident-state tiles as the first useful machine identity. Keep a capture, delay ring or simulation world beside its complete kernel chain. Let the second RP serve another dataset or client. The model does not establish that an RP executes a kernel faster than an S3, or that two RPs beat a host. It identifies the conditions an implementation must meet to make that claim later.

The most consequential software limitation is the current cellular-world interface: a step consumes a halo-padded input and produces dense output. Repeating a world through the present wire API requires explicit repadding. A resident repeat-step wrapper would remove far more control traffic than a modest peer-clock improvement. It is a proposed improvement, not an implemented feature.

## Reproduce and audit

Run from the repository root:

```sh
python runtime/compute/workloads/cost_model.py --self-test
python runtime/compute/workloads/cost_model.py \
  --output runtime/compute/workloads/evidence/cost-model.json
python runtime/compute/workloads/cost_model.py \
  --parameters /path/to/hypothetical-overrides.json
```

The script uses only the Python standard library. It consumes the checked-in [foundry accounts](../../runtime/compute/workloads/evidence/foundry.json), verifies all ten logical input/output totals, and emits separate data, control, peer, memory, copy, queue and compute components. Unknown parameters, nonfinite rates and impossible queue occupancy are rejected. The generated [model evidence](../../runtime/compute/workloads/evidence/cost-model.json) records the exact script Git blob and SHA-256. Every run first performs **827 arithmetic checks**. These include independently constructing a toroidal repadding plan and comparing every byte against a direct wrapped-grid oracle, testing teardown across all ten profiles, confirming that delay-ring accesses are already included in staged bank movement, and preserving fixed setup/return costs outside pipeline overlap.

The interface assumptions were reviewed against `runtime/compute/src/service.c`, `runtime/compute/include/cm_service.h`, the inherited bank service and the PIO/DMA transport at source revision `f6a86ba6070b74a13deaf4f1ce83435d98ea34f7`. The portable kernel and workload validation is recorded separately in [WORKLOADS.md](WORKLOADS.md) and the foundry qualification evidence. Neither those tests nor this model constitutes physical qualification.

## What the model counts

One algorithmic work unit is one counted scalar operation; a counted multiply-accumulate contributes two units. These are workload accounting units, not machine instructions, cycles, FLOPS or a promise that every operation has equal cost. Effective local and remote work rates are independent input variables. Validation, encoding and dispatch overhead is budgeted separately; compiler effects must ultimately be measured per kernel.

For each logical transfer batch of `b` useful bytes, the existing ESPL path needs `ceil(b / 960)` operations. Each operation clocks a 1,024-byte request slot and a 1,024-byte response slot. Full-duplex transmit and receive share these clocks: they must not be counted twice again. A peer slot adds one ACK clock after its 8,192 payload clocks. Worker slots do not use that extra peer ACK.

Batch boundaries matter. Thirty-two 512-byte audio blocks require 32 WRITE operations, not `ceil(16384 / 960) = 18`. Eight 4,096-byte snapshots require 40 READ operations, not 35. Eight 2,048-byte graphics frames require 24 READ operations, not 18. Combining them changes buffering, latency and the application schedule; it is a different experiment.

The minimum completed compute-job lifecycle is SUBMIT, a terminal POLL and RELEASE: three additional operations. More polling is configurable. Setup includes HELLO, CAPS and object allocation. Optional FREE operations are disabled in the default retained-session case. Retries, resets, loss, failed allocations and cancellation are not silently assigned zero cost; this model describes a successful no-fault schedule. Fault correctness is tested by the separate runtime simulator.

For serial execution:

```text
remote time = wire + turnaround + frame CPU + FIFO wait
            + round-robin interference + bank movement + extra SRAM copies
            + dispatch + polling lag + kernel work / remote effective rate
```

Wire time includes control slots. A configurable extra-copy budget represents additional copies beyond the accounted bank reads/writes. It is not an assertion about a cache, DMA engine or real memory bus. The model deliberately exposes these terms rather than hiding them inside a single effective bandwidth.

The `bank_bytes` figures are logical service/staging counts, not literal physical PSRAM bus traffic. Allocation/lazy-zero and cache/QMI transaction costs have no separate calibrated estimates. The `frame_cpu_us` input remains a hypothetical, unmeasured allowance; CPU work for frame CRC and encoding/decoding has not been separately derived or measured.

## Current service versus portable prototypes

| Workload | Current service support | Model boundary |
|---|---|---|
| FIR and resident delay | Wire-callable kernels with serialized persistent state | Current state reads, 240-sample quanta and per-quantum state/header checkpoints are included |
| CRC and ordinary memory operations | Wire-callable; covered by the integrated resident service | CRC is an integrity witness; it is not used to inflate the ten compute-workload results |
| CA and diffusion | One wire-callable step, halo-padded input, dense output | Current composition includes every repadding COPY; a separate portable retained-loop lower bound is shown |
| FFT | Wire cap 128 complex samples; portable library cap 1,024 | The foundry SDR uses FFT256, so its complete pipeline is a portable prototype |
| Biquad, modal and oscillator banks | Portable kernels | No claim that these extended jobs can currently be submitted through the wire service |
| Procedural fields, palette and compositing | Portable chain | Future workload-envelope and local scheduling assumptions are explicit |
| Dual field partition or SDR pipeline | Host correctness/model evidence | No automatic halo scheduler, peer bulk command or FFT256 wire pipeline is implemented |

The FIR example submits 256 samples per logical job, so the present 240-sample quantum produces two state checkpoints. Its modeled bank movement is 80,704 bytes. The delay example produces 4,098 quanta and 6,392,880 bytes of total staged bank movement, including persistent ring accesses and serialized headers. These are logical budgets; lazy-zero materialization, alignment and cache behavior can change backend transactions. Histories, coefficients while in use and FFT working sets belong in SRAM staging. The locality account reports kernel state-access bytes as a separate, non-additive reference. Ring and world movement already appears in the normal bank budget, while other state may be served from SRAM; no incremental uncached bus cost is inferred without an explicit placement/cache model.

## Why current repeated-world control is expensive

For a toroidal `W × H` grid, a correct bounded repadding plan copies:

- Each of the `H` dense output rows into the padded input interior.
- Two single-pixel edge columns for each row.
- Two complete padded rows from the completed opposite interior rows, which also supplies the corners.

For these widths, each copy fits the 960-byte inherited FR_COPY limit, giving `3H + 2` operations per transition. FR_COPY permits the same object as source and destination; the larger compute CM_COPY service does not, so these operations must not be substituted without checking that distinction.

The 64×64 CA runs 128 steps. Its 127 transitions require **24,638 COPY operations**, or **50,458,624 clocked byte-times**, before other control or output traffic. The 128×128 diffusion case requires 24,318 copies across 63 transitions. The model also includes the current implementation's three full padded row loads for every output row, rather than crediting a row cache it does not have.

A future internal loop could retain the ping-pong world and perform halo maintenance locally. That is the portable lower-bound case. Fixed-zero boundaries would need fewer edge updates but would change the toroidal workload; the model does not quietly change the numerical problem to improve its result.

## Illustrative parameters and results

**Every rate and microsecond value in this section is hypothetical. These are sensitivity inputs, not proposed initial hardware settings or measured device capabilities.** The checked-in example uses worker and peer rates of 5 Mbit/s, local and remote effective work rates of 20 million units/s, a bank-movement rate of 4 MB/s, and an extra-copy rate of 100 MB/s with one extra-copy pass. It budgets 50 μs turnaround per operation, 25 μs frame CPU per slot, and 25 μs dispatch per job. Extra polling, FIFO interference and competing jobs start at zero and have separate sweeps.

**The 5 Mbit/s peer example is outside the current peer diagnostic firmware's selectable range.** The peer-role admission check in [`cm_pio_link_open()`](../../runtime/compute/pico/cm_pio_link.c) accepts requested clocks from **100 kHz through 1 MHz**. The model's 5 Mbit/s serial-peer assumption is an optimistic hypothetical comparison above that software cap, **not a selectable target profile**. The included 1 Mbit/s sensitivity case falls within the software request limit; neither that limit nor any modeled rate constitutes physical qualification.

| Foundry case | Useful-payload units/byte | Clocked-byte units/byte, including control | Illustrative remote seconds | Local compute-only seconds |
|---|---:|---:|---:|---:|
| FIR32 | 16.97 | 1.629 | 0.614 | 0.0279 |
| Independent stereo FIR32, serialized accounting case | 16.97 | 1.639 | 1.220 | 0.0557 |
| Biquad4, portable | 8.98 | 0.862 | 0.597 | 0.0147 |
| Resident 512 KiB delay | 2.50 | 0.250 | 36.588 | 0.2623 |
| CA, current external repadding | 184.89 | 0.133 | 85.859 | 0.3408 |
| Diffusion, current external repadding | 85.33 | 0.166 | 86.898 | 0.4194 |
| Field/palette/composite, portable | 20.22 | 2.892 | 0.253 | 0.0193 |
| Resident SDR, first four-pass group, portable | 53.04 | 24.365 | 7.936 | 2.7918 |
| Oscillator8, portable | 40.76 | 2.466 | 0.492 | 0.0336 |
| Modal8, portable | 23.77 | 1.280 | 0.536 | 0.0197 |

The local reference already has the dataset and pays only the accounted kernel work. This is an intentionally clear offload test. It does not establish that an actual S3 has enough memory for the dataset, that its measured work rate equals the example, or that its other tasks leave that capacity available. Memory capacity, isolation and freeing a client CPU can justify an appliance even where this latency comparison does not.

All first-use cases fail the default example's wire-only acceleration test. This does **not** prove the hardware cannot accelerate these domains. Small job boundaries, the measured future local kernel rate, the service representation and residency all affect that outcome. In particular, the 256-sample audio schedule is an experimental choice, not the largest job the current service can accept. Increasing job size trades latency for lower control cost.

## Break-even tests and residency

Let `W` be counted work, `L` the local effective rate, `R` the remote effective rate and `H` all noncompute remote costs. If `H >= W/L`, no finite kernel speed can win for that schedule. Otherwise the strict acceleration condition is:

```text
R > W / (W/L - H)
```

For an ideal equal two-RP partition, replace the numerator by `W/2`, while retaining all peer and nonparallel costs in `H`. The model separately marks cases where wire time alone already exceeds local time. For a fixed traffic/movement schedule, it also reports the required work per clocked byte at hypothetical kernel-rate factors 2, 4 and 16. Those intensity thresholds do not assume such kernel speedups are achievable.

Residency amortizes initial object setup and reusable uploads, not incoming stream samples. The model reports 1, 2, 4, 16 and 64 full workload groups on the same retained objects. Current field cases include the extra repadding transition at each group boundary. Delay input/output traffic remains 2,098,176 useful bytes per group even after many repeats. With `teardown=true`, each group frees its objects, so retention is disabled: every group pays setup and ingress again and starts a fresh world instead of receiving a continuing-state boundary credit.

For the portable SDR case, each group performs four analysis passes over the same 1 MiB capture. Under the illustrative parameters:

| Four-pass groups on one retained capture | Average client payload per group | Finite remote rate can beat the local reference? | Required kernel-rate factor over local |
|---:|---:|---|---:|
| 1 | 1,052,736 bytes | No; wire alone dominates | — |
| 2 | 528,416 bytes | No; total noncompute cost dominates | — |
| 4 | 266,256 bytes | Conditionally | Greater than 4.393 |
| 16 | 69,636 bytes | Conditionally | Greater than 2.019 |
| 64 | 20,481 bytes | Conditionally | Greater than 1.779 |

The foundry repeats identical analysis passes to prove retention and deterministic reset, not to pretend it has produced four different scientific products. The model's further reuse groups are arithmetic extensions. They motivate later varied filter, trigger or spectrum requests over one retained capture; they are not measured jobs. Other sweeps explicitly change the local rate, wire rate, memory rate, copying and queue interference rather than choosing a favorable device benchmark after the fact.

## Comparing the four machine architectures

| Architecture | Modeled benefit and cost | Engineering decision |
|---|---|---|
| Independent memory/compute tiles | Two distinct datasets can proceed on distinct links and banks. No automatic halving of a single dataset's latency is credited. | Preferred starting architecture; complete chains stay beside their state. |
| Cooperative partition | Ideal balanced compute and per-step bank movement, plus serialized client staging and explicit peer source/destination, halo, placement, synchronization and second-half result traffic. | Preserve as an experiment, not the default world scheduler. |
| Memory-only RP plus compute RP | Every raw input window crosses the peer before the full kernel chain. | Reject as a permanent SDR default under the modeled schedules. |
| Independent heterogeneous accelerators | Separate queues and links can overlap unrelated FIR/delay or field/SDR workloads. | Useful service assignment; resource separation is the benefit to validate. |

The default field-peer scheme reads each boundary locally and sends one peer WRITE per row: eight slots per step for four rows. It does not use the wasteful external READ-plus-WRITE path as the sole basis for rejection. That alternative needs 16 slots. A future two-row bundle in each direction would need four slots, but no such bulk operation is currently implemented. Initial placement and returning the second half of snapshots are charged too.

Using a future resident wrapper, the example CA single-tile lower bound is 0.870 seconds versus 2.937 seconds for a dual partition with ideal balanced compute/local memory and serialized staging. Diffusion is 1.924 versus 2.525 seconds. The dual figures are modeled schedules, not universal latency lower bounds: a future SRAM halo path or more advanced overlap might avoid some staging. Client ingress/egress receives no half-memory credit, and peer placement, halo and return paths pay for source reads and destination writes. Current externally repadded execution is much more expensive.

For SDR, keeping the whole chain local gives 7.936 illustrative seconds. Splitting FIR onto RP-A and FFT/spectrum onto RP-B gives an ideal finite-pipeline bound of 11.071 seconds. A strict memory-only RP-A feeding the entire compute chain on RP-B gives 21.459 seconds. A 1,024-byte decimated FFT window requires two peer operations; a 4,096-byte raw IQ window requires five. The model preserves all 1,024 window boundaries, resulting in 2,056 or 5,129 data operations respectively, including spectrum return and, for the strict split, one initial coefficient transfer. The strict split also allocates its third peer object for those coefficients.

The pipeline uses the finite three-stage bound `fixed + passes × [a + p + b + (windows − 1) × max(a,p,b)]`. A serial bound is also emitted. Only per-window capture reads, window transport, destination bank WRITE+READ and kernel work enter the overlapping stages. Initial/final bank movement, setup/teardown, coefficient forwarding and spectrum return stay fixed. Ordinary destination bank objects are charged: the model does not assume a hidden SRAM bypass. The original spectrum write moves to RP-B, while the original client read remains at RP-A; the peer handoff adds only B-read plus A-write. The strict split similarly relocates the existing coefficient reads to B and adds one A-read/B-write forwarding pair. This overlap assumes independent resources and distinct buffers and does not count transport stages as free. No automatic overlapping SDR implementation is claimed.

## Queues, buffers and later measurements

Two TX/RX buffer pairs per link consume 4,096 bytes of raw SRAM payload storage. Three links consume 12,288 bytes per RP before descriptor metadata, stacks, job states and kernel staging. Only one wire descriptor is active. With both pairs occupied, another descriptor cannot be admitted. This is backpressure, not an unbounded queue.

The four compute tickets and one-ticket-per-owner rule form a separate scheduling constraint. The sensitivity inputs budget preceding wire-descriptor release time and competing round-robin quanta independently. Their bounds require validated future timeout/quantum budgets; they are not measured latency guarantees. Queue occupancy does not create extra physical buffers.

First-article instrumentation should populate the exposed variables: actual slot and turnaround times, per-kernel service/compute time, memory staging bytes/time, copy count, queue occupancy, DMA wait, retries, integrity failures and resets. Before comparing speed, establish correct state retention, cancellation/quarantine and bounded recovery. Then compare identical numerical workloads, memory placement and completion semantics on an S3, one RP and two RPs. The architecture decision should follow those measurements rather than the example rates in this report.
