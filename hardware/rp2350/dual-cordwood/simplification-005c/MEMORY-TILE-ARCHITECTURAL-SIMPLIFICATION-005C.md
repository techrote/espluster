# MEMORY-TILE-ARCHITECTURAL-SIMPLIFICATION-005C

**ARCHITECTURAL HOLD.** Experimental native electrical and firmware candidate only. No manufacturing, purchase, programming, activation, mainline merge, or physical qualification authorization.

## Custody and decisions
- Exact parent: b047ece16c20b72552b0b843057a53743ba6db50 (PR24). The three predecessor runs 47367033365, 47367033480, 47367033587 have 27 successful jobs. These are not successor tests.
- Native candidate derived from PR21 checkpoint 8d4377729ed1a68c752cacc77c6f566e62b857e7, in an independent subdirectory, not replacing the 005B schematic or retained PCB. Old experiments remain intact.
- Candidate B is the preferred investigation, not selected for manufacture. No claim that C5333729 or any other fitted part is live-stock-qualified.
- Nominal 3V3 QSPI_IOVDD and both memory supplies; retain separate core rail. Conventional NOR U4/U14, PSRAM U2/U12, remove LDO U3/U13 and use original compact circuitry as base. R9/R109 NOR CS pull-up, C23/C123 local flash bypass. PSRAM CE bias 10k, other memory signal startup biases 47k, all exact passive MPNs/values subject to electrical review. Reuse original two worker ports per RP, peer and SWD/RUN sheets. B-SAFE omits PSRAM; B-MEM includes it; optional peer header DNP. Both use boot NOR. B-SAFE is ledger population policy, not yet a separately ERC-verified schematic population.
- 127 engineering refs, 126 B-MEM / 124 B-SAFE fitted; 48.6% fewer engineering refs than ISO005B (247), 3.3% more than original (123). No hidden fixture. Candidate artwork, not a production revision. New PIO2 allocation GP24 clock, GP25 CE, GP26–29 DQ; GP0–3 remain unused. Existing PIO0/PIO1 transport resource allocations and GP4–23 retained. Proposed future DMA only in CE-high staging; actual pilot uses CPU preload/drain, not DMA. Exclusive PIO2 and single serialized bank owner are preconditions.

