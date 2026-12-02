# RP2350 dual cordwood — first-article fabrication readiness

**Target:** 2× RP2350A + 2× APS6404L, four-S3 primary fabric, no AUX.  
**Disposition:** pre-fabrication engineering / Draft-HOLD. This distinguishes a manufacturable first article from electrically qualified production hardware.

## Release gates

| Gate | Required evidence | Current |
|---|---|---|
| F1 architecture | exact board role, two autonomous banks, debug/recovery, connector ownership | **PASS / frozen Rev-A** |
| F2 schematic | editable KiCad, exact pin graph, actual population, ERC0 errors/warnings without waivers | Local native source checks PASS; exact committed CI required; final connector/part review open |
| F3 component ledger | exact principal MPNs, DNP/population, complete references and final sourcing |123 engineering references match native XML; final passives/connectors/order stock HOLD |
| F4 layout | 4-layer stack, placement, short QMI, continuous return, decoupling, thermal, test access | **ELECTRICAL FLOORPLAN PASS; routed PCB HOLD; Z mechanics moved to direct-cordwood variant** |
| F5 DRC/manufacturing | KiCad DRC 0 unreviewed violations, JLC capability audit, board outline/fiducials, assembly clearances | NOT YET |
| F6 outputs | Gerber/drill, BOM, CPL, schematic/PCB PDFs, fabrication notes, hashes, exact source commit | NOT YET |
| F7 independent preflight | regenerate outputs in CI; compare source/output hashes; BOM↔CPL↔PCB reference consistency | NOT YET |
| F8 owner release | explicit owner authorization to order first article | HOLD |
| Q1 physical qualification | incoming inspection, current-limited rails, reset/boot, PSRAM/QMI, transport, thermal | POST-FAB HOLD |

## Electrical first-article policy

The existing F0-PG experiment demonstrated ERC closure but did **not** establish that an RP2350 may execute indefinitely with QSPI_IOVDD at 0 V. That is a physical/vendor operating-condition question. For fabrication, do not make the board dependent on that condition.

Rev-A must use an explicit population matrix. The corrected Rev-A source implements only static 1.8 V. Both A-SAFE and A-MEM keep QSPI_IOVDD valid without firmware intervention. A-PG has no schematic, regulator, source-selection links or buildable BOM population in this revision.

| Variant | Purpose | PSRAM | QSPI_IOVDD | Switch experiment |
|---|---|---|---|---|
| A-SAFE | RP2350 + SRAM/SWD/transport bring-up | DNP | continuously valid nominal 1.8 V | absent |
| A-MEM | native PSRAM bring-up | populated | continuously valid nominal 1.8 V | absent |
| A-PG | future separately reviewed study | unimplemented | unimplemented | absent/unimplemented |

A-SAFE/A-MEM must not require firmware to make an out-of-spec rail state safe. Only one static source exists per tile. A future A-PG design requires a separate source/operating-condition review. Assembly notes and accessible PCB measurement pads must expose the actual rail state; the current testpoint list is a requirement, not proof of physical pads.

## PCB constraints

- Four layers. Prefer L1 signals/components, L2 uninterrupted GND, L3 power/slow signals, L4 signals/components; do not split L2 beneath QMI, fabric clock or crystal paths.
- Native QMI RP↔APS6404L is the placement-critical pair. Put PSRAM and 1.8-V decoupling adjacent to the QSPI side of each RP; route CLK/CS/DQ as a compact group over solid GND. Avoid vias/stubs where possible. Do not route high-current switch nodes alongside QMI.
- RP2350 core regulator loop follows manufacturer reference geometry. Inductor and input/output capacitors adjacent to pins; switch-node copper compact.
- Decoupling at every supply group, via-to-plane close to pad. QFN exposed pad grounded with thermal-via pattern compatible with assembly.
- SWD/RUN and rail test pads remain accessible after assembly. At least adjacent GND access for scope probes. QMI pads are measurement-only at their domain voltage.
- Fabric clock/CS/READY and each S3 segment require defined idle bias, source ownership and series-resistor footprint where SI tuning may be needed.
- Board edge/connector/mechanical geometry must come from measured intended S3 SuperMini/cordwood stack before release. If exact mating geometry is not known, use a breakout/header first article rather than fabricate guessed cordwood mechanics.
- Use JLC conservative manufacturing rules rather than absolute minima. Current published rigid capability supports 4-layer controlled impedance, multilayer 0.09/0.09 mm minimum traces/spaces and 0.2 mm edge copper clearance, but Rev-A should target >=0.15 mm where routing allows and >=0.3 mm edge clearance. Exact capability is rechecked at release.
- Economic PCBA supports 2/4/6-layer assembly and 0.4 mm IC pin spacing; standard PCBA supports wider stackup/features. Select service only after exact board size, parts and assembly sides are known.

