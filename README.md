# ESPluster

A research and engineering programme for inexpensive, physically compact, wired and wireless ESP32 compute clusters. The primary hardware concept is a deck-of-cards stack of ESP32-S3 SuperMini boards, linked by short rigid copper signal wires, cooled through their rear thermal-via regions by an electrically insulated copper comb/spine, and organised into independently communicating compute pairs.

**Status (2026-12-01): Draft/HOLD. The dual-RP2350 programme includes firmware builds, deterministic host tests and native schematic checks. Physical board qualification, measured device performance and fabrication release remain outstanding.** All clock rates, throughput goals, GPIO allocations and thermal/power assumptions must be validated on the actual board revisions before permanent assembly.

## Reference architecture

- **Compute:** ESP32-S3 (dual LX7, two application SPI controllers); prefer homogeneous S3 pairs.
- **Global fabric:** one coordinator-controlled full-duplex SPI bus per brick, direct access to all admitted members; dedicated CS/READY initially, protected shared MISO.
- **Local fabric:** independent point-to-point SPI between members of each pair, ideally faster than the backbone. No pair forwards other pairs' traffic in the default topology.
- **Management:** independent low-speed bus and C3 with tiny OLED for health, diagnostics and optional supervised reset. Never rely on a stalled data plane for diagnosis.
- **Control surface:** CYD (ESP32-2432S028R family), loosely coupled to the coordinator over a qualified serial or wireless transport; standalone operation remains possible.
- **Scale-out:** multiple independent 4–8-board bricks rather than an unlimited single shared bus. Connect coordinators via appropriate wired or wireless transport.

```text
                   CYD / PC / instrument
                            |
                     Stack coordinator
                            |
    global SPI (selected targets; single master, isolated MISO)
        +---------+---------+---------+---------+
        |         |         |         |         ...
        S3 A <==> S3 B     S3 C <==> S3 D
           private SPI        private SPI
        |         |         |         |
    independent management bus ------ C3 OLED supervisor

    common power distribution; separate insulated copper thermal spine
```

The coordinator is initially a separate S3, not silently counted as a ninth worker or assumed to have unlimited GPIO. A four-worker bring-up is the first shared-bus build; eight workers is a proposed standard brick after qualification. Direct all-node global attachment is preferred for reachability. Pair-leader-only attachment is a documented alternative if pin count or loading dominates.

## Documentation

| Document | Purpose |
|---|---|
| [Architecture and topology](docs/ARCHITECTURE.md) | Decisions, alternative layouts, inter-brick links, scaling and failure domains |
| [Hardware construction](docs/HARDWARE.md) | Cordwood wiring, pin constraints, power, thermal and RF design, BOM |
| [Interconnect engineering](docs/INTERCONNECTS.md) | SPI, UART, I2S, I2C, differential buses, USB, bandwidth and CPU models |
| [Protocol and runtime](docs/PROTOCOL.md) | Framing, flow control, scheduling, DMA, fault recovery, management |
| [Qualification](docs/QUALIFICATION.md) | Measurable acceptance gates, physical experiments, evidence schema |
| [Roadmap](docs/ROADMAP.md) | Incremental build sequence, deliverables, admission and risks |
| [References](docs/REFERENCES.md) | Vendor sources, scope and evidence discipline |

## Initial economics

Owner-quoted deal prices, not verified live offers: S3 £3; C3 £1.60; C3 OLED £2.66; C6 £3; H2 £2.80. Four/eight/sixteen S3 workers plus one OLED supervisor cost £14.66/£26.66/£50.66 before coordinator, CYD, electrical protection, power and mechanical materials. Add £3 for a dedicated S3 coordinator. Prioritise S3s; a few OLED C3s and CYDs are instrumentation and interface devices rather than default compute nodes. Confirm exact variants before buying in bulk.

## Intended workloads

Distributed DSP/synthesis, independent job batches, spatially local simulation, signal acquisition and CYD-assisted interactive compute. This is explicit message passing between separate address spaces, not shared-memory SMP. Speedup, useful work per joule, sustained thermal behaviour and deadlines matter more than aggregate clock arithmetic.

Start with one removable two-board pair and the qualification plan. Do not permanently epoxy or solder a large stack until power, temperature, signal integrity, boot/reset isolation and sustained concurrent DMA have passed on the intended board revision. No licence, release, production readiness or external project changes are implied by this baseline.

## RP2350A infrastructure PCB family

Owner-directed four-board development programme (2026-11-30): [family architecture and hardware plan](docs/RP2350-BOARD-FAMILY.md), [implementation and qualification plan](docs/RP2350-BOARD-QUALIFICATION.md), [programme issue #3](https://github.com/techrote/espluster/issues/3). Four distinct boards: **3x2350Aux-HAT** (cordwood end cap), **3x2350Aux-DEVBASE** (arbitrary S3 layout and breakouts), **2x2350Aw2xPSRAM-CORDWOOD**, and **4x2350Aw4xPSRAM-CORDWOOD**. Triple variants are two native-QMI 8 MiB memory controllers + one AUX RP2350A; dual/quad variants omit AUX. S3 SuperMinis remain the principal compute population. DevBase is the proposed first instrumented PCB. All hardware variants remain Draft/HOLD; baseline P0 and RP2040 PRs #1/#2 are preserved. No manufacturing or physical qualification implied.


## Dual-RP2350 stateful compute programme

The active [RENAISSANCE-001 mission](docs/dual-rp2350-compute-renaissance-001/README.md) continues the `2x2350Aw2xPSRAM-CORDWOOD` substrate with bounded memory services, resident kernels, RP2350 and ESP32-S3 firmware, deterministic workload models, and a corrected editable KiCad schematic. Its recommended first machine is two independently owned stateful compute tiles for S3 clients. [Draft PR #17](https://github.com/techrote/espluster/pull/17) carries the implementation and exact validation checkpoints.

The mission documents distinguish compiled software and source checks from physical evidence. There is no routed PCB or fabrication package, and electrical, PSRAM, transport, thermal and sustained-performance qualification remain open.
