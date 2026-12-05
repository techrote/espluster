# CYD-U4-MEM P1: wired single-PSRAM test coupon — HOLD

P1 replaces the provisional placement in [PR #25](https://github.com/techrote/espluster/pull/25)
at `6657a55c2d59aeca9849bb3abc08b567edd5dd3d`. It is a routed, 17 × 13 mm,
two-layer test coupon for one 3.3 V APS6404L-3SQR-SN. It is **not** a plug-in or
stacked U4 adapter. Its solder-wire pads deliberately omit host flash CS and
CLK (U4 pads 1 and 6). J2 carries separate CE and clock; the clock label on the
PCB is K. Host power and ground come only from the verified flash domain.
J1/J2 are bare board pads, not assembly components.

| Top view, title upright | Left, top to bottom | Right, top to bottom |
| --- | --- | --- |
| Coupon pads | CE (J2.1), D1, D2, G | 3V3, D3, K (J2.2), D0 |

Use [connection-contract.json](connection-contract.json) for the full U4 pin
numbers and provisional GPIO assignments. Part data: [AP Memory 3SQR
datasheet](https://www.apmemory.com/en/downloadFiles/032411212009597427),
[Espressif external RAM guidance](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32/api-guides/external-ram.html)
and [supplier PSRAM listing](https://jlcpcb.com/partdetail/APMemory-APS6404L_3SQRSN/C5333729).
The passives are candidate MPNs, not confirmed assembly allocations; review
the effective capacitance under bias and actual stock before any order.

## Verification

Native KiCad 10.0.8: 0 ERC violations; 0 PCB DRC violations, 0 unconnected items
and 0 schematic-to-PCB parity differences with ground plane refilled. These
checks do not validate wire parasitics, pad continuity on the original CYD, or
whether the flash/PSRAM bus and host boot settle safely. The geometry is an
independent wire coupon and has no claim of mating, standoff or enclosure fit.

Run from this directory in KiCad 10 (the optional route generator uses the
native KiCad Python module). To review a change, check the committed board,
not a freshly generated substitute:

```sh
kicad-cli sch export netlist --format kicadxml -o nets.xml CYD-U4-MEM.kicad_sch
kicad-cli sch erc --exit-code-violations -o erc.txt CYD-U4-MEM.kicad_sch
kicad-cli pcb drc --schematic-parity --refill-zones --exit-code-violations --format json -o drc.json CYD-U4-MEM.kicad_pcb
kicad-cli pcb export pos --side front --smd-only --format csv --units mm -o positions.csv CYD-U4-MEM.kicad_pcb
python3 verify_coupon.py nets.xml drc.json positions.csv
```

## Before any order, solder or flash

1. Record the exact CYD silkscreen, module/flash markings and U4 pin-1 orientation.
   With the board unpowered, confirm six contacted nets, confirm pads 1 and 6
   will not be touched, identify GPIO16/17 LED loads and record actual clearance
   and wire length. The candidate GPIO map is not universal.
2. Have a qualified operator verify the flash-domain rail on the unmodified
   device. Do not use this 3.3 V memory on a 1.8 V flash domain. Verify proposed
   startup states, shared bus loading, clock signal quality and reset behaviour
   before committing the module. No separately powered host or RAM.
3. Review actual PCB/assembly files and matching parts in the assembler's
   viewer, including U1 pin 1 and rotation. Then define a stock baseline and
   an owner-controlled 40 MHz memory test. No 80 MHz, board-flash, electrical
   operation, or any physical PASS is claimed here.

At the donor source, [CI 47376620016](https://github.com/techrote/espluster/actions/runs/47376620016)
built both stock and PSRAM40 images; this is compile evidence only and neither
binary is distributed here. CAD P1 does not change firmware.