## Manufacturing package

Release directory must be immutable per source commit:

~~~text
release/jlcpcb/<revision>/
  README.md
  source-manifest.json
  gerbers.zip
  drill/
  bom-jlc.csv
  cpl-jlc.csv
  assembly-drawing.pdf
  schematic.pdf
  pcb.pdf
  population-matrix.csv
  testpoints.csv
  checksums.sha256
~~~

BOM uses exact designators and manufacturer part numbers; LCSC/JLC part IDs are sourcing metadata, not electrical identity. CPL coordinates/rotation must be generated from final PCB and checked against pin-1 orientation. DNPs excluded from assembly BOM/CPL but retained in population matrix. Do not substitute RP2350, PSRAM, regulator, inductor, crystal or memory-domain parts without engineering review. Archive the JLC order-time part/stock report separately.

## First-article quantity and population

Do not release a large run. A small first-article order should deliberately create diagnostic diversity. Exact quantity/population is owner decision at order release; recommend diagnostic diversity between A-SAFE and A-MEM. Do not order an A-PG population from this revision; no such circuit exists.

## Post-fabrication acceptance

Before normal power: optical inspection, continuity/short checks, verify population variant and links, current-limited 3V3, rail sequencing and static levels, RP debug attach with PSRAM inactive/conservative state, then boot/runtime, memory-domain rail, QMI at low clock, full-range memory patterns, transport, sustained workload, thermal and fault/reset tests. Never begin with A-PG. Failed units remain evidence; no silent rework before recording as-built state.

## 2026-11-30 engineering checkpoint

F1 is frozen. The default first memory population is A-MEM with continuous 1.8 V QSPI/PSRAM supply. Principal components and mutually-exclusive rail variants are frozen. A four-layer electrical floorplan, compact QMI placement budget, continuous L2 ground requirement, test-point contract, conservative JLC design envelope and order-time stackup policy are machine-checked. Owner-supplied S3 plan datum 23.50 × 18.00 mm and annotated 20.32 mm outer pin-position span are accepted without pixel scaling. Final cordwood Z/USB/component clearance and stack pitch remain unmeasured. They **do not block Rev-A-ELECTRICAL**, which uses generic diagnostic fabric headers/test pads; they block only the direct-cordwood mating variant.

F2/F5/F6/F7 must not be marked PASS until actual editable KiCad source exists and KiCad 9 ERC/DRC plus regenerated fabrication outputs pass CI. The source-contract files are not a substitute for schematic/PCB. This explicit boundary prevents a documentation-only false fabrication release.

## RENAISSANCE-001 source correction

The PR17 mission repaired malformed sheet structure, the stale isolated-memory topology, duplicated tile identities, reversed header pin numbering and disconnected series resistors. It added candidate 47k idle bias because both target endpoints deliberately leave pins undriven before explicit arm. The complete nine-sheet hierarchy now gives zero local native KiCad 9.0.2 ERC violations, and native XML tests verify the pin graph and all 123 engineering BOM references. No exclusions were added. The final committed CI artifact must reproduce this result.

This advances schematic evidence only. There is still no `.kicad_pcb`, no routed copper or DRC, and no Gerber/drill/CPL output. Existing floorplan coordinates and route budgets are requirements. Final connector footprints, passive sourcing, PCB measurement pads, power sequencing and all physical qualification remain open. F4–F8 and Q1 remain HOLD.
