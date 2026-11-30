# ESPluster RP2350A infrastructure board family

**Programme:** [RP2350-BOARD-FAMILY-001 #3](https://github.com/techrote/espluster/issues/3)  
**Date:** 2026-11-30  
**Disposition:** planning baseline / Draft/HOLD for all physical implementations. Not a schematic, frozen pinout, fabrication release, purchase or flash authorization.

## Contents

1. Portfolio — four separate boards and intended users.
2. Architectural contract — distributed S3 compute and memory service.
3. Common memory tile — QMI, voltage domains and boot alternatives.
4. Triple-controller designs — HAT and DevBase.
5. Dual- and quad-memory cordwood designs — topology and scaling.
6. Interconnect and resource budgets — explicit owner, pin and throughput constraints.
7. Mechanical, power and manufacturing strategy — common reusable design blocks.
8. Economics and selection — compare cost, complexity and workload fit.
9. Delivery boundaries — implementation roadmap and open decisions.

## 1. Portfolio

Owner request: comprehensively plan four PCBs, including both compact cordwood and layout-independent development use. "3x2350Aux" is interpreted from the immediately preceding discussion as **three RP2350A total: two RP2350A + dedicated PSRAM memory tiles plus one RP2350A without dedicated PSRAM, acting as auxiliary controller**. If owner intended a different allocation, resolve before electrical freeze. The auxiliary is not a third PSRAM controller by default.

| Profile / mission | RP2350A | APS6404L | Nominal PSRAM | Form factor | Dedicated AUX |
|---|---:|---:|---:|---|---|
| 3x2350Aux-HAT [#6](https://github.com/techrote/espluster/issues/6) | 3 | 2 | 16 MiB | SuperMini cordwood HAT/end cap | Yes |
| 3x2350Aux-DEVBASE [#5](https://github.com/techrote/espluster/issues/5) | 3 | 2 | 16 MiB | Layout-independent bench base with breakouts | Yes |
| 2x2350Aw2xPSRAM-CORDWOOD [#7](https://github.com/techrote/espluster/issues/7) | 2 | 2 | 16 MiB | Compact cordwood memory infrastructure | No |
| 4x2350Aw4xPSRAM-CORDWOOD [#8](https://github.com/techrote/espluster/issues/8) | 4 | 4 | 32 MiB | Dense cordwood multi-bank infrastructure | No |

These are four distinct deliverables, not four population options for a universal board. Reuse hierarchical circuit blocks, connector and protocol contracts, firmware and evidence. Prototype DevBase is recommended first, followed by HAT and dual memory; quad layout follows qualified concurrent dual-tile electrical/thermal evidence. Board sizes, layer counts, exact number of workers, assembly method and final clock/part choices remain design variables. Evaluate 2/4/8 S3 workers first; larger 12/16-worker configurations are stretch, not a guaranteed fit. The S3s are the main compute population; RP chips are supporting memory, processing and I/O resources, and an ESP32 coordinator/C3 supervisor remains a useful option.

The existing [architecture](ARCHITECTURE.md), [hardware contract](HARDWARE.md), [protocol](PROTOCOL.md) and [qualification](QUALIFICATION.md) remain valid for discrete S3 baseline P0. RP2040 RAMserver [PR #1](https://github.com/techrote/espluster/pull/1) and [PR #2](https://github.com/techrote/espluster/pull/2) remain separate Draft/HOLD research; preserve their two-channel/translated-domain comparisons. Do not merge or modify them as part of this planning programme. Reconcile results rather than transplanting unqualified circuits.

## 2. Architectural contract

Each memory tile M owns one APS6404L chip and its own native RP2350 QMI bus. No emulated second PIO PSRAM channel is required. SRAM holds low-latency firmware, mailboxes and DMA queues. PSRAM holds bulk objects, pages, sample banks, tensors and simulation tiles. S3 SuperMinis remain autonomous; S3 code sends explicit bounded memory/service requests. The remote address is (board ID, bank ID, object handle, generation/epoch, offset), never an ordinary dereferenceable S3 pointer. No SMP, coherent caches, hardware pooling, implicit shared address space or linear speedup claim. Reset invalidates owned volatile objects and increments an epoch. Explicit ownership and movement enable NUMA-like locality, not NUMA hardware semantics.

There are separate private compute/data, global scheduling/data exchange, and independent low-speed management planes. Preserve baseline pair-to-pair private links in a profile where possible. A memory-service attachment consumes an S3 GP-SPI host or time-shares a valid existing master-owned segment; it cannot be an assumed third GP-SPI peripheral. Maintain reachable management on a data-plane failure and provide physical recovery access even if AUX fails. A C3 OLED or external host may supervise independently.

Logical topology (all links require defined clock master, selection, direction, isolation and READY/credit):

~~~text
  S3 group A <--> [M0 RP2350A | QMI | 8 MiB] <---> optional direct peer link
                      |                                   |
                 dedicated link                       [M1 | 8 MiB] <--> S3 group B
                      |                                   |
                      +------ [AUX RP2350A] --------------+
                                    |
                     USB / storage / management / expansion
~~~

Local S3-to-M traffic must not require AUX mediation. AUX does control-plane work, optional cross-bank routing and service offload. Optional direct M-M data paths and external coordinator alternatives must be compared. Clock domains are independent; use asynchronous buffering and explicit flow control; no common clock assumption. On dual/quad designs omit AUX and use individual boot/debug and external coordinator or a designated tile for limited control (account for its workload). A single failed tile must not electrically lock all other tiles; test actual isolation.

Workloads to qualify: DSP/sample bank and block mixing, tiled cellular automata and boundary halos, procedural image tiles, tensor/weight block inference, reductions/search/checksum, scatter/gather, batched jobs and CYD/PC offload. Move computation to data where it reduces traffic; compare with S3-only and local-S3-memory baselines. User may select firmware roles (RAMserver, router, sampler, scheduler, streaming bridge, diagnostic controller) through versioned capability profiles, not incompatible PCB forks.

## 3. Common native-QMI memory tile (M)

Shared implementation [MEMTILE #4](https://github.com/techrote/espluster/issues/4).

### 3.1 Component selection

| Part | Candidate and sourcing | Role |
|---|---|---|
| MCU | [RP2350A C42411118](https://www.lcsc.com/product-detail/C42411118.html), QFN-60 EP 7x7 mm | 2 selectable application cores (Arm M33 or Hazard3 architecture as supported), 520 KiB SRAM, 12 PIO SMs, 16 DMA channels, 30 bank-0 GPIO; consult exact silicon revision |
| PSRAM | [AP Memory APS6404L-SQN-SN C5360304](https://www.lcsc.com/product-detail/C5360304.html), SOP-8 | 64 Mbit / 8 MiB, SPI/QPI SDR, 1.62–1.98 V; vendor listing up to 144 MHz is not a guaranteed system clock |
| AUX NOR | [C2685734](https://www.lcsc.com/product-detail/C2685734.html) or appropriate confirmed 3.3 V NOR | Candidate only; validate exact capacity, voltage, package, erase/timing and SDK/boot support |
| Optional memory-tile NOR | Separate 1.8 V boot NOR compatible with selected QMI configuration | Shared data/clock only in self-boot profile; verify manufacturer part, boot ROM and CS1 implementation |
| Alternative PSRAM | [C3028887](https://www.lcsc.com/product-detail/C3028887.html) or other compatible 3.3 V part | Higher-cost fallback; do not assume interchangeable footprint/pinout/timing |

Primary source: [RP2350 datasheet](https://pip-assets.raspberrypi.com/categories/1214-rp2350/documents/RP-008373-DS-3-rp2350-datasheet.pdf), [RP2350 hardware design guidance](https://datasheets.raspberrypi.com/rp2350/hardware-design-with-rp2350.pdf), [Pico SDK](https://github.com/raspberrypi/pico-sdk), [APS6404L candidate datasheet](https://datasheet.lcsc.com/datasheet/pdf/e4837c3ece8a80ee971ed0b5568c89a7.pdf?productCode=C5360304). Confirm revision, exact command/mode, footprint, electrical tables and errata before schematic freeze; do not treat distributor summaries as definitive. Record source URL, document revision/date/hash, actual silicon stepping, temperature and supply range. LCSC stock and JLC assembly catalogue are distinct; verify both near fabrication. No orders authorized.

### 3.2 Power and QMI

Preferred 3.3 V bank-0 IOVDD for S3/PIO links, 1.8 V QSPI_IOVDD for memory pins. The RP2350 has separate named supplies for these domains. Check pad voltage select / thresholds, ROM defaults, power sequencing and reset states in the revision-pinned datasheet. Supply core DVDD via the manufacturer reference regulator topology, including correct inductor, ground, feedback/decoupling and layout; supply USB/OTP, ADC, VREG analogue and input pins as specified. Do not short QSPI bank supply to other rails inadvertently, and do not power 1.8 V PSRAM via 3.3 V. Verify total current/transient and isolate when a tile is unpowered. Allocate test pads for each rail, RUN, SWD, QMI clock/CS and selected data pins using stub-minimizing layout. Never connect a 3.3 V instrument drive to 1.8 V QMI.

### 3.3 Boot options (test both, choose by evidence)

F0 — flashless native QMI CS0 PSRAM; firmware loaded to SRAM using external SWD initially, later AUX-mediated SWD on triple boards if validated. This dedicates QMI to RAM and avoids a second select translation. It is a research candidate, not proven boot: ROM flash probe/reset can drive the memory before firmware; require reset-safe memory select/gating or compatible verified probe behaviour; qualify power-up state, QMI CS0 memory-mapped read/write configuration, cache attributes, reset/recovery, SRAM image size/linker placement and independent attach. USB RAM load or ROM UART boot only as independently verified alternatives. UART boot may use QSPI pins; do not assume coexistence with attached PSRAM or 3.3 V UART. No OTP programming. Debug lock/fused boot explicitly out of scope.

F1 — local boot NOR on primary QMI CS0 plus PSRAM on CS1 sharing the tile's QMI data and clock. Both memory devices must match QSPI_IOVDD; secondary select is a bank-0 GPIO (3.3 V in preferred architecture), requiring a qualified 1.8 V translation/selection circuit. Account for flash XIP contention, code executing from SRAM during benchmark/hot paths, inactive select defaults and command-mode state. The QMI bus is dedicated to one PSRAM in the sense of one memory-controller-to-PSRAM relationship, not simultaneous flash and RAM bandwidth. Do not claim that boot ROM can load a normal flash image from CS1. Self-boot preferable for dual/quad if inexpensive and robust; external loading remains an option. F2 all-3.3 V flash/PSRAM fallback if mixed-voltage qualification fails. No physical strap or footprint option that can accidentally enable two devices on one select; DNP/variant constraints must be explicit.

AUX boots from its own NOR and can store versioned memory-tile images with hashes; bootstrap in sequence, verify load/readback and handshake before enabling selects, fail closed on wrong image, timeouts or rail failure. SWD external access for each tile mandatory even when AUX exists; avoid shared/debug contention. For F0 on boards without AUX, external programmer/gateway is required for every cold start; document owner workflow and consider individual flash as preferred independent-start option.

### 3.4 Memory controller and timing

Native QMI configuration must correctly implement PSRAM read/write commands, memory mapping permissions, mode transitions, latency/dummy cycles, clock divider and receive delay, refresh/chip-select deassertion and burst/page boundaries. Validate all memory windows with destructive patterns only when expressly enabled; default boot non-destructive/safe-idle. Use SRAM execution for critical code; verify cache and DMA coherency at ownership boundaries (clean/invalidate or uncached alias as applicable, not an assumed transparent DMA view); protect memory range from concurrent allocator/CPU/DMA writes. Validate 1 KiB boundary and maximum CE-low duration against exact APS6404L data sheet, not a magic fixed burst length; split transfers conservatively. Measure random, sequential, mixed, unaligned and concurrent CPU/DMA, compare uncached/warm-cache separately; read back independent full-range pseudorandom/address patterns. Clock qualification starts conservatively, then 25/37.5/50/75 MHz where generated/legal; 100+ MHz is stretch subject to system frequency, part command limits, temperature and scope. No overclock is required.

## 4. Triple-controller boards: 3x2350Aux

### 4.1 HAT — cordwood end-cap [#6](https://github.com/techrote/espluster/issues/6)

Purpose: compact removable infrastructure board at one end (or along edge if geometry warrants) of a deck-of-cards S3 stack. Two memory tiles M0/M1, third AUX. Each tile services a separate short protected S3 segment. Four workers initially (two per tile), eight-worker candidate (four per tile), twelve only when signal, pin, power and thermal tests pass. This is one HAT per stack/brick, not a dedicated HAT per compute node. Use matching keyed cable/rail connectors, separate power and high-speed returns, mechanical strain relief, compatible copper-spine clearance, replaceable modules, accessible debug, isolated reset and power test points. No fixed dimensions until actual S3 clone and pitch measured. Preserve USB plug access, BOOT/RESET access, antenna keepout, heatsink electrical insulation and replaceable thermal fingers. Optional microSD/USB on AUX only if connector placement and pin/thermal constraints allow; prioritize fabric, boot, recovery. Compact board variants can DNP instrumentation hardware only after DevBase proof, never remove mandatory electrical protection.

### 4.2 DevBase — unrestricted S3 arrangement + breakout [#5](https://github.com/techrote/espluster/issues/5)

Purpose: instrumented development, debugging and transport characterization, supporting removable S3 SuperMinis in flat sockets, side-mounted banks, remote short harnesses, custom carrier adapters or experimental arrangements; not constrained by the cordwood footprint. Two independent native-QMI M tiles + one AUX. Design for 2/4/8 S3 attachments through qualified adapters/segments; map physical connectors and individual worker IDs. Universal logical interface does not mean electrically universal clone pinout or unlimited cable length. Provide separate high-speed point-to-point test connectors, protected shared segment connectors, labeled 3.3 V general-purpose GPIO breakouts by chip, explicit 1.8 V measurement-only QMI pads, spare pins/straps with defined state, individual SWD/RUN, UART debug, removable jumpers/0-ohm options, scope-friendly adjacent GND, power branch shunts or measurement links, independent reset/isolation and safe defaults. Breakout stubs disconnected during fast mode; avoid breadboard wiring at target clocks. Use common connector pin roles with HAT via short adapters. Provide AUX USB device/control, optional removable microSD, onboard NOR and expansion header if feasible; expansion use differential transport for long cables. Optional sockets/adapter boards handle SuperMini footprint variants instead of presuming all clone boards match. No irreversible attachment for basic evaluation.

DevBase qualifies the shared M tile, F0/F1 boot, AUX role, simultaneous data transfers, candidate direct M0-M1 versus AUX routing, fault recovery, SD and independent power. Its priority is accessibility and evidence over minimum area/cost. Hardware measurements are transferable only for equivalent circuits; HAT still needs full mechanical/SI/power/thermal requalification.

### 4.3 AUX roles and partition

AUX has 520 KiB internal SRAM, normal boot NOR and its own CPU/PIO/DMA. Implement capabilities incrementally: (a) board discovery, boot/reset orchestration and health; (b) bounded packet switching, fair arbitration and optional bulk DMA forwarding; (c) global object directory, barrier/events and collective operations; (d) USB control plane, optional microSD dataset storage and external gateway; (e) optional local reduction/DSP tasks. Local memory access must continue if AUX busy or restarting, subject to verified isolation and per-tile policy; if AUX boots flashless peers, it is a cold-start dependency but must not be the only recovery route. AUX cannot provide independent full-bandwidth routes by magic: use bounded SRAM queues, measure copies/turnaround and explicit backpressure. External S3/C3 or PC supervisor remains useful; do not rely on crashed AUX for fault diagnosis. USB native full-speed line ceiling 12 Mbit/s is not comparable to memory bus goodput; use for control or measured limited streaming, not as assumed high-speed global pipe.

## 5. No-AUX memory cordwood boards

### 5.1 Dual memory [#7](https://github.com/techrote/espluster/issues/7)

Two identical M tiles, separate 8 MiB banks and client segments, 16 MiB total nominal. Direct M0-M1 link optional with fixed clock owner and reset-safe direction; alternative external S3 coordinator directly addresses both groups. Preserve existing private pair fabric if global/service uses the other GP-SPI host. Compare self-boot F1 against F0 external loader and external C3 management. Do not sneak in a third RP controller. Provide independent debug/boot per tile, local power branches, optional designated tile routing in firmware (does not make it a dedicated AUX). Prioritize lowest BOM, smallest compact end-cap and useful remote memory bandwidth for four/eight S3s. Storage/USB optional external or per-tile profile; no mandatory microSD that eats critical pins. Validate with one tile alone, two simultaneously, peer traffic, independently restarted tile and existing P0 topology adapter.

### 5.2 Quad memory [#8](https://github.com/techrote/espluster/issues/8)

Four M tiles, 32 MiB nominal, four independent native QMI channels. Use groups G0–G3, start one S3 per group, then pairs (8 workers), stretch 12/16 if measured. No dedicated fifth AUX. Compare four independently attached segments with external coordinator, segmented paired bank links or adjacent/ring routes. A full quad mesh of four devices would demand three peer links per tile and may exhaust GPIO/PIO; do not promise it. A ring introduces multi-hop traffic and partition failure; compare cut-through only if correctness and buffer isolation proven. Provide route/identity straps or software IDs and individual power/reset/debug, distributed decoupling, board-edge connectors with ground returns. Do not run all four at high clock until current/inrush, hot spots, QMI concurrency and return geometry qualified. Four memory channels are physically independent; aggregate throughput is only meaningful when simultaneously measured, not single-channel result times four. Test contention/hotspot/locality and both intra- and inter-bank transfers; compare scaling, power, cost and goodput against dual and RP2040 designs. Compact geometry may require more layers or split connector sections; no frozen outline.

## 6. Interconnect and resource budgets

### 6.1 Link profiles

- L0: native/PIO 1-bit standard full-duplex SPI, clock master fixed, dedicated active-low CS/READY, protected MISO; 4 signal pins + READY = 5 for a point-to-point endpoint. Shared segment to N S3 slaves: 3 common + N CS + N READY = 3+2N. Use separate output isolation and coordinated power. Begin at 5/10/20 MHz and qualify 40 MHz; do not infer speed from SoC peak.
- L1: quad half-duplex bulk with four bidirectional data pins, CLK/CS/READY (7 per point-to-point, or 5+2N shared). ESP32-S3 HD slave requires Espressif's specific command/address/dummy/data protocol; no assumption that arbitrary raw quad packets work. Use direction-safe enable logic, turnaround guard, qualified Ioff-rated bidirectional buffer/switch where appropriate, no push-pull contention. Standard SPI baseline remains supported. Start point-to-point. Shared quad branch isolation is more demanding than isolated MISO.
- L2: independent inter-tile links, master/slave selection fixed; PIO+DMA or native SPI. One lane for command/control, optional quad for bulk. No master conflicts, independent queues, explicit route. No unverified hot-plug.
- L3: independent management I2C/open drain or UART, reset/READY, optional one-driver SYNC. Bus stuck-low and dead tile detection, recoverable fallback. Do not share push-pull READY outputs. Debug SWD is a separate electrical path.
- L4: longer inter-board expansion via qualified differential transceiver, USB host/device appropriate topology, or existing wireless gateway; don't send fast single-ended quad over arbitrary long leads.

Profile mapping choices: (A) external S3 coordinator remains global master; RP memory service is selected slave with PIO/native implementation, private S3 pair retained; latency/goodput constrained by global scheduling. (B) M is global SPI master of its selected S3 worker segment; S3 slave retains second GP-SPI for private pair; routing external coordinator via separate M uplink. (C) local point-to-point memory port replaces private pair on affected S3s; explicit alternate profile, not transparent compatibility. Benchmark A/B first, C only where it benefits workload. Existing protocol/service manifests must encode actual host and link role; no multiple masters on one shared clock/data plane. Cross-bank transfers consume both source and destination links and routing buffers. Independent AUX, local and management concurrency is an experimental test, not guarantee.

### 6.2 Illustrative GPIO and PIO budgets (not pin assignments)

RP2350A has 30 GP GPIO separate from dedicated QSPI and native SWD/USB pads. Reserve pins needed for chosen QMI CS1, alternate roles and recovery. For a memory tile with four S3s on shared FD segment: 11 pins, 7 for one quad uplink, 2 management, 1 SYNC, 1 CS1 if F1 = 22 (8 spare before other features). Quad S3 segment: 13 + 7 + 2 + 1 + 1 = 24 (6 spare). Two quad peer links plus four-S3 quad segment: 13+14+2+1+1=31 >30; change profile (narrower peer links, fewer clients, qualified selection mux, external gateway). For six direct quad S3 clients: 17 + 7 + 2 + 1 + 1 = 28, only 2 spare before additional controls; not a freeze. Decoder/mux saves pins only with safe one-hot inactive selection, settled inputs and documented fault behaviour.

AUX example: two quad tile links (14), individually driven SWD pairs (4 GPIO), two RUN/reset controls (2), 4-bit SD CLK/CMD/DAT0..3 (6), I2C (2), one SYNC (1) = 29 GPIO. This leaves one spare and no generous expansion, card-detect or miscellaneous controls. Native USB/boot QSPI pads do not cost bank-0 pins but VBUS/power and recovery controls may. Choose mode profiles (SD x1 or DNP, shared selected SWD, narrower links, external expander for low-speed controls, or alternate AUX RP2350B as future separately approved deviation); do not silently substitute B on the requested A board. Individually tabulate per-net GPIO mux, PIO block/instruction-memory use, state-machine count, DREQ/DMA allocations and IRQ/CPU ownership; PIO contiguity and instruction sharing can constrain use even with free pins. Keep QMI on native hardware and test DMA access/contention. Every tile needs adequate SRAM headroom for code, stack, bounded buffers, descriptors, cache policy and dual-core queues; 520 KiB is nominal, not available heap.

For S3, use the exact SuperMini exposed GPIO manifest, reserve straps, flash/PSRAM, USB and LED/button functions. Existing P0 FD global + private + management consumes ~12 GPIO; quad replacement can consume more. Some clone variants may not support desired pins. Use protected fewer-node/leader profiles rather than unsafe strap usage. No assumed arbitrary breakout speed.

### 6.3 Quantitative targets

Raw quad SDR peak = f_MHz*4/8 MB/s. At proposed 75 MHz QMI one tile is 37.5 MB/s, two 75 MB/s, four 150 MB/s aggregate (decimal MB/s), before command/refresh/cache/contention. 40 MHz quad link is 20 MB/s raw one-way and standard 40 MHz SPI is 5 MB/s in each direction under ideal FD. For a 4 KiB request at 20 MB/s raw, serialization alone is about 205 us, plus headers/READY/turnaround/processing. A shared segment's ceiling is aggregate for all its clients, not per S3; six equal saturated clients on one 20 MB/s raw segment average at most 3.33 MB/s each before overhead. Across AUX two 20 MB/s directions cannot imply 40 MB/s for a single flow; read+forward, direction changes and buffering must be measured. Effective transfer limited by slowest leg and scheduling. Report actual one-/two-way accepted payload, tail latency, fairness, CPU, energy, SRAM, QMI and end-to-end goodput separately. Use independent tests and physically qualified lower profiles rather than chasing theoretical limits.

## 7. Mechanical, power and manufacturing

Reuse hierarchical KiCad sheets: M tile; AUX flash/reset/USB; isolation/selection and READY; per-group S3 interface; optional inter-tile link; management; power entry, current limit/reverse-block, rails and measurements; SWD/programming; microSD optional; connector and mechanics. Common part library and exact symbol-to-footprint review, board profile manifests and firmware pin maps. Separate project directories per board under hardware/rp2350/ with README, .kicad_pro/.kicad_sch/.kicad_pcb, BOM, net graph, 3D/assembly drawing, fabrication outputs once qualified; ensure KiCad version pinned. No generated-only diagram masquerading as editable design. Portable native source, not vendor lock-in. Avoid autoroute without reviewed high-speed paths.

Start four-layer reference stack (signal / solid GND / power or signal / signal with returns), compare two-layer only if return paths and routing permit; dense quad may justify more layers. Keep QMI traces local, compact, referenced, length/skew and SI constraints based on command timing; no long stubs. Place decoupling close, correct exposed-pad land/paste/thermal vias per datasheet/assembly rules, regulator loop short, controlled USB differential geometry, SD ESD/power switching, safe connector mating and labels. Design testpoint access in stacked state, including thermal spine isolation/clearance. Use 3D/dimension stack-up, board samples, connector insertion force, remove-one-board service test; no copper contact with PCB nets or RF antenna. No hot plug until inrush, Ioff and sequencing proved.

Start with current-limited 5 V at verified S3 board input, separate protected 3.3/1.8/core domains. Never parallel local regulator outputs or backfeed USB/VBUS. Establish actual S3 lot power, RP/PSRAM per-tile current at workload, rail surge/inrush and regulator derating; measured thermal map and branch margins set maximum population. Provide bulk/decoupling, independent reset and power isolation where required, proper return conductors, power entry rating, protection and safe disconnect. Compare stock local S3 regulation with externally regulated 3V3 only after board tracing and isolation. Preserve insulated rear-via copper comb/spine research with S3 antenna keepout. Scope nearest/farthest clocks, levels, timing and rail ripple at simultaneous load and resets; do not permanently assemble before passing reversible prototypes.

Manufacturing: LCSC source ledger with MPN, package/footprint, ratings, source/revision, tier/currency/date; JLC inventory/assembly status/part class and substitution separately checked. Report total landed estimate including PCB stack, assembly setup, stencil, feeder/extended parts, connectors, regulation, flash, isolation, passives, mechanical hardware, freight/tax; separate hand-assembled and SMT scenarios. Require ERC, DRC, netlist comparison, pin orientation, footprint/paste/polarity, 3D clearance, Gerber/drill preview, CPL rotation and BOM reconciliation with exact revision. Fabrication package draft only until explicit owner approval; never place an order.

## 8. Economics and design selection

Illustrative distributor tier (10+ units, retrieved listings, not live checkout/quote): RP2350A $1.2107, APS6404L $1.7802. Source links above; stock may change. Principal silicon only, excludes NOR, power, connectors, isolation, PCB/assembly and S3s.

| Design | RP cores | Nominal SRAM | PIO SM | DMA | Raw QMI @75 MHz | Silicon subtotal USD |
|---|---:|---:|---:|---:|---:|---:|
| 3x2350Aux HAT | 6 | 1560 KiB | 36 | 48 | 75 MB/s | $7.19 |
| 3x2350Aux DevBase | 6 | 1560 KiB | 36 | 48 | 75 MB/s | $7.19 |
| 2x2350Aw2xPSRAM | 4 | 1040 KiB | 24 | 32 | 75 MB/s | $5.98 |
| 4x2350Aw4xPSRAM | 8 | 2080 KiB | 48 | 64 | 150 MB/s | $11.96 |

At owner-quoted £3/S3, four or eight compute boards cost £12/£24 separately before supervisor and mechanical/power cost. Do not mix USD and GBP totals without current conversion. AUX premium is one MCU plus its support circuitry, not free. Compare replicated native QMI against RP2040 dual-channel translated PIO design for real goodput, power, cost per useful MB/s, recoverability, pin use, firmware complexity, useful compute and physical area. DevBase likely largest and most instrumentable; HAT likely best full-feature stack; dual cheapest and simpler local fabric; quad best nominal memory density and concurrent local channels. These are hypotheses, not rankings from measurements. Preserve all four rather than prematurely collapsing them into one.

## 9. Delivery boundaries

See [qualification and mission plan](RP2350-BOARD-QUALIFICATION.md). Every design has its own issue and candidate PR. Shared tile and runtime use [#4](https://github.com/techrote/espluster/issues/4) and [#9](https://github.com/techrote/espluster/issues/9); programme tracks [#3](https://github.com/techrote/espluster/issues/3).

Open decisions before electrical freeze: exact S3 board sample and pin map; 3x2350Aux interpretation; boot profile for each board; exact voltage/PSRAM timing and ROM probe/recovery; flash part; group count/selection/isolation and GPIO/PIO/DMA allocations; direct vs AUX vs external routing; SD/USB/expansion priority; rail and thermal budgets; dimensions/connectors/layer stack; available bench/programmer; verified JLC stock/assembly and costs. Host tests can precede hardware but all physical gates are HOLD until witnessed. No automatic flash, manufacture, purchase, release, merge of prior hardware or irreversible assembly.
