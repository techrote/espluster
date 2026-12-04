# PCB-PHYSICAL-IMPLEMENTATION-003 — Rev-A-ELECTRICAL

**DRAFT/HOLD, NOT FOR FABRICATION.** This is the native layout seed lane from a10f71d661c7e0d7a5c7518700438345ec3dd106 (PR #18). It is not an assertion of completed CAD or routing. Native generated outputs and DRC evidence, if present, determine actual progress.

## Physical approach

- 104 × 72 mm diagnostic board, intentionally not direct-mating. Original 23.50 × 18.00 mm owner datum remains untouched. The larger outline is a provisional engineering choice to allow accessible headers, probe access and mounting; it also fits the currently published standard PCBA 70 × 70 mm minimum.
- Two identically oriented RP2350 tiles with QMI facing the adjacent PSRAM. Actual package footprints are loaded from native KiCad 9 libraries; the checked-in MemTile inductor is corrected to the exact vendor land pattern without changing part identity or pad numbering. Exact footprint library file SHA-256 is recorded. Eight existing diagnostic connectors have explicit generic 2.54 mm vertical single-row THT footprints; pin assignments and all component references are unchanged. Generic connector MPN/assembly sourcing is not finished. Header V3V3 is a voltage reference, not permission to tie independently USB-powered workers together.
- Four-layer candidate, 1.6 mm nominal, 1 oz outer/0.5 oz inner, green ENIG. F.Cu components and signals; In1.Cu reserved GND; In2.Cu reserved power distribution (not yet implemented); B.Cu secondary routing. Actual filled ground zone continuity and local connections require native DRC and review. No hidden inner-layer signal cuts.
- Initial routing attempts use 0.15 mm signal copper, 0.15 mm nominal spacing, 0.30 mm edge clearance and 0.30/0.60 mm through vias. QMI, crystal and selected regulator nets are attempted on F.Cu only. No unreviewed via-in-pad process. The bounded router uses native pad geometry and conservative collision screening, but is not a sign-off router. Failed edges remain in the report, not silently counted as connected. Native KiCad DRC and manual correction are required.
- The baseline has testpoint requirements but no dedicated electrical testpoint references. Do not invent new QMI stubs before electrical reconciliation. Existing SWD and connector access is retained; dedicated local rail and signal testpoint layout, exposed-pad thermal/ground connection, actual regulator-loop geometry and rail sizing remain closure items.

## Native reproduction

From hardware/rp2350/dual-cordwood, with KiCad 9 and standard footprint libraries installed:

    kicad-cli sch export netlist --format kicadxml -o /tmp/dual.xml kicad/dual-cordwood.kicad_sch
    python3 tools/check_amem_netlist.py /tmp/dual.xml
    python3 tools/check_fabric_netlist.py /tmp/dual.xml
    /usr/bin/python3 tools/build_pcb_seed.py /tmp/dual.xml --evidence /tmp/pcb-seed
    kicad-cli pcb drc --severity-all --schematic-parity --format json -o /tmp/pcb-seed/drc.json kicad/dual-cordwood.kicad_pcb

The native workflow records the actual installed CAD version, native ERC, native XML, actual board, pad graph after native reload, provisional A-SAFE/A-MEM placement data, per-net copper lengths, vias, failed routing attempts, unsuppressed native DRC, plots and hashes. Route-length totals are not SI or QMI skew evidence. The branch-only generated-board commit is a guarded fast-forward and cannot merge main. No A-PG package, production BOM/CPL or Gerbers are emitted before physical engineering closure.

## Manufacturer check — 2026-12-04

- JLCPCB rigid capabilities https://jlcpcb.com/capabilities/pcb-capabilities : 1 oz multilayer trace/space minimum 0.09/0.09 mm, routed edge minimum 0.20 mm, multilayer via hole/diameter minimum 0.15/0.25 mm (preferred larger, quote-dependent), 0.10 mm green mask bridge, PTH annular ring 0.20 mm recommended.
- JLCPCB assembly https://jlcpcb.com/capabilities/pcb-assembly-capabilities : economic single-sided assembly supports 2/4/6 layers, 0402 minimum and 0.4 mm IC pitch. Standard single-board size begins at 70 × 70 mm and requires fiducials/rails; confirm exact process at quote.
- Raspberry Pi https://www.raspberrypi.com/documentation/microcontrollers/microcontroller-chips.html : RP2350A QFN-60 7 × 7 mm; manufacturer package drawing has 0.4 mm pitch and nominal 3.4 × 3.4 mm EP.
- AP Memory https://www.apmemory.com/en/downloadFiles/0324112120g3605268 : exact SN ordering suffix is SOP-8 150 mil. Land-pattern, solder-paste, actual stock and assembly review are still required.

- Abracon exact AOTA-B201610S3R3-101-T drawing https://abracon.com/datasheets/AOTA-B201610S3R3-101-T.pdf (Rev A, 2024-09-13, p. 4): two 1.00 × 1.60 mm pads, 1.00 mm gap. Inherited 0.80 × 1.60 mm pads / 0.70 mm gap corrected locally; Raspberry Pi's reference regulator layout (Hardware design with RP2350, release 3, Figure 4, https://pip-assets.raspberrypi.com/categories/1214-rp2350/documents/RP-008280-DS-2-hardware-design-with-rp2350.pdf?disposition=inline) places the dot on the 1V1 terminal, not LX. The baseline's numbering is reversed from the reference design: pad 1 LX, pad 2 1V1. The local footprint now marks pad 2 and both placement anchors rotate 180 degrees so the output pad is west and LX pad east. This preserves the native netlist. Actual reel rotation and the regulator's exact current-loop/capacitor layout and physical load-transient qualification remain open. No other MemTile lane modified.

Order-time stackup, dielectric thickness, exact passive MPNs and connector selections, QFN paste/EP treatment, JLC rotation mapping and stock are not established. No fabrication or expenditure is authorized. F4–F7 remain HOLD.

## Native run history

- Run 47343653192, KiCad 9.0.9: native ERC 0 violations, native A-MEM/fabric graph checks PASS, schematic PDF exported. PCB generation failed before placement on a SWIG UTF8 argument to LIB_ID.SetLibNickname. Replaced with FOOTPRINT.SetFPIDAsString and explicit equality check. 
- Run 47344274843: native schematic checks passed again; footprint loading proceeded. Placement reached R611, then failed its final actual bounding-box check against C115, despite projected fit. Candidate selection now re-evaluates actual KiCad geometry before acceptance, with a 10 nm tolerance only for numerical tangency of already-expanded placement boxes. No clearance waiver. Fresh native execution required.

## Successor

Reconcile ELECTRICAL-CLOSURE-003 and FIRST-ARTICLE-QUALIFICATION-003 at the common checkpoint; inspect schematic pin-graph changes before rerouting. Review all actual layer plots, rectify all native DRC violations and unconnected items, verify continuous reference and rail sizing, implement qualified test access and EP thermal treatment, then generate source-matched preliminary manufacturing files. Do not promote a generated seed or passing source graph to fabricated-board qualification.
