# Procurement ledger B0 — HOLD, 2026-11-30
Catalogue snapshots, not account-specific checkout availability. Eight AXC4 translators total: four for memory, four for independently supplied point-to-point S3 interfaces. Passives are provisional LCSC codes (some references from prior catalogues; do not treat as independently verified live stock). Headers are owner-fitted; test pads PCB-only; USB resistors DNP.
| Candidate | Qty | LCSC | observed stock | tier USD | JLC status |
|---|---:|---|---:|---:|---|
| RP2040 | 1 | C2040 | A0 snapshot 83,075 | 1.0092 at 10+ | A0 catalogue listed; recheck |
| APS6404L-SQN-SN | 4 | C5360304 | 196 | 1.7802 at 10+ (A0) | JLC PSRAM list 363, $1.9294 shown, stock snapshot |
| W25Q32JVSSIQ | 1 | C179173 | 24,490 | 1.4929 at 10+ | JLC SMT Economic/Standard listed, current qty unresolved |
| AP2112K-1.8TRG1 | 1 | C176944 | A0 37,715 | 0.1733 at 5+ | A0 listed; recheck |
| SN74AXC4T245PWR | 8 | C2867798 | 3,750/275 different snapshots | 0.3152 at 5+, other snapshot 0.3632 | JLC CN extended preorder listing only; available assembly quantity NOT verified |
| ABM8-272-T3 | 1 | C20625731 | 13,765 | 0.5139 at 10+ | JLC stock unknown |
| TCA9517ADGKR | 1 | C201698 | A0 9,974 | 0.395 at 10+ | A0 17,367 JLC snapshot; recheck |
| Yageo CC0603KRX7R9BB104 | see BOM | C14663 | 4,000 | .0048 at 100+ | basic listed |
| Samsung CL10A106KP8NNNC | see BOM | C19702 | 2,743,540 | .0112 at 20+ | basic listed |
| Samsung CL10C150JB8NNNC | 2 | C1644 | 596,150 | .0115 at 50+ | recheck |
All passives, BOM reference mapping, physical footprint, actual JLC quantity, excess for loss, extended feeder cost and quote must be reviewed before manufacturing. No order, no claim of current all-part stock.

## Sources
- AP memory LCSC: https://www.lcsc.com/brand/1288-13274.html ; JLC https://jlcpcb.com/parts/2nd/Memory/PSRAM_2123
- AXC: https://www.lcsc.com/product-image/C2867798.html ; https://www.lcsc.com/product-detail/C2867798.html ; https://www.jlc-smt.com/lcsc/detail?componentCode=C2867798 ; https://www.ti.com/lit/ds/symlink/sn74axc4t245.pdf
- Flash: https://www.lcsc.com/product-detail/NOR-FLASH_Winbond-Elec-W25Q32JVSSIQ_C179173.html ; https://jlcpcb.com/partdetail/WinbondElec-W25Q32JVSSIQ/C179173 ; C82344 alternative is low stock, do not select.
- Crystal: https://www.lcsc.com/product-image/C20625731.html ; https://datasheet.lcsc.com/datasheet/pdf/d5520a242c89eeaef42f6496027f72da.pdf?productCode=C20625731
- Other A0 catalog references in ../bom/sourcing-candidates.csv; C14663, C19702, C1644 catalogue rechecked. 1uF and resistors stock/MPN not independently reconfirmed in this session.
- Direct 3.3 V alternative C3028887 LCSC 623 @ $4.6134; JLC 575 @ $5.1163 (10+). C3040877 LCSC 1096 @ $4.2029, JLC 1997 @ $4.2320 (10+), USON footprint not drop-in. C5333729 JLC 2224 catalogue, LCSC unavailable, excluded as principal.
