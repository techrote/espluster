# Dual-bank memory architecture and native-QMI candidate

## Architectural decision

Use two independently owned resident-state banks, one per RP2350A. Each PSRAM
belongs exclusively to its local RP. SRAM holds protocol metadata, replay
records, queues, coefficients, working rows/blocks and bounded counters. PSRAM
holds datasets reused across calls: simulation fields, delay/history, finite
captures and larger state arrays. Peer cooperation is explicit message passing.

A reference identifies bank/epoch, client/epoch and object id/generation.
Neither S3 nor the other RP obtains a remote pointer. Cross-bank movement stages
declared spans in owned SRAM; no cache coherence or cross-bank atomic heap is
implied. The code extends the existing PR #11/#15 allocator and replay system.

## Implemented interfaces

| Interface | Behaviour |
|---|---|
| fr_bank_init | Existing ordinary-RAM contract, never an MMIO pointer |
| fr_bank_init_backend | Synchronous bounded storage callbacks under the same allocator |
| fr_bank_local_info/read/write | Owner/bank-epoch/generation/bounds checked kernel bridge, max960 bytes |
| fr_bank_local_drop | Dispose an owned provisional handle, including during quarantine, without touching storage |
| fr_bank_quarantine/recover | Local failure latch; explicit drained/admitted recovery under higher bank epoch |
| fr_bank_set_extension | One sequence/replay domain for bounded compute calls plus admission locks |
| cm_psram guard | Explicit arm, ID check, two-pattern/scattered integrity test, verified-prefix capacity |
| CS0 target | SRAM/SWD safe default; separate experimental direct-QMI profile |

Callbacks must not re-enter the bank. Data is split at256-byte page boundaries.
Uninitialized pages read as zero without touching storage; first write zeroes
the page before applying data. Reallocation clears initialized metadata so
previous-owner content is not returned. Bytes may remain physically present
until overwritten; logical isolation is not secure physical erasure.

Local kernels consume no wire sequence numbers. The service owner serializes
them with wire operations and uses admission locks during active jobs. The
kernel bridge bypasses those locks deliberately but keeps ownership checks.
It is not a multicore lock or a DMA-coherence mechanism.

## Quarantine and compatibility

Storage failure may follow a partial physical write, so rollback is not assumed.
FR_IO_ERROR=7 quarantines the local bank. Wire STATUS reports that error instead
of normal healthy statistics. HELLO remains available for identity/configured
capacity, which does not authorize use of a failed bank. Old clients reject the
new status and keep a pending request; upgraded clients recognize it.

Registered compute management remains callable during quarantine for CAPS,
poll/cancel and ticket retirement. Submission validates spans through the
checked local bridge and fails while storage is unhealthy. Failed-job output
and touched mutable-state handles are dropped; immutable inputs are preserved
unless the entire bank is failed.

Failure replies use the exact-last-request replay cache. Repetition does not
re-execute a write or kernel. fr_bank_reset preserves the I/O failure latch.
fr_bank_recover requires a strictly greater epoch and explicit drained/admitted
assertions before clearing it. Those flags represent supervisor obligations;
they do not inspect DMA or prove a rail electrically valid. Re-establish a
stopped/failed PSRAM guard independently. I/O failure history survives recovery.

Persistent epoch authority remains external. A reset loses that RP's resident
state logically; the other bank remains independent. Cooperative work recovers
from explicit checkpoints, not transparent failover.

## Machine hypotheses

Independent tiles are the baseline: each RP owns two S3 ports and resident jobs,
and local service remains possible without a peer. Independent accelerators are
a useful operating mode: one bank can maintain graphics/simulation state while
the other owns a DSP history or finite IQ spool. Separate local buses reduce
contention without proving RP speed superiority over S3 or host computation.

A cooperative simulation should use static strips with small halo exchanges.
Keep ping-pong worlds local, identify boundary messages by epoch/generation/step,
and commit a logical next generation only after both halos and jobs succeed.
No cross-bank atomic commit is present in the primitive API.

A memory/compute split is a comparison, not the default: repeatedly fetching
most of a remote working set pays peer transport/staging while leaving the
compute RP's own memory interface underused. A strongly reducing pipeline or
a capture task with different timing constraints can justify asymmetry.

For fields, stage three input rows and one output row in SRAM. For DSP, retain
long history in PSRAM but keep coefficients/active blocks hot in SRAM. For SDR,
bound finite captures and segment identities; process locally and return small
summaries when suitable. Continuous raw streaming remains a wire-budget problem.

## Native QMI and first-article boundary

