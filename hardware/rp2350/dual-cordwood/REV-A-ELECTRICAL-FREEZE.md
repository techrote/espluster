# Rev-A electrical and resource freeze candidate

Status: **implementation candidate / physical HOLD**. This document narrows PR #16 enough to drive the editable KiCad design. It does not supersede MEMTILE #4 physical gates.

## Rev-A decisions

- Default assembled memory variant is **A-MEM**: APS6404L populated and QSPI_IOVDD + PSRAM VDD continuously powered at nominal 1.8 V.
- A-PG remains an experimental BOM variant only. It is not required for normal operation and is never the first-power configuration.
- No local boot NOR is placed on the QMI bus in the initial electrical article. Rev-A-ELECTRICAL prioritises proving RP2350 + native PSRAM + fabric. Firmware is SRAM/SWD loaded for first bring-up. A later autonomous-boot revision may add a source-proven boot device without destabilising the native memory pair.
- Each tile is independently debuggable/resettable. No AUX and no mandatory external data router.
- Primary brick is four S3 workers: two point-to-point worker ports per tile.
- A narrow M0<->M1 peer link is reserved in the logical/pin budget, but must not compromise the four primary worker ports. If exact Bank0 pin assignment cannot satisfy both safely, peer is a DNP/header/next-spin provision rather than stealing QMI or recovery pins.

## Power-state matrix

| State | RP core/3V3 | QSPI_IOVDD | PSRAM | QMI activity | Admission |
|---|---|---|---|---|---|
| OFF | off | off | off | none | safe target |
| A-SAFE debug | on | 1.8 V static | DNP | disabled | first RP/fabric bring-up |
| A-MEM reset | on | 1.8 V static | powered | held idle until firmware owns QMI | default memory reset |
| A-MEM run | on | 1.8 V static | powered | firmware-controlled | default target |
| A-PG disabled | on | 0 V experimental | 0 V | pads must be proven safe | NOT ADMITTED |
| A-PG transition/run | on | ramp/1.8 V | ramp/powered | constrained by #4 sequence | POST-FAB experiment |

No firmware or BOM combination may accidentally connect both static and switched 1.8-V sources.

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

This is a functional budget, not a pin assignment. KiCad may not proceed to routing until an exact pin table demonstrates legal GPIO functions, boot/reset states and no collision.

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
9. Only after A-MEM is stable consider A-PG experimental population.

## KiCad exit criteria

Editable schematic must show both tiles explicitly or through a deterministic hierarchy, all supply pins, reference regulator networks, static A-MEM rail, mutually-exclusive PG experiment, SWD/RUN, two worker ports/tile, peer provision and test points. KiCad 9 ERC must be zero unreviewed errors/warnings. PCB then requires DRC, actual route-length report, uninterrupted QMI returns, pin-1/CPL review and BOM/netlist consistency before fabrication release.

## Explicit deferrals

Autonomous F1 boot remains strategically desirable, but the current MEMTILE evidence does not justify adding mixed-device QMI/CS1 complexity to this first electrical article. First prove the simplest native memory path. A subsequent Rev-B/self-boot spin can add boot storage after source-backed CS1/ROM behaviour is closed.
