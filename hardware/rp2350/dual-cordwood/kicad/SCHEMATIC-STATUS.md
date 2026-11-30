# KiCad schematic provisional-completion gate

## Scope

Rev-A editable schematic is provisionally complete when the eight-sheet hierarchy exists, the machine schematic contract passes, KiCad can parse/export the hierarchy, and all remaining ERC findings are either corrected or individually understood as a blocker. No PCB/fabrication release follows automatically.

## Implemented sheets

- dual-cordwood.kicad_sch — root
- m0.kicad_sch — RP2350A + native APS6404L bank 0
- m1.kicad_sch — RP2350A + native APS6404L bank 1
- fabric-connectors.kicad_sch — four S3 worker interfaces
- signal-conditioning.kicad_sch — RP-source tuning footprints
- peer-interconnect.kicad_sch — direct bank peer path/test access
- debug-recovery.kicad_sch — independent SWD/RUN
- power-entry.kicad_sch — regulated 3V3 entry and board bulk decoupling

## Provisional architecture

A-MEM continuous nominal 1.8 V QSPI/PSRAM is the first memory article. F0-PG is not required. Initial firmware is SRAM/SWD loaded. M0 is peer clock owner. Four S3 worker interfaces are primary. Worker RP-driven fast signals pass through source-series tuning footprints before physical connectors. Each RP has independent SWD/RUN.

## Gate state

- Native editable source: PASS.
- Source-contract completeness: implemented in tools/check_schematic.py; CI result pending exact head.
- KiCad 9 parser/ERC invocation: reached; first observed ERC run FAILED.
- ERC evidence retention: corrected in workflow; exact report pending rerun.
- PDF/netlist export: configured after ERC evidence capture; pending rerun.
- ERC clean: HOLD until report-driven correction.
- PCB: NOT STARTED as qualification artifact.
- Fabrication: HOLD.

Do not reinterpret provisional schematic completion as electrical or physical qualification.
