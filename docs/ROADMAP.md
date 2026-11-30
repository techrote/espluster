# Development roadmap and mission boundaries

This is the plan, not an implementation or scheduled automation. Each mission should deliver a reviewable branch/PR, tests and a handover; do not report physical pass without hardware evidence. Preserve the owner-directed topology and distinguish later proposals from agreed direction.

| Mission | Scope / deliverables | Exit |
|---|---|---|
| ESPLUSTER-BOARD-001 | Identify exact S3/C3 OLED/CYD variants, photos, manifest and safe wiring/power plans. Inventory actual available board count, tools and parts. | Q0 design reviewed; physical unknowns HOLD |
| ESPLUSTER-PROTOCOL-001 | Host-buildable v0 codec, payload schemas, simulator, framing/CRC/golden vectors, bounded credit and fault tests. Pin toolchain. | deterministic host tests, no hardware claim |
| ESPLUSTER-PAIR-001 | Two S3s, reversible point-to-point FD SPI with queued DMA and READY; flash/host tools and logging. Measure rate, direction, CPU and correctness. | Q1–Q2 |
| ESPLUSTER-GLOBAL-001 | Separate coordinator, two protected global slaves; direct CS/READY, MISO buffer/reset design, then four-worker bus. | Q3 |
| ESPLUSTER-DUALFABRIC-001 | Concurrent global and private SPI on each S3; 4 workers/2 pairs + coordinator; locality scheduler, useful workload, bounded pools. | Q4 |
| ESPLUSTER-SUPERVISOR-001 | C3 OLED independent low-speed health bus, status pages, fault reporting, supervised reset circuit and recovery. | Q5 |
| ESPLUSTER-THERMAL-001 | Removable copper comb, current-limited power, rear via coupling, thermal/radio A/B, regulator/power qualification; serviceable frame. | Q6 |
| ESPLUSTER-BRICK-001 | Standard 8 workers/4 pairs + coordinator + OLED, qualified wiring/power/thermal build, long soak, benchmarks and owner guide. | Q7 |
| ESPLUSTER-CYD-001 | Versioned gateway interface, CYD control/status, useful offload demo; serial/wireless alternatives and standalone fallback. | Q8 interface part |
| ESPLUSTER-INTERBRICK-001 | Two bricks, coarse-grained routing and wired differential / Wi-Fi transport comparisons, recovery and scaling. | Q8 |
| ESPLUSTER-ALT-001 | Compare P1 leader-only, P2 chain, C3 SPI+I2S/UART, local HD dual/quad and optional C6 PARLIO/SDIO/S3 parallel. | evidence-backed admission or rejection |

Dependencies: protocol and board inventory may proceed in parallel; actual firmware pin assignment waits for manifest. Pair before shared, shared before dual-fabric, thermal and supervisor before standard brick. CYD protocol/simulator may proceed in parallel with hardware. Alternative transports must not block the baseline. No need to build all experiments to admit the standard architecture. No claim of owner hardware availability, flash authorization, purchase, license or production readiness.

## Initial risk register

| Risk | Impact | Mitigation / decision gate |
|---|---|---|
| Clone pin map or reserved pins fail 12-GPIO budget | High | Q0 board profile, switch P1/P3 or alternate board |
| Global MISO contention/reset/backfeed | High | Q3 verified hardware isolation; never assume software prevents electrical fault |
| Coordinator CS/READY fan-out | High | Direct 2/4 first; qualified decoder/mux or segmented bus |
| Dual DMA allocations/ISR contention | High | Q4 build/runtime allocation tests and throughput+CPU benchmark |
| Power/regulator thermal bottleneck | High | Q1/Q6 measured current, separate 3V3 only if safe |
| Copper detunes RF or shorts PCB | High | Removable insulated pad, antenna-clear gateway, isolation/RF A/B |
| Rigid assembly difficult to repair | Medium | modular removable two/four-board assemblies |
| Global bus saturation | High | locality, coarse jobs, P1 or multi-brick scaling |
| Management bus stalled by failed worker | Medium | bounded timeout, segmentation/recovery; fallback independent UART |
| Unreliable higher SPI clocks | Medium | frequency sweep with scope; lower admitted profile |
| Timing jitter and missed DSP deadlines | High | explicit deadlines, separate streaming alternative, measured tails |
| No bench equipment or physical access | High | honest HOLD; produce host tools and reproducible owner guide |

## Implementation and evidence policy

Use ESP-IDF and portable C/C++ as initial candidate (exact version pinned before coding), host-side Python or equivalent for deterministic evaluation. Add CI for protocol tests, bounds, target builds, style and documentation links; do not add CI success as physical acceptance. No credentials in source, no automatic firmware flashing or irreversible actions without owner approval. On each PR state exact source head, assumptions, scope, tests, physical HOLDs, rejected alternatives and next action. Keep independent transport adapters; avoid duplicating core job protocol. Use one active integration lane per mission and avoid conflicting hardware profiles. Preserve negative results and safe fallback clock/profile. Documentation changes can refine provisional targets; explicit justification required for relaxing acceptance gates.

**Immediate next action:** obtain exact board revision/pin inventory and prepare the reversible two-S3 test with current-limited supply. In parallel implement protocol codec, mock transport and deterministic host tests. Do not construct the full copper stack until the two-board and protected global tests establish the basic feasibility.

See [qualification](QUALIFICATION.md), [architecture](ARCHITECTURE.md) and [hardware](HARDWARE.md).

## RP2350A native-QMI infrastructure portfolio (parallel successor lane)

Owner-directed programme [#3](https://github.com/techrote/espluster/issues/3), distinct from the original P0 S3-only baseline and Draft/HOLD RP2040 RAMserver PRs #1/#2. See [full family design](RP2350-BOARD-FAMILY.md) and [mission/qualification gates](RP2350-BOARD-QUALIFICATION.md).

| Mission | Purpose | Dependency |
|---|---|---|
| [MEMTILE-001 #4](https://github.com/techrote/espluster/issues/4) | One RP2350A per APS6404L 8 MiB, native QMI, common reusable electrical tile, boot and source evidence | exact datasheets and board manifest |
| [FABRIC-RUNTIME-001 #9](https://github.com/techrote/espluster/issues/9) | Common protocol, host reference, firmware and evaluator | baseline protocol; parallel to tile |
| [AUX-DEVBASE-001 #5](https://github.com/techrote/espluster/issues/5) | 3x2350Aux, 2+1, open-layout breakout board, first instrumented prototype | tile candidate; owner-approved physical test |
| [AUX-HAT-001 #6](https://github.com/techrote/espluster/issues/6) | 3x2350Aux, compact S3 cordwood HAT | shared tile and DevBase evidence; actual mechanics |
| [DUAL-CORDWOOD-001 #7](https://github.com/techrote/espluster/issues/7) | 2x2350Aw2xPSRAM, no AUX, 16 MiB | common and dual concurrent evidence |
| [QUAD-CORDWOOD-001 #8](https://github.com/techrote/espluster/issues/8) | 4x2350Aw4xPSRAM, no AUX, 32 MiB | dual evidence, scale power/pin/mechanical proof |

All design tasks may proceed to reviewable plans in parallel; electrical/layout/fabrication/physical gates remain evidence-dependent. Each board gets a separate PR and exact profile. No manufacturing, flashing, OTP, merge of hardware candidates or physical pass implied. Use DevBase to de-risk boot, voltage, QMI and data fabric before compact designs. No claim that generic S3 pinout, theoretical bandwidth or arbitrary form-factor cabling is qualified.