## Source and reference ledger
- [RP2350 hardware design guide DS-2](https://pip-assets.raspberrypi.com/categories/1214-rp2350/documents/RP-008280-DS-2-hardware-design-with-rp2350.pdf?disposition=inline): secondary QMI memory on separate GPIO CS with bias, shared CLK/DQ, 3V3 configuration, example short connections; precedent not a bound for asynchronous reset.
- [SparkFun IoT RedBoard RP2350 schematic](https://docs.sparkfun.com/SparkFun_IoT_RedBoard-RP2350/assets/board_files/SparkFun_IoT_RedBoard-RP2350.pdf): RP2350B, W25Q128JVPM NOR, APS6404L-3SQR-ZR PSRAM, 3V3, CS0/GP47, shared CLK and DQ, 10k select pull-ups, local 100nF bypass, no six-channel isolation. Normal operation precedent only.
- [SparkFun Thing Plus RP2350 schematic](https://docs.sparkfun.com/SparkFun_Thing_Plus_RP2350/assets/board_files/SparkFun_Thing_Plus_RP2350.pdf): 16MB flash, 8MB PSRAM. Detailed reset/timing evidence not established.
- [Adafruit Feather RP2350 pinout](https://learn.adafruit.com/adafruit-feather-rp2350/pinouts): secondary CS GP8 and PSRAM support; schematic/source review incomplete. Pimoroni detailed audit incomplete.
- [AP Memory APS6404L-3SQR rev2.7, 2024-01-05](https://cdn-shop.adafruit.com/product-files/6130/APM_PSRAM_E3_QSPI%20(APS6404L-3SQR%20KGD_PKG)%20v2.7.pdf): 2.7–3.6V, 8MiB, 1KiB page, standard grade -40..85C case, 8us tCEM, 18ns minimum deselect, serial ID <=33MHz after reset, table 9.5 and figures 8/10 support EB/38 in SPI mode. Do not extrapolate grade or timing.
- [RP2350 datasheet](https://datasheets.raspberrypi.com/rp2350/rp2350-datasheet.pdf). Pinned SDK a1438dff1d38bd9c65dbd693f0e5db4b9ae91779 preserved for target build; exact reset-domain ordering not established.
- Candidate NOR [Winbond C2456211](https://www.lcsc.com/product-detail/C2456211.html), W25Q16JVSNIQ; 2MiB, candidate narrow SOIC. Package, boot stage, supply and electrical grade review not complete.

## Procurement observation and limitations
Observation session 2026-12-04 UTC. Supplier indexed data, NOT direct live inventory or verified price/MOQ. [LCSC AP Memory category](https://www.lcsc.com/pl/category/1288.html?brand=13274), [C5333729](https://www.lcsc.com/product-detail/C5333729.html), [JLCPCB C5333729](https://jlcpcb.com/partdetail/APMEMORY-APS6404L_3SQRSN/C5333729). Indexed candidate C5333729 stock 695, USD3.6206 at 10+, conflicting direct unavailability/unknown; candidate C3040877 ZR stock 984 USD4.2029 at 10+, outside preferred and owner exception threshold; C3028887 3SQN-SN indexed USD4.6134, not admitted. Prior 1.8V candidate C5360304 not preferred due extra domain and reset complexity. JLC catalogue presence and assembly classification do not prove assembly stock or LCSC stock. Indexed RP2350A C42411118 10038 and USD1.2107 at 10+, RP2354A C41378174 10940 and USD1.2849 at 10+ (2MiB internal NOR alternative; not selected; internal flash shares native QMI). C2456211 indexed 23901 but not live confirmed. 22 C5333729 at indexed break USD79.65; 22 RP2350A USD26.64; partial subtotal only USD106.29, before NOR, other components, shipping, tax or assembly. All actual procurement gates HOLD. No 1/5/10/25 board complete cost quote. Unknown passive and connector MPNs are explicit; no fitted part has current verified order terms, stock depth or full assembly pathway. Ledger groups preliminary, spares 10% with min 2, order multiples unresolved.

## Comparative architecture and fault matrix
A: native CS0 NOR, GP0 CS1 PSRAM, shared CLK/DQ. Commercially common, memory mapped. Native QMI timing fields and illustrative 32B cache-line tail modeled only; shared ROM exposure counterexample remains. No actual A-specific firmware or native sheet qualified in this partial mission.
B: independent PIO2, QMI exclusively NOR. Eliminates shared-ROM clocks/DQ physically in intended net topology, not proof of correct PCB or silicon. Fixed FIFO preload/drain, finite loops under healthy clock, no persistent QPI mode in B2. Two PIO transaction specimens retained: QPI-only earlier experiment and preferred SPI-mode 1-4-4 experiment. 16-byte read, 12-byte write, read-modify-write partial blocks. No per-byte permit. At 18.75/37.5MHz ideal SPI wire-only read 5.769/11.538MB/s, write 5.921/11.842MB/s. Additional instruction timing, software overhead, pin mux, RMW, read sampling and arbitration lower performance. Target driver reloads PIO program each transaction, so it is a slow diagnostic path, NOT an effective 5MB/s implementation. DMA not implemented. 37.5MHz not admitted.
C: independently bounded select on B could be simpler than ISO005B because no shared clock/data path needs switching. No selected guaranteed cutoff or qualified stocked supervisor; C remains unimplemented. Conventional unsupported clock-stop behavior cannot be waived by commercial precedent.

| Hazard | A | B |
|---|---|---|
| Cold ROM probing | Shared signals; independent CS assumption | Eliminated structurally at PSRAM pins in candidate net graph |
| Internal reset, retained CS | Unresolved shared ROM exposure | ROM path eliminated; CE retention, pin reset timing unresolved |
| FIFO starvation | QMI-specific controller bound unverified | Conditional preload/empty RX invariant, not proven at hardware level |
| Debug halt, clock stop, stalled peripheral | Unresolved | Unresolved CE max; CPU timeout detection not independent containment |
| CE max/min deselect | Timing allocation only | PIO finite execution under healthy clock + software gap; actual bound unresolved |
| Brownout/partial rail/host backfeed | Unresolved | Common domain removes level translation, not rail/backfeed risk |
| Interrupted write | Invalidate epoch, retire stale handles/tickets | Portable adapter terminal stop; full service integration not implemented |
| Independent tile failure | Shared supply common mode | Independent signal ownership; shared supply common mode |
| Recovery | No qualified ordering | SPI-only commands reduce persistent protocol state; cold start only, independent warm-reset session recovery not established |

No unsupported CE fault injection. Independent block-level CE cutoff and reset handling remain critical design tasks. In particular, program reload and mux sequencing must be qualified under actual SDK and electrical constraints; no arbitrary debug halt/clock-stop claim. PIO timing arithmetic is not oscilloscope evidence.

## Executed source-level qualification
- 58 native-source memory pin/net assertions (29/tile); 127 unique schematic BOM refs; 126/124 fitted.
- compare-memory.mjs: 77,418 boundary planner cases, 5 rejected invalid extents.
- block005c.h/c, test_block005c.c: exact local Git blob SHA e8285e35634bfbc13c12e1cf8dce9d5df1d983dd, f2b8a40d8d2a80ec4f849b6bab70ce921acf86b4, f75c1d47a95df83444c738fc7674a0bd1a673ac4; GCC optimized and Clang ASan/UBSan passed; each 10,000 randomized operations, full 8MiB comparison and terminal fault tests, 236231 simulated calls. Host emulator does not execute PIO or physical PSRAM.
- check-005c.mjs: 14 synthetic negative procurement fixtures rejected, real ledger HOLD (793 reported findings, including repeated row-level missing evidence). Source-level pin extraction is not KiCad ERC, native XML or layout review.
- Actual build-only PIO target in runtime/compute/targets/rp2350-pio005c; SPI reset/ID and bounded block operations, callback binding to existing cm_psram_io. Safe diagnostic main binds cold_session=false, never calls probe or drives PSRAM. No physical enable path. Full existing resident machine, worker drivers, RC02 owner archive and epoch/ticket integration not ported. Build not confirmed at writing. Pinned SDK and hosted host/CAD/target workflow added; no results asserted until runs complete.
- Procurement checker is an evidence completeness gate, not an automated authentication of supplier pages; complete SKU and real procurement evidence still required.

## PCB integration delta
Retain immutable PR21 PCB blob c6397f6cad6f425cc5119f231a79a9f7b772e4a5 in retained-pcb-21; no new routed PCB. Reuse original outline/anchors, processor package, independent worker/peer connectors, mounting, core buck and SWD placement where compatible. Remove 1.8V LDOs and obsolete isolated routing; use 3V3 at both memory VDD and QSPI_IOVDD; separate PIO2 data/clock routing, native NOR on former native flash-like nets, add NOR CS bias and decoupling; verify all return paths, exposed pad, bypass, exact package/land pattern, rail transients and partial power. Placement feasibility NOT RUN. Require actual KiCad ERC, XML reconciliation, placement and complete sourcing before 006. No physical P0–P7 performed.

## Gate disposition
S1 PARTIAL (reference ledgers, missing full multi-vendor archaeology and pinned SDK review);
S2 HOLD (candidate exact datasheet/SKU, stock conflict);
S3 HOLD; S4 HOLD; S5 PARTIAL (native count reduction, unqualified electrical);
S6 HOLD; S7 PARTIAL (finite source and model, no effective bandwidth);
S8 PARTIAL (native hierarchy, ERC/netlist pending);
S9 PARTIAL (actual target candidate and tested adapter; no full resident integration);
S10 PARTIAL (local checks, target/hosted CAD pending);
S11 NOT_RUN; S12 HOLD.
**ARCHITECTURAL HOLD — do not proceed to PCB closure 006.** Prioritize live supplier access and complete BOM, independently bound select under supported reset/stall envelope, correct and qualify actual native CAD and target build, then optimize block/DMA staging and port resident integration. No order, payment, physical activation or merge.
