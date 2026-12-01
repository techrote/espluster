# Dual-RP2350 compute-machine architecture

**RENAISSANCE-001 · Draft/HOLD · cloud evidence only**

## Decision

Use the board first as **two independent stateful compute tiles for S3 clients**, with a memory appliance as the dependable base service. Each RP owns its local PSRAM, object allocator, command queue, kernel state and two worker ports. Assign whole datasets or complete processing chains to a tile. Use the peer for explicit coordination, verified migration experiments and workloads whose output is substantially smaller than their input.

This is a candidate architecture supported by implemented semantics, compiled firmware and deterministic workload models. It is not a claim that an RP outperforms an S3, that two RPs outperform a host, or that a particular physical clock is usable. The final comparison needs measured end-to-end time and energy on the admitted article.

The strongest potential advantage over one RP is two separately owned memory/bus/service domains: two resident histories, captures or worlds can progress independently while four S3 interfaces remain available. Against an S3 alone, the useful experiment is moving large persistent state and regular I/O timing away from the S3's other duties. Against a host, locality beside embedded I/O and independent operation may matter; general FFT, rendering and DSP throughput is not established as an advantage. If one RP or the S3 already meets capacity and latency needs, the extra tile needs an explicit workload justification.

There is also a concrete pin-budget reason to preserve the current split. Each unchanged worker port uses eight separate Bank 0 signals: clock, MOSI, MISO, CS, REQ, READY, STOP and DONE. Four independent ports require 32 Bank 0 signals. Raspberry Pi's [GPIO documentation](https://www.raspberrypi.com/documentation/pico-sdk/hardware.html#hardware_gpio) specifies 30 user GPIOs in Bank 0 for RP2350A and 48 for RP2350B; the dedicated QSPI bank is separate and serves local PSRAM here. With the present package and interface contract, one RP2350A cannot directly provide all four ports. This supports the current port partition without establishing a compute-speed advantage. A single RP2350B, shared-bus design, multiplexing or fewer handshake signals could change the comparison, with new electrical, pin-mapping and transport validation.

## Concrete roles

| Resource | First implemented purpose | Boundary |
|---|---|---|
| RP M0 | Bank 101; clients 1/2; one foreground service/kernel owner | No default coordinator role |
| RP M1 | Bank 102; clients 3/4; same service and fault rules | Continues independently of an unavailable peer |
| Local PSRAM | Resident objects, FIR/delay state, fields, captures and large tables | Only destructively verified prefix is admitted |
| Internal SRAM | Control metadata, replay slots, queues, tile/row staging and kernel scratch | No remote SRAM pointers or concurrent kernel owner |
| Core 0 on each RP | Service loop, cooperative quanta, transport polling and instrumentation | Target execution/latency still unmeasured |
| Core 1 on each RP | Parked for conservative first article | No four-core performance claim; future experiments need explicit ownership |
| Worker PIO/DMA | Fixed-slot synchronous transport on the actual routed pin groups | Exact wire execution is unqualified physically |
| Peer PIO/DMA | Separate fixed-owner diagnostic link | Not an automatic cross-bank runtime in the machine image |
| S3 | Logical client: discover, allocate, upload, submit, poll, read, retire | S3 is SPI slave electrically; RP owns the clock |

The explicitly armed experimental target admits either 32 KiB SRAM for transport-first work or the verified PSRAM prefix. Two populated 8 MiB parts describe nominal component capacity, not admitted or tested capacity. Each tile allocates from its own bank; no address interval spans both parts.

## Four architectures evaluated

| Hypothesis | Implementation/model evidence | Decision |
|---|---|---|
| Independent memory tiles | Two-bank/four-client service tests, actual RP server and S3 client, local kernels, reset isolation | Baseline: lowest coordination and movement burden |
| Cooperative dual-RP appliance | Partitioned CA/diffusion and SDR workload prototypes; explicit copy/commit host model; peer transport diagnostic | Useful only when measured savings exceed halo, staging, synchronization and result costs |
| Memory + compute split | Cost model includes placement, intermediate transfer and finite pipeline bounds | Reject as a default: it moves data away from the RP that already owns its memory |
| Dual independent accelerators | Same static kernel catalogue can give M0 an audio/history role and M1 a graphics/world role | A useful deployment of the baseline, not a separate complex scheduler |

Independent operation can increase aggregate service capacity for two independent datasets. It does not halve one dataset's latency. A shared coordinator, work stealing or clock-owner negotiation adds failure and traffic costs without evidence of a benefit at this scale.

A cooperative pipeline is defensible when a stage substantially reduces data: capture into local history, decimate or detect locally, and transfer a small spectral summary or event list. Moving a full capture to the other RP for every pass is the wrong starting point. The foundry's finite IQ analysis deliberately has no external SDR dependency.

