# Rev-A electrical and resource freeze candidate

Status: **implementation candidate / physical HOLD**. This document narrows PR #16 enough to drive the editable KiCad design. It does not supersede MEMTILE #4 physical gates.

## Rev-A decisions

- Default assembled memory variant is **A-MEM**: APS6404L populated and QSPI_IOVDD + PSRAM VDD continuously powered at nominal 1.8 V.
- A-PG is an unimplemented future study. The current schematic/BOM contains no switched regulator or source-selection links; it is not a buildable population.
- No local boot NOR is placed on the QMI bus in the initial electrical article. Rev-A-ELECTRICAL prioritises proving RP2350 + native PSRAM + fabric. Firmware is SRAM/SWD loaded for first bring-up. A later autonomous-boot revision may add a source-proven boot device without destabilising the native memory pair.
- Each tile is independently debuggable/resettable. No AUX and no mandatory external data router.
- Primary brick is four S3 workers: two point-to-point worker ports per tile.
- A narrow M0<->M1 peer link is reserved in the logical/pin budget, but must not compromise the four primary worker ports. If exact Bank0 pin assignment cannot satisfy both safely, peer is a DNP/header/next-spin provision rather than stealing QMI or recovery pins.

## Power-state matrix

| State | RP core/3V3 | QSPI_IOVDD | PSRAM | QMI activity | Admission |
|---|---|---|---|---|---|
| OFF | off | off | off | none only when attached drivers are also off | back-power behaviour remains unqualified |
| A-SAFE debug | on | 1.8 V static | DNP | disabled | first RP/fabric bring-up |
| A-MEM reset/startup | on | 1.8 V static | powered | ROM-era activity unqualified; SRAM firmware idles pads after entry | measure reset/startup before admission |
| A-MEM run | on | 1.8 V static | powered | firmware-controlled | default target |
| A-PG disabled | unimplemented | unimplemented | unimplemented | none defined | FUTURE ONLY |
| A-PG transition/run | unimplemented | unimplemented | unimplemented | none defined | FUTURE ONLY |

The static rail and CE# pull-up do not establish a quiet ROM/startup interval or isolation from a powered external S3. Firmware controls pad isolation only after its SRAM entry point; verify reset, power sequencing and attached-driver states on the actual article.

Only the static source exists in Rev-A. A future switched variant requires its own source review and admission; it cannot be obtained by a firmware flag or by populating nonexistent links.

## Resource budget per RP2350A

Dedicated QSPI pins are consumed by the one local APS6404L and are not counted as Bank0 GPIO.

Bank0 budget target:
- worker 0 point-to-point service: SCK, CS, MOSI, MISO, REQ, READY, STOP, DONE = 8;
- worker 1 point-to-point service = 8;
- peer baseline reserve: TX, RX, CLK, READY = 4;
- management/recovery signalling reserve = 2;
- optional SYNC = 1;
- PG experiment enable/sense = up to 2 when populated;
- leave remaining pins uncommitted until exact RP2350 pin mux/strap/reference review.

The implemented assignment is in `kicad/pinmap-reva.csv`: worker groups GP4–11 and GP12–19; peer GP20–23; GP0–3 and GP24–29 reserved NC. PIO supplies the arbitrary-pin worker SPI clock/data engine. No management UART, SYNC or PG control is implemented. Native XML tests verify the corresponding physical package pins and header ordering.

## Peer transport

Baseline peer is deliberately narrow. One tile is fixed clock owner for a given board revision. TX/RX are independent directions; READY/credit bounds queues. Firmware must tolerate peer absence and reset. Bulk cross-bank copy is staged through bounded SRAM/DMA buffers. Quad peer is explicitly deferred unless measurements show narrow peer is the dominant bottleneck.

## Bring-up sequence

1. Assemble/inspect A-SAFE or equivalent memory-DNP article.
2. Current-limited 3V3; verify core/reference rails, RUN/SWD and fabric idle states.
3. Attach debugger and execute SRAM-only diagnostics.
4. On A-MEM article verify static 1.8 V before QMI access.
5. Initialise QMI at conservative clock and verify command/reset sequence.
6. Destructive PSRAM tests only after explicit diagnostic enable; full address/boundary patterns.
7. Bring up one S3 port, then second, then both tiles concurrently.
8. Exercise peer path independently of local service.
9. Only after A-MEM is stable consider a separately reviewed future A-PG design.

## KiCad exit criteria

Editable schematic must show both tiles explicitly or through a deterministic hierarchy, all supply pins, reference regulator networks, static A-MEM rail, explicit absence of a PG circuit, SWD/RUN, two worker ports/tile, peer provision and test points. KiCad 9 ERC must be zero unreviewed errors/warnings. PCB then requires DRC, actual route-length report, uninterrupted QMI returns, pin-1/CPL review and BOM/netlist consistency before fabrication release.

## Explicit deferrals

Autonomous F1 boot remains strategically desirable, but the current MEMTILE evidence does not justify adding mixed-device QMI/CS1 complexity to this first electrical article. First prove the simplest native memory path. A subsequent Rev-B/self-boot spin can add boot storage after source-backed CS1/ROM behaviour is closed.
