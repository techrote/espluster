# B0 electrical capture and placement — HOLD
This is the PCB-002 successor to A0 PR #1, not a manufacturing release. A0's global 1.8 V IOVDD is superseded for B0. Use the B0 board definition only. Never flash the A0 destructive profile on B0: the A0 code selects 1.8 V GPIO thresholds on a 3.3 V board.

## Files
- b0.kicad_sch and b0.kicad_sym: editable legacy KiCad schematic, all physical component pins captured from design.json. Open in KiCad and save as modern format if desired.
- design.json: canonical connectivity, footprint identifiers and placement. net-connections.csv / gpio.csv / BOM / placement CSV are generated from same data. Placement-preview.svg is a schematic placement study, not PCB render.
- build_board.py: actual KiCad pcbnew placement using installed official footprints; writes .kicad_pcb and DSN. Imports Specctra route if produced, preserves design revision. No fabrication exports.
- CI: generate KiCad board, compare schematic export with canonical connectivity, capture ERC/DRC and attempted router output, upload editable artifacts. Fail on unresolved check, do not waive errors. No purchase or physical flashing.

## Safety
Bench regulated 3.3 V only, no 5 V or USB VBUS feed. Keep memory/client/management arm headers OPEN by default. Pulls establish CE high on both voltage domains, CLK low, memory direction even high and odd low. Enable only after power checks, cold power-up, verified GPIO directions and scope; do not assert client select while port disarmed. Each remote reference is a distinct VIO rail and must not be connected to board V3V3. Ground first; no hot plug admission. USB 27-ohm resistors DNP; bench USB is not compliant/qualified, SWD 3.3 V primary. Do not enable optional USB until separately reviewed for VBUS detect and ESD. See docs/RAMSERVER-PCB-002.md.


The legacy .sch and .lib remain historical migration inputs; use the modern schematic and local symbol library. KiCad 7's CLI rejected the legacy input, and its SWIG footprint-ID setter rejects Python strings; the board generator restores exact library identifiers on serialization and reloads the board before parity verification.