## Ownership and memory semantics

The inherited ESPL v0 bank protocol remains the foundation: fixed 1024-byte slots, 40-byte header, 984-byte payload, and 960-byte maximum ordinary data operation. There are 32 object records, 256-byte allocation pages and bounded provisioned client records per bank. New storage callbacks preserve owner, bank epoch, client epoch and handle-generation checks.

The application identity of an object is the tuple:

    bank id + bank epoch + owner/client epoch + handle id + handle generation

Numeric handles may recur after a fresh bank epoch. A handle alone is never an address, a capability across banks, or permission to access another owner's object. Epochs must come from a persistent trusted external authority across reboot; resetting counters to 1 on every boot is not safe.

| Desired primitive | Current mechanism |
|---|---|
| ALLOC/FREE | Inherited page allocator and checked object retirement |
| READ/WRITE | Bounded 960-byte operations with lazy-zero semantics |
| FILL/COPY/CRC | Inherited short operations; new asynchronous catalogue handles larger bounded jobs |
| STREAM | Repeated bounded transfers and retained state; no unbounded stream object |
| MAP-TILE | Explicit offset/length reads into caller-owned SRAM staging |
| EXECUTE-KERNEL | Static catalogue plus tickets, poll, cancel and release |
| Remote shared pointers | Deliberately absent |
| Arbitrary remote code/VM | Deliberately absent |

The callback backend prevents kernel code from receiving a PSRAM/MMIO pointer. Bulk data may live in PSRAM; hot control state and working rows live in SRAM. Logical kernel loads/stores in the foundry are not automatically PSRAM bus transactions. The service stages data and reuses local coefficients/history; the performance model keeps these counts distinct.

## Kernel catalogue and resident state

The wire catalogue contains FILL, COPY, CRC, FIR_Q15, DELAY_Q15, CA_STEP, DIFFUSION and FFT. There are four job records and at most one unreleased job per owner. An accepted destination is provisional until DONE. Jobs execute one bounded quantum at a time under round-robin scheduling.

FIR can preserve its 64-tap history across submissions; delay uses an explicit ring object and cursor. Repeated CRC jobs reuse one uploaded dataset. These are implemented resident wire jobs. The host foundry also implements biquad banks, convolution, oscillators, modal synthesis, IQ decimation/spectral accumulation and graphics operations, but not every portable kernel is exposed as a wire opcode.

The wire FFT is capped at 128 complex samples to fit bounded service scratch; the portable catalogue supports larger test sizes. CA/diffusion consume a halo-padded source and produce dense output. Repeated worlds currently require explicit row copies and halo maintenance between jobs. The foundry's local multi-step loops are prototypes for a later resident-world wrapper, not evidence that this wrapper exists in the target. The model includes the current composition overhead separately from a future local-loop lower bound.

No memory-heavy workload should be approved on a fast inner loop alone. The wire framing and per-call control overhead can dominate small blocks. See [WORKLOADS.md](WORKLOADS.md) and [PERFORMANCE-MODEL.md](PERFORMANCE-MODEL.md).

## Transport and overlap

The worker pin groups are GP4–11 and GP12–19. They do not match the copied hardware-SPI assignment of the predecessor target. PIO earns its place by providing deterministic clock/data timing and bit counts on those actual pins while DMA moves fixed SRAM slots. Foreground GPIO code drives CS, REQ and STOP.

Each link has two aligned RX/TX descriptor pairs, generation tickets and one active transfer. Ownership proceeds from CPU preparation through queue and DMA to confirmed release; uncertain completion quarantines the link and preserves buffer ownership. READY is asserted only after the receiving endpoint has prepared its transfer. REQ and STOP are RP outputs; READY and DONE are client outputs.

No PIO state machine or DMA channel is claimed before arm. The default worker mask admits one worker (one state machine and two DMA channels); admitting both workers uses two state machines and four DMA channels. The separate peer diagnostic consumes one state machine and two channels. Peer payload is 1024 bytes followed by one acknowledgement clock outside the 8192 data clocks, closing the observed model race between READY-low and rearming. M0 always drives peer CLK and M1 always drives peer READY.

The intended pipeline receives a wire slot into SRAM with DMA, performs a checked bank write, stages a bounded working set for the kernel, commits the checked output, and stages the response for TX DMA.

PIO/DMA can progress while foreground compute runs, subject to the hardware's bus and interrupt behaviour. This is architectural overlap, not a measured overlap gain. The current implementation does not DMA directly into PSRAM, launch a second kernel on core 1 or claim zero-copy across all stages. Those choices avoid unverified QMI/DMA/cache ownership interactions.

