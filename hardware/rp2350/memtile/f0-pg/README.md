# MT-B0 / F0-PG — common switched QMI and PSRAM rail

Owner-directed alternative for [#4](https://github.com/techrote/espluster/issues/4) and [PR #10](https://github.com/techrote/espluster/pull/10). **Draft/HOLD. No fabrication, board energizing, flash, OTP or manufacturing authorization.** Parent MT-A0 six-line isolation design retained unchanged in the parent directory.

## Design candidate

RP2350A + APS6404L-SQN-SN, one direct native QMI CS0 bus, no FET switch or NAND. AP2112K-1.8 (U5) supplies both U1 QSPI_IOVDD and U2 VDD. GP2 -> R10 1k -> J2 normally-open enable link -> RAIL_EN with R9 4.7k pulldown. GP26 ADC0 observes rail through R14 4.7k, C23 1nF; R15 1.5k 1% supplies a defined minimum load/discharge path. J5 pin1 GND, pin2 RAIL_EN (qualified open-drain inhibit only, 1k limits GP2 contention current), pin3 V1V8 (passive high-impedance scope sense only; never drive or short). J1 SWD/RUN/serial/3.3V. J2 stays open during initial boot and verification. GP3 free, GP26 reserved. Six QMI wires go directly from RP2350A to PSRAM; CE pull high to switched rail and CLK/DQ pulled low. Add 1uF and 100nF at memory VDD per supplier. R3/R4–8 are provisional bias values, not SI-qualified. No extra MOSFET.

This preserves 26 available GP GPIO including GP3 instead of GP26. Component count 45 versus 46 in MT-A0; extra evaluation sense, bleeder, local bypass and fixture connector reduce net BOM savings at bench level, but eliminate two active packages and all series-switch parasitics. A qualified production cell could simplify optional bench instrumentation further. Do not remove safeguards to hit a part count.

Open `memtile-carrier.kicad_sch` in KiCad, reusable child `memtile.kicad_sch`, symbol library and source graph. Regenerate using `node generate_kicad.cjs`. `pins.csv`, `bom.csv` reflect graph. No PCB routed; compare actual exported XML netlist with `python3 tests/test_netlist_export.py memtile.xml`. All physical gates HOLD.

## Source reconciliation

- [AP Memory APS6404L-SQN rev 4.0, Jan 5 2024](https://datasheet.lcsc.com/datasheet/pdf/e4837c3ece8a80ee971ed0b5568c89a7.pdf?productCode=C5360304), sections 8 and 16: stable VDD and at least 150us before software RESET; CE tracks VDD within 200mV and CLK/DQ low throughout ramp/init. 1.62–1.98V operational; absolute pin limit VDD+0.4V. P25 calls for 1uF ceramic near VDD; optional 100nF. Powering PSRAM alone down while QSPI powered is rejected absent explicit off-state isolation.
- [Diodes AP2112 DS39724 Rev. 2-2 June 2017](https://www.diodes.com/datasheet/download/AP2112.pdf), pp1–2 SOT25 pinout 1 VIN, 2 GND, 3 EN, 4 NC, 5 VOUT; active high enable; nominal 60ohm discharge and typical 20us no-load startup are **not guaranteed worst-case times**. High threshold 1.5V, low threshold 0.4V; use actual 1.8V electrical table and operating conditions before freeze. 4.7uF input/output candidates need effective capacitance/DC bias verification; LDO max current is not thermally available in every layout. At 3.3V and 1.8V, power ≈1.5V*I. Bleeder draws ~1.2mA at 1.8V; simple RC estimate with 60ohm and ~5.9uF gives ~0.35ms time constant; not a guaranteed discharge because of load, tolerance, off leakage or rail injection.
- [RP2350 datasheet current release 9](https://pip-assets.raspberrypi.com/categories/1214-rp2350/documents/RP-008373-DS-4-rp2350-datasheet.pdf), sections 6.1.2/6.1.8, chapter 9 QSPI pads, chapter 7 reset, absolute maximum and operating conditions. Current PDF preview truncated before power chapter, screenshot too large. [Older full-text mirror](https://files.waveshare.com/wiki/common/Rp2350-datasheet.pdf) section 6.1.8 explicitly permits supply sequencing except VREG_VIN/AVDD together; nominal QSPI supply range is 1.8–3.3V. **Sequencing allowance is not a guarantee of indefinite CPU/debug/ROM operation with QSPI_IOVDD=0.** Require current complete source and vendor confirmation/qualified evidence before electrical freeze or any prototype power. A4 stepping lot HOLD. Do not assert zero leakage or safe ROM accesses with this domain off.
- Pinned Pico SDK 2.2.0 a1438dff1d38bd9c65dbd693f0e5db4b9ae91779: QSPI pad ISO/OD/IE/PUE/PDE and IO_QSPI FUNCSEL/OEOVER definitions verified; stage-one firmware will force output-disable and pads isolation before asking for power. No automatic QMI read, reset or mapped RAM access in sequencing build.
- C5360304, C42411118, C176944 sourcing references retained. JLC catalogue, lot, exact passive MPN, footprints and pricing not verified. No order.

## Critical remaining design hazard

A spontaneous watchdog/debug/system reset can return QSPI pads to ROM configuration before the common rail decays. GP2 might remain asserted for some reset modes; pulldown is not enough to prove safe warm reset. External fixture must remove enable and observe discharge **before** intentional reset; spontaneous reset/brownout safety is a separate required gate and could require hardware interlock/supervisor or retaining MT-A0. Do not assume a software timeout prevents a stalled core from leaving the rail enabled. J5 open-drain external inhibit plus J2 open default and current-limited disconnect are evaluation features, not a proven autonomous supervisor. Do not connect external signals to QSPI. The direct bus must satisfy startup states for the entire actual rail ramp and dwell; pad isolation cannot be verified by firmware register readback alone.

## Gate ordering

1. R1: obtain manufacturer clarification for long unpowered QSPI bank, boot/debug/ROM and reset/power-down support; check all pin/rail absolute and recommended limits, E9, U5 tolerance/thermal, exact land patterns. HOLD pending confirmation and evidence.
2. R2: review direct topology, compare KiCad XML netlist, run real ERC in KiCad 8+, resolve power flags/pin types and footprints, review scope points/return paths. No schematic validation by generator alone.
3. R3/4: design prototype layout only after R1/R2, explicit owner approval before fabrication. If no vendor support, do not manufacture F0-PG as an operational tile; evaluate supported alternative.
4. R5A: once authorized, J2 open, scope off-state leakage, rail and all QMI pins across cold boot/ROM, SWD access and SRAM load. Demonstrate safe high-Z/no-pull preparation. Abort on any out-of-rating current or state.
5. R5B: with independent inhibit and scope, use bounded rail-only test, record rail startup/discharge, CE tracking and CLK/DQ low from ramp to end of dwell, repeat across actual conditions. Scope verifies analogue safety, ADC is only corroboration. Test external inhibit, controlled shutdown/reset, brownout/warm reset separately under reviewed procedure. Fail closed; no automatic restart.
6. R6: only after R5 and independent owner decision, port reset/ID/read-write diagnostic from MT-A0, keep pads isolated during ramp, release pads only after stable voltage + >=150us. Verify chip-select timing at conservative clock and full-range data on independent oracle. No current firmware memory operation permitted.
7. R7+: DevBase simultaneous two-tile tests, then compact variants. F0-PG not default BOM until admitted. F1 self-boot/F2 alternate and MT-A0 remain alternatives; not interchangeable population options.

F0-PG reduces BOM and removes a signal integrity bottleneck if proven. Retain the previous candidate as fallback. This checkpoint is not electrical freeze, PCB layout or physical qualification.

## Implemented stage-one software

See [scope-only evaluator](firmware/README.md). Source and host C state machine are implemented, with two compile targets, explicit one-shot rail command, ADC diagnostics and locked shutdown. Actual SDK/CI results pending exact-head verification. No PSRAM QMI access or physical result. Earlier MT-A0 memory code remains unchanged and must not be used on this board. Workflow splits native netlist from genuine ERC and installs the official KiCad 9 major PPA for ERC; exact tool versions recorded in logs, no waiver.

## Electrical/domain closure boundary

See [DOMAIN-QUALIFICATION.md](DOMAIN-QUALIFICATION.md) for the current source review, actual operating supply range, reset risk, power/footprint review, physical test matrix and executable rail-capture checker. No DevBase admission while vendor operating-state confirmation or physical gates remain HOLD. Schematic ERC remediation is tracked independently in CI. Never infer physical pass from trace-model tests.