The frozen Rev-A contract is direct CS0 PSRAM with continuous nominal1.8V shared
QSPI_IOVDD/PSRAM and SRAM/SWD boot. PR #10 contributes reset/ID/quad-data ideas,
but its MT-A0 switch/NAND and GPIO2/3 assumptions must not be copied blindly.
Current upstream hardware_psram targets CS1 and may probe GPIOs; the pinned
SDK a1438dff1d38bd9c65dbd693f0e5db4b9ae91779 is used without auto-detection.

The target starts with QMI pads isolated/output-disabled; experimental explicit
arm configures1.8V pad mode, drains QMI, issues serial reset/ID and establishes
quad address/data access via the uncached/untranslated secure alias. The guard
returns only the prefix successfully checked, never the nominal entire part.

Requested mapped rates5..25MHz with system configuration120..150MHz are candidate
register plans, not accepted frequencies. Direct ID retains an at-most25MHz
nominal divisor to avoid making long serial CE assertions arbitrarily slow.
The diagnostic byte path disables burst merging and has large command overhead:
it must not substantiate accelerator throughput. Word/block/DMA optimizations
belong after integrity and actual timing qualification.

Portable tests exercise refusal, identity errors, alias/corruption, partial
writes, owner/epoch/generation denial, lazy zero, randomized operations, replay,
independent-bank containment, recovery and extension lifecycle. Adversarial
service tests cover state/output invalidation, cancellation, nonfinite FFT input
and maximum field width. The original fabric tests remain in the regression set.

Use the target README for exact SWD mailbox commands, coherent snapshots and
separate controlled frequency sessions. P0/P1 precede a4KiB prefix and then full
8MiB, one chip at a time. Retain negative points. No OTP, automatic frequency
escalation, autonomous boot or physical pass is provided.

## Native schematic findings at intake

Native KiCad9 parsed/exported the original #16 sources and reported16 errors
and58 warnings. Exported components duplicated both tiles' U1..U5/C/R/L/Y
references. Both tile files copied identical UUIDs and stale memtile-carrier
instance paths, and cached RP pin names were mutated to M0/M1 SWCLK/RUN names.

More fundamentally, debug-recovery contained an early-closed schematic root:
following placed symbols/wires were separate top-level S-expressions and were
ignored by native export. Balanced parentheses alone did not detect this.
Several other hand-authored sheets require the same structural check.

The tile sheets still contained the MT-A0 bus switch/NAND although A-MEM prose
declared direct QMI. This is a material pre-fabrication contradiction. The
principal authorized convergence to the frozen static A-MEM topology, preserving
power/core/debug and documenting actual parts/connectivity changes. The subsequent source correction removes those inherited parts and gives each
tile unique references/UUIDs, direct QMI, the continuously powered shared rail,
explicit unused-pin markers and correct SWD connections. Native KiCad9 export
and check_amem_netlist.py verify the resulting tile/debug topology. Remaining
parent-sheet findings are tracked separately during integration. See
[the source correction record](HARDWARE-SOURCE-CONVERGENCE.md) and final
integration CI for the exact complete-source result. No PCB layout or fabrication
readiness follows from these checks.

## Primary sources

- [PR #16 intake](https://github.com/techrote/espluster/commit/501ce8f34a75a1dc9f31a027c6c105bd82f009db): frozen electrical intent and editable substrate.
- [PR #10 donor](https://github.com/techrote/espluster/commit/264a008dc308c287818c234c201d6fa48e53c76d): CS0 diagnostic and electrical caveats.
- [PR #11 runtime](https://github.com/techrote/espluster/commit/2b88d825095cfbdbdaac2a88e7adea54d5a7ccda): allocator, epochs, replay.
- [Pinned QMI registers](https://github.com/raspberrypi/pico-sdk/blob/a1438dff1d38bd9c65dbd693f0e5db4b9ae91779/src/rp2350/hardware_regs/include/hardware/regs/qmi.h): FIFO/busy, divisors, MAX_SELECT and dummy units.
- [Pinned address map](https://github.com/raspberrypi/pico-sdk/blob/a1438dff1d38bd9c65dbd693f0e5db4b9ae91779/src/rp2350/hardware_regs/include/hardware/regs/addressmap.h).
- [Official hardware APIs](https://www.raspberrypi.com/documentation/pico-sdk/hardware.html): current CS1/autodetection behaviour.
- [APS6404L-SQN Rev4](https://www.apmemory.com/tw/downloadFiles/0324112120g3605268): part-family source; device rating is not board speed evidence.
