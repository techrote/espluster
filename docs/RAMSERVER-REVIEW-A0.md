# A0 adversarial engineering review — 2026-11-30
Second pass by the implementing assistant, not an independent hardware engineer. No physical qualification, no procurement or fabrication authorization. Scope deliberately distinguishes evidence, model and design intent.

| Check | Finding | Gate |
|---|---|---|
| GPIO | 30 unique GPIO and all package pads in schedules; native SPI0/SPI1 and I2C1 groups fit; GP28 OE logic not captured | provisional PASS budget; schematic HOLD |
| PIO/DMA | one 11-word program per block, one SM and two DMA channels per channel in diagnostic; FIFO bound 1+floor(N/4)+1<=4, RX floor(N/4)+1<=4 for N<=11; shift packing model passes; no target build | model PASS only |
| Memory | standard-grade APS6404L SQN tCEM 8 us; 1 KiB boundary split, SPI-mode initialization and 7 B diagnostic data limit; QPI and warm reset not implemented; no guarantee of 8 us under actual fault | HOLD |
| Voltage | RP2040 1.8 V worst-case loaded VOH 1.24 V versus PSRAM VIH near 1.4 V at nominal rail. Low capacitive load may help but no guaranteed DC margin in cited conditions; verify with manufacturer or select different electrical profile | HOLD, blocks release |
| Boot | ROM starts before application pad threshold selection; flash boot2/ROM at 1.8 V not qualified; no automatic QSPI threshold write from XIP | HOLD |
| Power | 3.3 V external input selected for A0, no 5 V direct input; VREG and LDO assumptions require actual datasheet reference and transient analysis; VBUS/USB protection and power sequence unresolved | HOLD |
| Client | native slave limit 10.416 MHz at 125 MHz; translators candidate, OE and shared-MISO isolation not closed, no hot-plug or dual client driver | HOLD |
| Mechanical | 42 x 30 mm end-card envelope only; no owner clone measurement; no routed PCB | HOLD |
| CAD | editable legacy memory-only sheet not opened in KiCad; whole schematic, exact footprint review, ERC/DRC, actual board, fabrication and CPL missing | HOLD |
| Procurement | LCSC snapshot sufficient 40 selected PSRAM parts, not full BOM, prices and stock snapshots inconsistent; JLC catalogue not actual assembly inventory | HOLD |
| Software | host service and frame model 1,028 checks; diagnostic accounting model separately executed, not PIO execution; no SDK/ARM toolchain, native service, actual S3 client, grant, bounded wire/replay errors | PASS scoped host verification; target HOLD |
| Performance | equation/model only, no scope, current, concurrency, goodput or latency measurements | HOLD |

## Corrected diagnostic bound
Initial performance planning used 12 B/6.144 us. Implementation caps the SPI x1 frame to 11 B/5.632 us (plus CE instruction overhead), 7 payload B, to keep count and all data in the four-word TX FIFO with spare sentinel at exact word boundaries. Explicit push after CE rises produces an extra word when frame length is a multiple of four. No joined FIFO. CPU must not reset/reconfigure selected SM or change clock during transfer. DREQ may stall RX until CE rises without FIFO filling in the modeled transaction. QPI streaming is not safe merely because DMA is enabled; demonstrate deterministic bounded transactions and tCEM even under contention.

## Blockers and next acceptance sequence
1. Verify actual 1.8 V interface-level margins, chip grade, ROM/flash boot compatibility and availability. Re-evaluate 3.3 V memory or translated memory profile against complete PCBA quotes; retain four physical chips. Do not commit principal manufacturing selection before that.
2. Complete full editable KiCad schematic including safe OE/rail isolation and verified pin/footprint mapping. Freeze owner mechanical interface or choose reversible connector. Route actual PCB with reviewed stackup. ERC/DRC and export verification, full in-stock assembly BOM and quote for >=10 boards with attrition, then separate authorization.
3. Run pinned SDK build and inspect generated PIO instructions, memory map, DMA/PIO error behavior. Start safe-idle firmware, then scope CE/SCK with a single cold-start memory and exact ID. Only then enable destructive diagnostic.
4. Implement/qualify bounded QPI mode, dual concurrent DMA and host-service binary protocol, real S3 coordinator example, grants and reset/error/replay semantics. No new SPI host on workers. Run complete staged physical matrix.
5. Recheck all LCSC and JLC stocks and substitutes immediately before any genuine manufacturing export.

No PASS — complete design verification. PASS — host model software verification only. HOLD — target build, manufacturing readiness and physical qualification. Missing implementation is not a fabricated failing physical result. No known hardware failure observed because no hardware tested.
