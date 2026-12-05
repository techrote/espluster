# MT-A0 isolated tile: routed first article

**Native CAD closed; order and power HOLD.** This is the 43 × 58 mm,
four-layer, standalone single-RP2350A and single-PSRAM F0 board on PR #10.
It is not the switched-rail F0-PG circuit and is not the separate CYD U4 add-on.

Open [the KiCad project](../memtile-carrier.kicad_pro) in KiCad 10. The
[previous checkpoint](https://github.com/techrote/espluster/commit/846107ae0e409e12c5a2e3c5a1c57784a1dad3be)
had 120 open items. The new revision routes the remaining power, oscillator,
reset and isolation control, GPIO and debug connections. It preserves the
memory-bus copper and the seven bias branches. C20 is the local 1 µF U2 bypass.
In1 carries ground (no signal tracks); In2 carries the 3.3 V plane with
controlled routing detours for RUN and ten GPIO nets. As-built loop impedance,
return current around antipads and supply excursions are not established.

## Design verification

Native KiCad 10.0.8, with zones refilled:

- Both A0 and F0-PG schematics: zero ERC findings. The PCBA here is A0 only.
- A0: zero PCB rule findings, zero opens and zero schematic/PCB parity issues.
- The independent checker compares all 211 native pad-net bindings and
  confirms the 12 memory segments, seven bias branches and six debug/control
  paths in the actual copper. DRC is necessary, not analog validation.
- [Candidate assembly ledger](assembly-parts-candidate.csv) covers all 46
  footprints. First-stage BOM/CPL contains 40 top-side parts. U2 is DNP; C20 and
  four through-hole headers are hand-fit. C20 accepts one 0603, 0805 or 1206
  low-ESR 1 µF ceramic. Choose a part with adequate effective capacitance
  at 1.8 V. Fit C20 before fitting and operating U2.

Replay with `bash first-article/replay.sh /absolute/new-evidence-directory`.
That reads the committed KiCad PCB; it does not silently substitute a board.
Use `bash first-article/export_review.sh /absolute/new-review-directory`
to regenerate native Gerber/drill, BOM and placement-review data. The export
fails closed on a CAD error, open item, parity discrepancy, or BOM/CPL mismatch.
No files are submitted to any service.

[closure-witness.json](closure-witness.json) records routing actions, not a
simulation. To regenerate an independent candidate from the prior PR commit,
materialize its exact PCB locally and run `close_layout.py old.kicad_pcb
candidate.kicad_pcb route-witness.json` using the KiCad 10 native Python module,
NumPy and a C++17 compiler. If this differs from checked-in copper, treat it
as a new design requiring review. The earlier `layout.py` and
`route-witness.json` describe the original corridor seed and are historical.

## Required before order approval

1. **Assembler:** validate standard four-layer stack and review the 0.15 mm
   engineering copper tracks, 0.20 mm default clearance, drilled 0.30 mm
   vias, QFN land and paste geometry, exact tape orientation and pin-1 rotation.
   Confirm **filled and copper-capped via-in-pad**, not tenting, at the U1 EP
   and the local via-in-pad positions in [the fabrication note](FABRICATION-REVIEW.md). Confirm
   enclosure/fixture is suitable for the 43 × 58 mm bench geometry; no mating
   setup is implied.
2. **Sourcing:** confirm an RP2350A A4 lot, exact inductor orientation, oscillator
   part, and the current parts allocation, attrition and total cost via
   assembler review. Catalogue IDs are not guaranteed stock or a quotation.
   No memory substitute, especially a 3.3 V part, is allowed.
3. **Electrical review:** verify the vendor reference buck loop and core
   distribution, the crystal load/loop and effective bypass capacitance,
   the finite analog power/reset envelope and independent fixture. DRC does
   not validate these. The first carried population leaves U2 DNP and ARM
   absent; do not fit RAM or energize/attach/flash until the applicable
   [electrical gates](../ELECTRICAL.md) are reviewed and authorized.
   Warm reset while coupled, brownout, rail failure and CE timing remain
   unproven. F0-PG remains a different electrical HOLD.

References: [Raspberry Pi RP2350 hardware design](https://pip-assets.raspberrypi.com/categories/1214-rp2350/documents/RP-008280-DS-2-hardware-design-with-rp2350.pdf),
[AP Memory exact 1.8 V device listing](https://jlcpcb.com/partdetail/APMemory-APS6404L_SQNSN/C5360304),
[JLCPCB fabrication capabilities](https://jlcpcb.com/capabilities/pcb-capabilities/).
