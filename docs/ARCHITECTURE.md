# ESPluster architecture and topology

Status: proposed design baseline, 2026-11-30. See [qualification](QUALIFICATION.md) for admission gates. No topology has been physically validated.

## 1. Requirements and decisions

- Use readily available inexpensive development boards; avoid a custom PCB for initial proof of concept. Rigid short point-to-point interconnects and a stacked copper-cooled physical form are design goals, not reasons to waive electrical checks.
- Prefer S3 for homogeneous compute nodes, C3 OLED for independent management, and CYD for visualisation/control. Retain C3, C6 and H2 as alternative endpoints when their specific peripherals justify them.
- Provide direct coordinator access to each default worker, independent private links within pairs, bounded memory/traffic and recoverable failures. Keep radios off on wired workers unless a test specifically requires them.
- Treat every node as independent memory and execution, with explicit messages and data ownership. No coherent memory, transparent remote pointer dereferencing or automatic speedup.
- Use removable, independently qualified bricks; start with two nodes, progress to four and then eight workers. Larger systems are multiple bricks, not one unbounded bus.
- Retain a cheap reversible alternative if dual SPI pinout, DMA or power qualification fails.

## 2. Preferred two-level fabric (P0)

One external S3 coordinator is SPI master for the global full-duplex bus. Each of N workers (N even) uses SPI2 as a global slave. Each pair uses SPI3 independently: even slot is private master, odd slot is private slave. The roles are static in the initial build, with unique IDs provisioned over USB. Physical A/B wiring uses the same local signal order and identical board orientation; direction changes in firmware. The coordinator may run jobs opportunistically but is not counted in worker performance claims.

```mermaid
flowchart TD
    CYD[CYD / PC / instrument] --- G[S3 coordinator]
    G --- B[Global SPI: CLK MOSI MISO plus CS and READY]
    B --- A[S3 slot 0]
    B --- C[S3 slot 1]
    B --- D[S3 slot 2]
    B --- E[S3 slot 3]
    A <-->|Private SPI 0| C
    D <-->|Private SPI 1| E
    A --- M[Independent management I2C]
    C --- M
    D --- M
    E --- M
    G --- M
    M --- O[C3 OLED supervisor]
```

Global transactions are serialized; each local pair can transfer concurrently with the global fabric and other pairs, subject to DMA, memory and CPU contention. Global master owns all CS and clocks; slaves do not initiate SPI clocks. The coordinator polls ready targets fairly, or uses independently wired READY notifications. Peer-to-peer cross-pair traffic is brokered explicitly via coordinator buffers: one transfer to read, another to write. A worker may receive new global jobs while exchanging intermediate data privately; ownership and synchronization are explicit. No broadcast CS on a bidirectional bus; broadcast is repeated unicast in P0.

Global SPI2 and private SPI3 are candidate bindings, not a verified board configuration. Confirm driver host IDs, actual exposed pins and concurrent allocations; swap if necessary. The external master can exhaust GPIO/CS with eight targets: direct selection requires N CS outputs and potentially N READY inputs as well as three shared signals. Address decoder or input multiplexer/expander is a later qualified option. An alternative is two smaller global segments with independent masters or a second coordinator; do not silently assume this fits the dual-SPI budget.

## 3. Topology portfolio

| ID | Topology | Benefits | Cost / weaknesses |
|---|---|---|---|
| P0 | Global SPI to every S3 + private SPI per pair | Direct access, simple centralized dispatch, local parallel bandwidth | Shared bus bottleneck, CS/READY routing, contention risk |
| P1 | Global SPI to S3 pair leaders only, each leading a private S3 or C3 | Half the bus loads/selects; satellite can have one SPI | Leader forwards satellite results; leader failure isolates pair |
| P2 | Independent SPI links between every adjacent S3 | N−1 links, nearest-neighbour workloads, short signals | Two controllers per interior node; distant traffic consumes relay CPU and latency; partition on failure |
| P3 | Global SPI + private I2S or UART on C3 pairs | Cheap homogeneous single-SPI nodes, DMA streaming possible | One CPU core, lower private throughput, limited pins and DMA |
| P4 | Single shared SPI bus with no private links | Minimal baseline; isolates complexity | Fixed aggregate bandwidth, no direct private traffic |
| P5 | UART chain/ring or I2S pipeline | Very little segmented wiring, local bandwidth | Store/forward, fixed stream format or packet routing; chain failure |
| P6 | I2C, CAN/TWAI or RS-485 shared network | Control, diagnostics, or robust longer cable | Low throughput or transceivers and arbitration |
| P7 | USB host/hub, Wi-Fi/ESP-NOW/BLE | Removable nodes, longer separation, no high-speed bare wires | Host/protocol/RF overhead, jitter, shared airtime |
| P8 | S3 LCD/CAM parallel or C6 PARLIO/SDIO | Experimental wide data paths | Pin count, asymmetry, custom protocol, compatibility |
| P9 | Local HD dual/quad SPI | Potential higher unidirectional bulk bandwidth | More pins, direction turnaround and hardware protocol; not a transparent full-duplex upgrade |

