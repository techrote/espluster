# RP2350 infrastructure family — implementation and qualification plan

**Programme:** [#3](https://github.com/techrote/espluster/issues/3). Read [board family](RP2350-BOARD-FAMILY.md), [baseline qualification](QUALIFICATION.md), [protocol](PROTOCOL.md), and [roadmap](ROADMAP.md). Status: planned; no physical or CI results claimed for the new family.

## Contents

1. Mission and dependency graph — staged implementation.
2. Reusable firmware and protocol — common service semantics.
3. Evidence gates — from source review to fabrication and physical admission.
4. Board-specific tests — distinguish the four variants.
5. Benchmark/evaluator — repeatable workloads and evidence.
6. Risk register and release handover — decisions and explicit HOLDs.

## 1. Missions and dependency graph

| Work item | Issue / branch suggestion | Required output | Dependency |
|---|---|---|---|
| Family programme | [#3](https://github.com/techrote/espluster/issues/3) | Portfolio, decision ledger, coordination and cross-board comparison | Owner direction |
| MEMTILE-001 | [#4](https://github.com/techrote/espluster/issues/4), hardware/rp2350-memtile-001 | Native QMI tile design, boot variants, voltage/pin graph, datasheet and source ledger, firmware build, electrical test plan and reusable KiCad block | Exact part docs; S3 manifest for client proof |
| FABRIC-RUNTIME-001 | [#9](https://github.com/techrote/espluster/issues/9), development/rp2350-fabric-runtime-001 | Host reference model, shared wire protocol, RP tile/AUX/S3 adapters and qualification tools | Protocol baseline; can run parallel to tile research |
| AUX-DEVBASE-001 | [#5](https://github.com/techrote/espluster/issues/5), hardware/rp2350-aux-devbase-001 | First open bench 2+1 board, instrumented bring-up and proof of shared tile/dual simultaneous modes | MEMTILE candidate; physical tests after fabricated owner approval |
| AUX-HAT-001 | [#6](https://github.com/techrote/espluster/issues/6), hardware/rp2350-aux-hat-001 | Compact 2+1 cordwood end cap, mechanical/thermal and signal proof | Common tile + DevBase circuit evidence and S3 geometry |
| DUAL-CORDWOOD-001 | [#7](https://github.com/techrote/espluster/issues/7), hardware/rp2350-dual-cordwood-001 | Independent 2xM board, standalone or supervised boot, no AUX | Common tile + DevBase dual evidence |
| QUAD-CORDWOOD-001 | [#8](https://github.com/techrote/espluster/issues/8), hardware/rp2350-quad-cordwood-001 | 4xM board, concurrent-bank and routing comparison | Dual-tile evidence, power/thermal, pin budget and mechanical design |

Conceptual and preliminary schematic work may overlap but no fabrication gate waived. If no physical hardware is available, progress to reviewed design/host model/evaluator, report physical HOLD, keep alternative reversible test fixtures. Do not claim prototype PCBs already exist. Suggested sequence:
~~~text
S3 board inventory + RP2040 comparison
  +--> MEMTILE source/timing/boot design --> DevBase electrical candidate
  |                                       --> owner bench proof
  +--> FABRIC-RUNTIME host model ---------> dual-tile measured evidence
                                           |--> HAT layout + fit qualification
                                           |--> dual compact layout + self-boot proof
                                           +--> quad layout + concurrent-bank proof
~~~
Draft PR per lane, separate exact profile manifest; shared updates versioned and integrated only via reviewed changes. No automatic merge of existing RP2040 #1/#2, no licensing or production admission. After actual physical results create board-specific electrical freeze/layout successor issues rather than treating planned design as complete.

## 2. Common firmware and protocol

Use pinned Pico SDK and ESP-IDF versions with reproducible C/C++ builds and host Python/C++ model; respect existing [protocol](PROTOCOL.md) envelope and golden tests. Define new versioned memory-service capability namespace, not breaking v0 baseline. Use feature bits/negotiated max block, endian, CRC, bank IDs, firmware build hash and board profile. Common library with transport adapters (FD SPI, HD SPI, PIO peer, host simulation, management, optionally RP2040). Roles compile/runtime-configured via manifest; no separate incompatible firmware forks. Memory server boot from SRAM for flashless profile, explicit linker map, verify no XIP dependencies; safe boot without destructive RAM commands. Board manifests include exactly S3 population/pin revision, GPIO mux, physical link roles, voltage domain, PIO programs/SM/DMA/IRQ allocation, select/READY/OE mapping, boot image hash, clocks and timings. CI rejects conflicting pin assignments, unbounded queues, unsupported profiles, missing linker or config provenance.

Proposed service operations (versioned, no claim implemented):

| Class | Operations / semantics |
|---|---|
| Discovery | HELLO, CAPS, BANK_INFO, STATUS, HEALTH, RESET_EPOCH |
| Allocation | ALLOC size/alignment/bank hint -> opaque handle/generation, FREE; zero/init policy explicit |
| Bulk | READ, WRITE, FILL, COPY, CRC/HASH, bounded SCATTER_GATHER; explicit lengths/direction and range validation |
| Async | SUBMIT, POLL, COMPLETE, CANCEL with credits, request ID, deadline, result/error and backpressure |
| Routing | Route by bank owner; optional peer exchange, migration explicit copy+commit; duplicate suppression |
| Synchrony | BARRIER/events, mailbox and optional owner-serialized atomic operations; no distributed cache-coherence |
| AUX services | Boot/update staging (not automatic flash), directory, USB control, optional storage, broadcast/reduction; capability absent on no-AUX boards |

Handle = board/bank/session epoch/object/generation/offset/length. Check overflow, alignment, allocation and authorization within configured client capabilities; reject stale handles after reset, unknown bank, malformed/truncated frame, excessive length, CRC errors. Bound queues and buffer pools at compile/runtime, credits reflect actual reserved resources. Use unique request IDs and idempotence policy; never retry an ambiguous non-idempotent write blindly. At most one active master per segment, serialized direction changes, READY only reflects valid receive/transmit window; no broadcast shared bidirectional response. Partial transfer either has explicit committed range or is rejected/rolled back per protocol; never silently accept corrupted bytes. CPU/cache/DMA ownership and barriers explicit; service returns completion only after data visibility is established. Atomicity guarantees limited to documented operations on bank owner. Volatile contents after reset not durable. SD datasets/logs optional; separate storage errors from RAM service, bounded I/O, no implicit persistent remote writes. AUX outage may reduce route/control but local service should remain safe. Independent physical recovery path mandatory.

Implementation increments: host codec/golden vectors and bank allocator; reference simulator with adverse delays/faults; SRAM-only tile loopback; native QMI memory map and standalone diagnostic; one S3 FD adapter; dual tile concurrent DMA; AUX management and switching; HD quad optional; storage/collectives and workload kernels. Do not delay baseline for advanced transports or optional services. Diagnostic commands require explicit opt-in to destructive tests and range; boot never writes unknown address space. Host tools enumerate profile, exact binaries, device IDs and source revision; produce a guide for manual safe flash and recovery without automatic actions.

## 3. Common gates (all new gates currently HOLD)

| Gate | Evidence and acceptance |
|---|---|
| R0 requirements | Owner verifies board portfolio/2350Aux interpretation; exact SuperMini clone board photos, pin/power manifest, dimensions/clearances; documented link and capacity goals; review scope and alternatives |
| R1 source/electrical | Revision-pinned RP2350 and PSRAM docs, exact MPNs/errata, rail/reset/boot state matrix, CS0/CS1 direction/translation and pad supply configuration, pin mux + PIO/DMA/SRAM resource map, measured/derived assumptions separated; no unknown unsafe path |
| R2 common tile design | Reusable editable KiCad schematic/PCB/test coupon or DevBase block, manufacturer reference supply and layout, symbol/pin/footprint check, ERC/DRC reviewed, host firmware build and safe diagnostic; independent review of ROM probes, power-off/backfeed and QMI burst/cache policy |
| R3 portfolio schematic/layout | Separate board source and netlist, schematic review, clear profile and link masters, actual route/return integrity and power/thermal estimate, component placement/3D fit, connector and debug accessibility, testpoint plan, sourcing ledger and manufacturing checklist; no unresolved safety-critical violation |
| R4 fabrication candidate | Reproducible KiCad CLI reports; zero unwaived errors, warnings individually dispositioned, actual Gerber/drill/paste/courtyard and CPL orientation inspection; BOM and JLC catalogue independently matched, quote/alternatives, owner approval to fabricate required; no order by worker |
| R5 power/boot | With owner-approved physical prototype and current-limited supply, verify shorts/continuity/unpowered isolation, rails and ripple, startup/inrush, safe reset/CS/OE, external SWD per tile, cold/warm boot including F0/F1 as populated, bounded recovery and power cycling; no OTP/unsafe backfeed |
| R6 one native tile | Conservative QMI rates, full range and boundary correctness, independent oracle, cache/DMA ownership, refresh/CE timing and scope margin, temperature/rails; local throughput and latency; 100 cold/warm/rejoin cycles target; failures retained |
| R7 S3 and concurrent tile service | One S3 then two/four/eight population as profile; protected FD and optional HD, simultaneous local/peer/management traffic, integrity and bounded buffers, reset/absent client, electrical isolation and safe fallback; no claims beyond admitted geometry/clock |
| R8 board mechanical and thermal | Actual connector fit/spacing, antenna/USB/buttons/SWD clearance, insulated copper spine continuity/isolation, power/temperature under concurrent workload, RF A/B if radio used, removable modules and sustained stress; DevBase adapters and HAT/dual/quad separately witnessed |
| R9 application/scale | Matched workload correctness and useful throughput/energy/latency, local vs cross-bank, independent-bank aggregate, S3-only and RP2040 comparison where available, fault recovery and documented practical limits; owner accepts intended population/profile |
| R10 admission | Independent or distinct adversarial review, source/binaries/hash/evaluator provenance, complete raw evidence, unwaived blocker resolution or explicit downgraded safe profile, owner approval before merge/release/manufacture beyond prototype; record board revision and exact accepted profile |

Electrical freeze R1–R3 not equivalent to permission to fabricate. R4 owner approval not equivalent to physical pass. R5–R9 cannot be simulated into PASS. Use PASS/FAIL/HOLD/NOT RUN per test; explicit physical witness and source tree; lower qualified clock/population recorded as separate profile. Stop on abnormal current, excessive heat, shorts or unsafe signals.

## 4. Board-specific test matrices

### DevBase (3x2350Aux)

- Bring up AUX alone with local NOR, USB/serial and external SWD; one M isolated; both M simultaneously; individually cold/warm reset and externally reload each with AUX unavailable.
- Verify each breakout mode, adapter revision, pin labels and scope GND, no high-speed stub on enabled bus; compare flat sockets vs short harness vs cordwood adapter using same firmware.
- F0 SWD load (PC, then AUX if implemented) and F1 independent boot options; measure cold boot/rejoin and reset behaviour; test AUX service busy/stalled while local accesses continue.
- One local client/tile, two/four per tile candidate; FD and HD with appropriate protocol, direct A-B vs AUX forwarding, SD optional under simultaneous load; management latency; identify GPIO/DMA/cache bottlenecks and deliver shared tile reference evidence.
- Validate removable power measurement and test jumpers; external debug and USB with shared supply without VBUS backfeed.

### HAT (3x2350Aux)

- Reuse qualified DevBase blocks only after revision and netlist equivalence check. Requalify changed interconnect geometry and shared supply.
- Confirm actual stack dimensions/connector mating, keyed orientation, ground return, serviceability, insulated copper spine and antenna keepout, probe/debug/USB/BOOT access.
- Four S3 then eight; optional 12 stretch after safe segment budgets. Run simultaneous memory/compute/peer/AUX load with thermal mapping top/middle/bottom, nearest/farthest link scope and reset tests.
- Verify local access when AUX routing busy; recovery if AUX resets and if memory chip reboots; compare compact performance with DevBase. No remove live module unless separately qualified.

### Dual cordwood (2x2350Aw2xPSRAM)

- No AUX in hardware BOM. Standalone F1 start or supervised F0 external load documented per populated option, debug both individually; verify no hidden AUX dependency in runtime.
- One tile then two; client segments isolated, optional direct peer vs external coordinator, four/eight S3s; ensure paired S3 private links and management unaffected under appropriate profile.
- Check concurrent measured goodput vs DevBase under equivalent clock/block/load; allocator/epoch/reset independent; compare cost, area, thermal and power. Demonstrate safe operation with one tile absent/faulted.

### Quad cordwood (4x2350Aw4xPSRAM)

- One/two/four tiles, one bank at a time then all four simultaneous; independently prove full nominal 32 MiB addressability as four separate objects/banks. Verify unique bank IDs and all cross-bank routes.
- Four/eight S3 workers, optional 12/16 stretch only if explicit qualification. Concurrent four-bank read/write and mixed workload; independent hot spots and fairness; peer/ring/segmented routing, multi-hop latency, failed route fallback.
- Re-evaluate inrush, supply droop/return, temperature and spacing against actual four active native QMI channels, compare dual baseline. Independent reset/rejoin while other banks remain active; if ring partitions, report observed recovery semantics.
- Admit only exact physical configuration tested. No fifth RP controller, no theoretical aggregate passed as measured; cost and throughput per useful job compared to dual and triple designs.

## 5. Measurement and evaluator contract

Use independent known-answer payload generator/reference, repeat key experiments >=3 trials, retain raw failures and explicit configuration. Baseline FD 5/10/20 MHz then 40 only after timing margins; QMI legal generated frequencies starting conservative, target 37.5/50/75 MHz and higher only when datasheet/physical evidence permits. Test 64/256 B, 1/4/16 KiB blocks (wire blocks may split into PSRAM-safe bursts), queue depths 1/2/4, one-way/FD or HD direction, repeated vs random offsets, cache cold/warm, aligned/unaligned, CPU/DMA, peer and control concurrency. Sweep page/burst/end-of-bank boundaries and fill entire usable memory. At each admitted profile >=100 MiB verified payload each direction, >=30 min concurrent soak, >=2 h workload/thermal soak for standard brick, 100 reset/rejoin cycles target. No unexplained mismatch, contention, watchdog, deadlock, brownout or heap growth. Record faults and injected errors separately. Aim >=70% raw one-way ceiling for long blocks on clean FD point-to-point when achievable; record actual and why misses, don't claim same target for multi-hop or mixed workload. Record local QMI goodput separately from client payload. p50/p95/p99/max service latency, per-core CPU, queue occupancy, min free SRAM and DMA blocks, fairness per client, joules/job, rail and hottest device, ambient. Throughput is unique accepted bytes/time in decimal MB/s; capacity MiB; separate raw peak, target and measurement. Report actual clocks, overhead, bus width, duty cycle and full/half duplex directions. USB FS, SD and wireless measure separately. Stop on electrical/thermal hazard. Use scope/logic analyzer if available; unavailable SI/power/thermal gates HOLD.

Fault campaigns: malformed packets, out-of-bounds/overflow, stale handle/epoch, duplicate/non-idempotent request, timeout, zero credits, corrupted CRC, delayed READY, reset while transfer, selected slave removed only when safely isolated, lost AUX, bank unavailable, management stuck-low, firmware mismatch, boot load interrupted, storage unavailable/full, route loops or saturation. Never deliberately drive conflicting outputs or unsafe voltage/rail conditions; simulate hazardous failures in host model. Verify bounded recovery, no silent corruption, no stale allocations, independent unaffected segment, safe idle after failure.

Representative workloads: reference integer vector/reduction, deterministic seeded cellular grid with boundary exchange, DSP sample/FFT/filter block pipeline, tiled procedural framebuffer, inference weight/activation block transfer, allocator churn and mixed hot/cold traffic. Compare single S3, S3 local SRAM/available PSRAM, ordinary P0 global/private pair, RP2040 predecessor if physically available, each RP profile under matched input/workload/seed. For audio report sample-block deadline and underruns; for spatial halo report boundary bandwidth, step time and hash; for tasks report useful speedup/energy relative to actual baseline. Avoid theoretical aggregate clock or memory bandwidth as application speed.

Evaluator output (extend baseline schema, no fabricated values): UTC, run ID, exact git SHA/tree, firmware/toolchain/binary hashes, board/profile ID and revision, MPN/stepping, S3 manifest, physical witness/operator, geometry/length, rail currents/voltages/ripple/ambient/temperatures, requested/actual clocks, link mode/master and route, QMI mode/divider/delay/cache/boot profile, allocator/epoch, number of clients and banks, block/queue/deadline, workload/seed, duration, bytes offered/accepted, read/write/peer counts, errors/retries/drops, reset and rejoin, p50/p95/p99/max, CPU/IRQ/DMA/pool stats, energy, output digest, instrumentation/calibration, fault expected/actual, verdict and artifacts. Use null/not measured when absent. Provide reproducible host tool and manual owner steps, safety/rollback instructions, logs/photos/analyzer traces and hashes; do not include credentials.

## 6. Risk register and handover

| Risk | Mitigation / mandatory decision |
|---|---|
| 1.8 V QMI pad thresholds / boot ROM interactions | Revision-pinned source and safe inactive select/rail matrix; external SWD; fallback 3.3 V memory or local NOR; HOLD if unexplained |
| Flashless boot not viable / AUX single point of failure | Compare F0/F1, independent external debug and recovery, local service not AUX dependent after boot |
| QMI refresh/burst/cache/DMA corruption | Exact data sheet constraints, conservative split, independent full-range/cross-boundary oracle, concurrent ownership tests |
| S3 clone / pin multiplex conflicts | Physical manifest, no third GP-SPI assumption, profile and net graph validation |
| Shared bus contention / direction turnaround | Single master, reset-safe select/OE, Ioff/branch isolation, qualified FD first, HD point-to-point before shared |
| RP2350 GPIO/PIO/DMA/SRAM exhaustion | Per-profile resource table, exact mux/PIO instruction memory/DREQ, narrow links or DNP options, measured headroom; B variant only owner-approved |
| AUX bottleneck or ring partition | Locality, direct/external routes, bounded queues, independent failure tests |
| Compact stack heat/RF/power/backfeed | Removable test build, protected 5 V inputs/rails, measured inrush, insulation, antenna clearance and actual mechanical/thermal A/B |
| LCSC low price not JLC stocked | Separate catalogue/quote, approved alternate BOM/assembly method; no order |
| Insufficient bench evidence | Honest HOLD, conservative design, reproducible owner procedure, no extrapolated PASS |

Each implementation PR includes exact head and base, editable designs, generated artifacts tagged to source, firmware/host tests and CI logs, net/pin/resource maps, BOM source/revision and risk ledger, selected boot and link profile plus alternatives/rejected evidence, schematic/PCB ERC/DRC reports and independent review, owner bring-up/evaluator instructions, unresolved decisions, physical HOLDs and explicit next action. Distinguish conceptual design, electrical freeze candidate, manufacturable candidate, physical prototype, qualified profile and accepted release. No manufacture/order or flashing without owner authorization. Do not merge unrelated work. Parent #3 tracks all four boards and common lanes; owner decision before electrical freeze if any requirement interpretation changes.