Queues stay bounded; producers retry an unresolved request with the same sequence and bytes while the admitted transport remains healthy. Well-formed application errors return status and consume the sequence; malformed or stale traffic is terminal for the integrated target. A second descriptor does not authorize two simultaneous wire transfers. Queue-full is a refusal, not permission to overwrite a buffer.

## Explicit peer handoff

The host handoff prototype uses the existing router and bank operations, not a new distributed protocol or a physical peer scheduler. Its finite transaction stages source read, destination write and destination readback through one 960-byte buffer. It verifies destination CRC and the full epoch/generation identity before publication. Source retirement is a separate step and rechecks destination validity.

Seven deterministic scenarios cover success, queue-full/fairness, valid-frame application corruption, an executed write with a lost reply, and destination reset at three points around publication. The reset tests intentionally recreate the same numeric handle to exercise epoch-based ABA rejection.

For 4097 data bytes, source read + destination write + readback require 15 request/reply pairs and 30,720 fixed-slot byte-times, excluding setup/handshake. This is a useful warning about migration cost. It also demonstrates why a lost reply cannot be treated as proof that the write did not happen.

## Fault containment

| Event | Implemented response | Recovery boundary |
|---|---|---|
| Malformed frame, changed retry bytes or bad sequence/ack | Reject; integrated target quarantines the port and cancels that owner | Controlled target reset/reload and fresh authority epochs |
| Stale bank/client epoch | Reject; integrated target quarantines the port and cancels that owner | Controlled reset/reload; supervisor issues fresh monotonic epochs |
| Worker timeout or uncertain DMA ownership | Quarantine that port; cancel that owner's active job | No buffer recycle until ownership is resolved; target requires reset/re-arm |
| Client disappears or finishes with abandoned work | Foreground owner cancellation drops provisional output and touched mutable state | Other owners continue |
| PSRAM callback failure | Quarantine local bank; do not return partial data as success | One-shot target needs controlled reset/reload, fresh authority and independent storage admission |
| One RP resets | Its objects/jobs become stale; other bank remains logically independent | Fresh tile/client authority |
| Peer reset/stall/corruption | Physical diagnostic quarantines the raw link; host handoff model retains source and refuses invalid commit | Controlled diagnostic recovery; explicit model revalidation/new destination |
| Deadline expires | Fail at the next cooperative quantum check | No hard real-time completion guarantee |
| Mapped QMI bus access never retires | Software loop timeout cannot preempt that access | Debugger/reset recovery remains a physical qualification concern |

Logical fault containment is demonstrated in host models. Shared V3V3, GND, the PCB and attached cables remain common physical failure domains; no electrical isolation claim follows.

## First-article and PCB implications

Use the corrected static A-MEM source, not the inherited isolated MT-A0 tile. Firmware and source agree on native CS0, continuously powered local 1.8 V, no GPIO2/3 arm/switch circuit, no local boot flash, and SRAM/SWD loading. Default QMI and machine builds refuse arm. Their experimental builds require explicit mailbox admission, valid population and fresh epochs. The transport diagnostic and S3 counterpart each require their explicit operator command sequences before transfer.

The schematic corrections retain the board family and useful pin assignment. They repair ignored schematic objects, duplicate tile identities, reversed connector numbering and disconnected series resistors; they add 47 kΩ candidate idle biases required by pre-arm checks. There is no new peer pin, wide bus, power-gating experiment or speculative PCB redesign.

The physical board still needs connector footprints, exact passive sourcing, accessible rail/QMI test pads, routing, DRC and manufacturing outputs. Worker pin 9 is board V3V3 reference. For a self-powered USB S3, leave its regulator-output wire disconnected from pin 9; use that pin only as board reference/measurement and share GND. Passive bias is not power-off isolation. The physical campaign must prove startup and power sequencing before transport, and integrity before any frequency/performance sweep.

See [FIRST-ARTICLE.md](FIRST-ARTICLE.md), [MEMORY.md](MEMORY.md), [TARGET-RESOURCES.md](TARGET-RESOURCES.md) and the [source correction record](HARDWARE-SOURCE-CONVERGENCE.md).

## Evidence-based next experiment

First compare one S3's local implementation against one resident tile using identical inputs, correctness checks, complete request/return cost and an admitted conservative clock. Then run two independent copies on M0/M1 and measure aggregate progress, service fairness and fault recovery. Only after that compare a partitioned or staged version on the peer link.

Choose the two-RP board when resident capacity, two independently scheduled embedded services or data-reducing local processing makes the system more useful. Reject offloads whose fixed-slot, queue, memory movement and return costs exceed the local implementation. This experiment can legitimately conclude that a particular kernel belongs on the S3 or host.
