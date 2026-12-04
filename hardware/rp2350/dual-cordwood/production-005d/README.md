# 005D-B — corrective successor, ELECTRICAL AND PROCUREMENT HOLD
Parent 7d9d8d392e41a208001a5473ea90db76d6b5d981 (PR26). Historical 005C and original PCB retained unchanged.
- 005C CAD jobs 145239177543 and 145239068054 failed at native load with KiCad 7.0.11; prior passing native CAD used 9.0.9. Copy missing DualCordwood.kicad_sym from predecessor and use KiCad 9 PPA. Native qualification remains pending until successful execution.
- New native XML assertions check both tile memory pin mappings, rails, separation and full BOM. No replacement for genuine ERC.
- B-MEM: 126 fitted, B-SAFE: 124 fitted. Two assembled boards primary; five comparison; no invented attrition. JLC catalogue advertised 968 at USD 4.0526 for C5333729; direct listing confirms Extended Economic and Standard, not checkout allocation. Complete ledger remains HOLD. Price estimate for four PSRAM alone USD 16.21.
- AP Memory Rev 2.7 pages 5, 7, 10, 15, 16, 18, 27: SOP-8 150 mil, 2.7–3.6 V; standard 8 us CE max, 18 ns deselect, 150 us cold initialization, 50 ns reset gap, ID 0D/5D/010 density. No identification guarantee of speed/grade solely from EID.
- Conservative 6 us healthy-clock planner and manufacturer-ID predicate added; cannot close clock-loss, reset, partial-power or CE retention by arithmetic. No physical operation authorized.
- No first-article release, PCB order, mainline merge or physical P0–P7. 006 electrical freeze not granted.
