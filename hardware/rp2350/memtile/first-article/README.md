# MT-A0 isolated tile, first four-layer PCB checkpoint

**Partial routing / HOLD. Do not fabricate, energize, load firmware or arm.**
This is PR #10's single-RP2350A, single-PSRAM, six-line isolated F0 design.
It is not the separate direct-bus F0-PG design. The original QMI bank is not
left intentionally unpowered during normal operation in this topology.

Open [the KiCad project](../memtile-carrier.kicad_pro) in KiCad 10. The editable
PCB contains all 46 placements on a 43 × 58 mm engineering outline, with two
inner layers. In1 is the ground reference; In2 is reserved pending power review.
There are no fabrication or assembly exports. The width and clearance rules are
provisional engineering constraints, not an approved manufacturer's stackup.

## What was implemented and verified

- Input and output switch channels are permuted in matching pairs to fit the
  physical CPU pin order; CS, D1, D2, D0, CLK, and D3 remain isolated from
  the other side until switch enable. No RP2350 or APS6404L pin changes.
  `tile.json`, the native hierarchy and the physical pin ledger agree.
- Routed and independently traced all 12 QMI net segments end to end, including
  all seven signal-side bias branches. CPU-to-switch routes are 5.30–5.83 mm.
  Switch-to-memory routes are 5.39–17.32 mm. The generator's length report is
  in [route-witness.json](route-witness.json); it is geometric, not a timing
  model. Review long bias stubs and the asymmetry with return-current and
  waveform evidence when freezing the board.
- Routed J1 SWCLK, SWDIO, RUN, TX and RX to U1 and the U4 NAND output
  to the U3 switch enable. This does not mean the entire reset/interlock
  network is wired or proven safe.
- C20 is now the memory vendor's 1 µF nominal local bypass rather than
  100 nF; its power leg is routed to U2.8. It still needs its ground return,
  a qualified capacitor, and connection to the upstream 1.8 V rail.
- Native KiCad 10.0.8: both schematics pass ERC (zero findings); the isolated
  board has zero other DRC findings and zero schematic parity findings, **but
  has 120 unconnected items**. The verifier evaluates this as an incomplete
  checkpoint and explicitly refuses a manufacturing interpretation.

Replay using `bash first-article/replay.sh /absolute/new-evidence-directory`
from the MemTile directory. It tests the committed PCB, checks all 211 native
physical pad-net bindings, traces the above routes using a separate connectivity
walk, and checks native ERC, netlist, and DRC. It is a Cad-only check.
Regeneration of engineering copper is optional with KiCad's Python bindings:
`/usr/bin/python3 first-article/layout.py exported-native.xml candidate.kicad_pcb --route lengths.json`.
The output path should be separate from the committed board. Do not treat the
grid router as layout signoff or infer approval from its length estimates.

## Next gate before ordering or powering

1. Finish the protection and power paths first: ARM/RUN/QMI_ENABLE, pulldowns
   and OE pull-up; then the core buck regulator loop, local bypass returns,
   V3V3/V1V8 distribution and ground stitching. Review the exact
   QFN pad, exposed-pad paste/drill geometry and vendor-reference regulator loop.
2. Complete low-speed GPIO fanout and analog/crystal layout. Repeat parity and
   DRC with **zero opens**, review planes and return paths, verify the full
   land-pattern and sourcing ledger (including RP2350 A4).
3. Independent electrical review must still address partial rail failure,
   cold/warm reset, CE timing and ESD/backfeeding on the external interfaces.
   First bench stage, if separately authorized, is isolated and unarmed.
   Use [ELECTRICAL.md](../ELECTRICAL.md) as the safety-gate record; this
   checkpoint did not execute any physical validation.

**F0-PG branch stays on electrical HOLD.** The full datasheet check is in
[the separate domain review](../f0-pg/DOMAIN-QUALIFICATION.md).