For P2, segment alternating groups of five wires (CLK, MOSI, MISO, CS, READY) on either board edge; interior node is master on one and slave on the other. Power/GND rails remain continuous. For P1, only pair leaders are on the backbone; a satellite retains spare SPI if S3. C3 cannot act as a transparent two-GP-SPI bridge; I2S or UART is a real alternative, not bit-banged SPI at assumed hardware speed. For P5 a bidirectional UART chain uses two UARTs per interior node; alternate pin assignments allow straight vertical wires. I2S pipeline shares BCLK/WS from exactly one clock source, with separate DOUT-to-DIN segments.

## 4. Scaling and failure domains

Compare one pair, four workers (two pairs), eight workers (four pairs) and optional sixteen-worker experiments. Scale out by independent bricks before scaling up bus length. A coordinator failure interrupts global scheduling; a private pair failure may degrade local work without necessarily disabling the other member's global reachability. A stuck output or short on the shared fabric can disable the whole brick despite logically independent nodes. Containment requires MISO isolation and reset-safe selectors; full electrical isolation may require branch switches, power switches or a removable connector. I2C can also be held low by a failed participant. Do not call the system fault-tolerant without injection tests.

For longer distances between bricks, use differential RS-485 (custom framing) or CAN/TWAI (control traffic), wired Ethernet through an appropriate external interface when justified, USB to a PC, or Wi-Fi/ESP-NOW. Keep single-ended fast SPI within a short qualified brick; never route arbitrary metre-long SPI using bare wire. Each brick presents one service endpoint, local scheduling and a capability manifest. Inter-brick jobs should be coarse and minimize transfer. Begin with gateway radio on one node, wired workers' radios off. Wireless alternatives (including BLE) remain valuable for CYD companions and cable-free clusters; measure real goodput, latency, loss and RF coexistence separately. Wired data plane is preferred for this stack; no change to external projects' independent wireless priorities is implied.

## 5. Workload mapping and locality

- Embarrassingly parallel integer/FP tasks: send input seed/parameters, compute locally, gather small results. Establish basic scaling first.
- DSP: pair oscillator/filter or FFT/analysis stages. Prefer private I2S for common sample clocks when needed, or private SPI with explicit sample indices and buffering.
- Cellular automata and spatial simulation: transfer boundary halos; compare P0/P2, keeping neighbour chunks local.
- Interactive CYD: offload long-running rendering preparation or numeric jobs, keep touch/UI responsive; stream compact telemetry or tiles, not arbitrary full-frame pixels by default.
- Sensors: low-rate telemetry over management only when it cannot interfere with health checks; bulk acquisition over data plane.
- Global reductions and all-to-all traffic stress the coordinator; measure saturation and choose fewer larger jobs.

CYD must retain its display/touch/SD interfaces; exact ESP32-2432S028R revision and spare pins must be inventoried. Begin with USB/UART or gateway Wi-Fi, not a claim that spare CYD SPI can drive an entire brick. Candidate companion projects are [cyd-SYNTH-VIBEWARE](https://github.com/techrote/cyd-SYNTH-VIBEWARE), [FM-1-VIBEWARE](https://github.com/techrote/FM-1-VIBEWARE), [FM-1-CYDaux](https://github.com/techrote/FM-1-CYDaux) and [cyd-diviner](https://github.com/techrote/cyd-diviner). These are prospective integrations; no code/API compatibility is established here.

## 6. Procurement and baseline comparison

Prices supplied by owner on 2026-11-30, not live shopping data. Main CPU cores only; SRAM nominal, not heap, and not pooled. S3 has vector/FP capabilities useful for DSP; C3 has no comparable hardware FPU. C6 LP core is not equivalent to an application core.

| Board | Price | Main cores / max nominal clock | SRAM | GP-SPI | Intended role |
|---|---:|---|---:|---:|---|
| C3 | £1.60 | 1 RISC-V / 160 MHz | 400 KiB | 1 | Cheap worker/peripheral |
| C3 tiny OLED | £2.66 | same as C3 | 400 KiB | 1 | Cluster status end cap |
| C6 | £3 | 1 main RISC-V / 160 MHz | 512 KiB HP SRAM | 1 | Wi-Fi 6/802.15.4, PARLIO/SDIO research |
| H2 | £2.80 | 1 RISC-V / 96 MHz | 320 KiB | 1 | BLE/802.15.4, no Wi-Fi |
| S3 | £3 | 2 LX7 / 240 MHz each | 512 KiB | 2 | Main compute and fabric coordinator |

| Eight-worker arrangement | Workers only | Cores | Nominal distributed SRAM |
|---|---:|---:|---:|
| 8 C3 | £12.80 | 8 | 3,200 KiB |
| 4 S3 + 4 C3 | £18.40 | 12 | 3,648 KiB |
| 8 S3 | £24.00 | 16 | 4,096 KiB |

Add £2.66 for supervisor, £3 for separate S3 coordinator, and the true cost of power, wires, buffering, mounting and CYD. Thus a standard eight-worker brick is £29.66 in boards before accessories. Suggested purchasing direction (not an order): S3 in bulk after a small sample passes, one OLED C3 per brick plus spare, handful of CYDs. Example inventory 32 S3 workers + 4 S3 coordinators + 5 C3 OLED = £121.30 excluding CYDs. Some existing S3s may serve as coordinators. No need to buy H2/C6 in quantity for compute.

See [hardware](HARDWARE.md), [interconnects](INTERCONNECTS.md), [protocol](PROTOCOL.md) and [qualification](QUALIFICATION.md).
