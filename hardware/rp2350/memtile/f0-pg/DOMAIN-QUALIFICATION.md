# F0-PG / MT-B0 — switched-domain electrical admission review

**Disposition: HOLD / NO DEVBASE ADMISSION.** Schematic ERC and domain operation are separate. This document is a source-backed design review and an executable capture acceptance contract, not a physical qualification result. Neither F0-PG nor MT-A0 may be fabricated, energized or installed in DevBase from this checkpoint. No OTP, manufacturing, or automatic flashing. User requested electrical closure before DevBase incorporation. #5 remains downstream.

## Source disposition (2026-11-30)

| Claim | Source | Assessment |
|---|---|---|
| RP2350 supports nominal 1.8 V QSPI and distinct QSPI_IOVDD | [Raspberry Pi DS-2, section 6.1.2 p441](https://pip-assets.raspberrypi.com/categories/1214-rp2350/documents/RP-008373-DS-2-rp2350-datasheet.pdf?disposition=inline) | documented; use VOLTAGE_SELECT=1 only for appropriate 1.8V domain, reset default 0 |
| Arbitrary order for supply rise/fall except regulator pair | same, 6.1.8 p443 | documented sequencing, not functional operation during an absent rail |
| QSPI_IOVDD operating range | same, table 1441 section 14.9.5 p1343 | 1.62–3.63V, nominal 1.8/3.3. 0V is outside stated normal operation. No guarantee of CPU/SWD/ROM operation, leakage or damage-free indefinite partial power found. **Blocking.** |
| QSPI pad reset pulls and ISO behavior | same, chapter 9 and pin table | SD2/SD3/SS pull up, CLK/SD0/SD1 down. Reset behavior differs by reset class; ISO register readback is not proof of off-rail electrical state. |
| ROM probe | [RP2350 hardware design guide](https://pip-assets.raspberrypi.com/categories/1214-rp2350/documents/RP-008280-DS-1-hardware-design-with-rp2350.pdf?disposition=inline), flash/XIP section | fixed probing sequence drives clock/select/data before application; rail must not be live during unsafe probe or partial discharge |
| Current DS-4 | [RP2350 DS-4](https://pip-assets.raspberrypi.com/categories/1214-rp2350/documents/RP-008373-DS-4-rp2350-datasheet.pdf) | retrieval rejected for size; earlier official DS-2 power chapters and tables inspected directly (screenshots). Do not claim latest complete doc reviewed. Reconcile exact current revision and A4 lot before R1 close. |
| RAM startup, thresholds, reset, decoupling | [APS6404L-SQN rev4 Jan 5 2024](https://datasheet.lcsc.com/datasheet/pdf/e4837c3ece8a80ee971ed0b5568c89a7.pdf?productCode=C5360304), pp10,21,23,25–26 | 1.62–1.98V operational; CE tracks VDD within 200mV and clock/all four DQ low throughout ramp + >=150us; reset then >=50ns. DC input within supply, abs max -0.4 to VDD+0.4V. VIL max 0.4V. 1uF local + optional 100nF. |
| AP2112 1.8V rail | [Diodes DS39724 Rev2-2 June 2017](https://www.diodes.com/datasheet/download/AP2112.pdf), p5 | VIH min 1.5V, VIL max 0.4V; 1.773–1.827V specified at VIN=2.8V and IOUT 1–30mA, with specific caps/test conditions. Startup 20us and discharge 60ohm typical only; no guaranteed worst-case time or reverse isolation claimed. |
| L1 footprint and decoupling | [Abracon family datasheet 2025-07-23 p3](https://abracon.com/datasheets/AOTA-B201610S.pdf), [LCSC C42411119](https://www.lcsc.com/product-detail/C42411119.html), RP2350 ref sections 6.1.3/6.3.8 | exact reference MPN selected, family geometry pad 0.8x1.6mm gap 0.70mm, custom local land pattern; verify exact polarity-marked 101-T dot vs pad1 at placement (family datasheet shows unmarked generic part), current/thermal and land pattern sample. Added 4.7uF on DVDD pin23. No assembly authorization. |

Manufacturer support question, prepared for owner to submit (not sent): "For RP2350A A4 with DVDD, IOVDD, USB_OTP_VDD, ADC_AVDD and VREG supplies within spec, can QSPI_IOVDD intentionally remain at 0 V indefinitely while executing from SRAM, including POR/ROM, SWD debug/load, watchdog, RUN and rescue reset? Are any maximum duration, leakage/injection or isolation/voltage-select prerequisites specified? Is changing QSPI_IOVDD from 0 to 1.8 V while CPU active and QSPI pads isolated/no pulls supported, including unexpected reset with rail decaying? Please identify approved reset sequencing and applicable errata." Positive explicit manufacturer response or equivalent documented supported operating conditions is required before even RAM-DNP energization. A generic sequencing quote, forum anecdote, or bench observation is not approval for a condition outside operating specs.

## Circuit review and bounded arithmetic

F0-PG connects U1 QSPI_IOVDD (54) and U2 VDD (8) to U5 output. GP2 request passes 1k and normally-open J2 to EN pulled low by 4.7k. J5 pin2 permits an independently powered/isolated open-drain inhibit only; pin3 is passive rail sense, never drive. ADC0 GP26 through 4.7k and 1nF. Bleed 1.5k 1% and caps nominal 4.7+1+0.1+0.1=5.9uF. Bias CE 1k to rail; CLK/DQ 2.2k to GND. Calculations are a sensitivity analysis, not tolerances guaranteed by manufacturers:

- Nominal EN with 3.3V request and ext divider is 2.72V before GPIO/EN loading. At illustrative VOH=2.62V, R series +1%, pulldown -1%, internal pulldown 3Mohm typical, ~2.15V, above VIH 1.5V. Require measured margin and actual GP2 drive/EN leakage. Max illustrative clamp current 3.63V / 0.99kohm = 3.67mA; verify inhibit sink and GPIO limits, clamp transient and default EN low across all power/reset states. No driving high from external source.
- Nominal bleeder load 1.2mA; at 1.773V and +1% R ~1.17mA. The minimum load supports the specified 1–30mA regulation condition only if actual combined load is in range. At 1.8V, 5.9uF, 60ohm typical discharge || 1.5k, tau ~0.34ms; 1.8 to 0.1V ~0.98ms. Without active discharge, nominal bleed-only 25.6ms, illustrative C+20%, R+1%, initial 1.98V ~32.0ms. The 20ms evaluator deadline is an intentionally strict observed-fault check; not an assured safe reset time. Actual off must be measured, not delay-assumed. Do not force retry on discharge failure.
- LDO loss approx (VIN-VOUT)*IOUT (e.g. 30mA at nominal rails ~45mW). Verify worst-case QSPI pad + PSRAM + bias currents and SOT25 actual copper/temp, effective output capacitance and ripple. 600mA nameplate is not thermal approval. ADC is referenced to actual ADC_AVDD; calibrate offset/gain with DMM, not a safety comparator or substitute for scope.
- AP Memory startup CE relative limit and low inputs must hold during ramp; internal QSPI pullups/boot drive may violate. External bias is not a substitute for pad isolation. Use passive low-capacitance probes and observe both chip supply pins (not only regulator output). Confirm signal loading at 25MHz later.

## Reset failure boundary

A default-off regulator and GPIO pull-down are not a fail-safe reset interlock. A spontaneous reset while the rail remains charged can start ROM probe before discharge, and some reset types can preserve GP2/pad state. External fixture must inhibit EN and independently prevent deliberate RUN release until the rail is measured discharged; this cannot cover every internal reset. No uncontrolled warm reset, debugger stepping, watchdog or brownout while armed until reviewed and separately qualified. If any reset class cannot be made safe with this topology, retain F0-PG only as a rejected experiment and switch to isolated MT-A0 or supported F1/F2 (separate qualification). Do not treat firmware polls or typical discharge time as a hardware safety bound. Consider independent supervisor/aux sequencing with hard EN and RUN control, or reintroduce signal isolation only if required; compare complexity against MT-A0. Never burn OTP to hide a sequencing problem.

## Physical gates (not executed)

| Gate | Requirement | Current |
|---|---|---|
| PG-R1A | exact current vendor documentation / explicit supported 0V-domain operation, revision/lot A4, approved electrical limits | HOLD |
| PG-R1B | verify all pin/footprint part geometry, EN/source/drain/ADC and rail stability calculations and exact BOM, independent review | partial/HOLD |
| PG-R2 | actual native KiCad export graph + genuine ERC with no waivers, review layout and power declarations | CI evidence separately |
| PG-R3 | owner-authorized removable standalone coupon, RAM DNP first; DRC and supply/fixture approval; no DevBase | HOLD |
| PG-R5A | current-limited RAM-DNP, J2 open; scope rail leakage across POR/SWD/ROM and 0V dwell, powered bank currents and temperature vs supported reference; exact vendor limits | HOLD |
| PG-R5B | approved RAM-DNP single rail pulse, force pad high-Z then observe all direct QMI signals, both rail pins, EN and RUN. Prove external inhibit under all conditions. Repeat populated RAM only after DNP acceptance, scope ramp/dwell/discharge, no QMI commands. | HOLD |
| PG-R5C | controlled RUN/debug/rescue resets only after measured rail discharge; then explicitly approved spontaneous reset/rail failure fault tests, safe state before ROM probe, no unwanted re-enable. 100 cold/warm cycles per admitted mode; if unsafe reject design. | HOLD |
| PG-R6 | after all previous gates, separate opt-in native QMI reset/ID, 25MHz scope, full 8MiB independent address pattern and inverse, timing/refresh, thermal/power and repeatability | HOLD |
| PG-ADMIT | owner-reviewed evidence, exact accepted revision and physical trace hashes; no unresolved safety blockers; explicit approval before #5 imports tile | HOLD |

Capture procedure once vendor and owner approve: use synchronized scope(s), current-limited isolated supply and appropriate high-impedance probes; EN/VDD/CE/CLK/DQ0..3/RUN/3V3 and current, both U1 and U2 rail pins. Capture startup from off through >150us stable, rail pulse and 20ms discharge. Capture fast edges separately (bandwidth/sample rate adequate for actual pulses and ringing; at least 500MS/s for edge investigations at 25MHz). Do not infer simultaneity from unsynchronized channels. Scope raw native files, calibration/uncertainty, exact traces plus min/max aligned bins with <=1us width. If any channel missing, no pass. Record ambient, actual lot/board/fixture rev, input/output current, exact build SHA/ELF, scope model/probes/sample rate/uncertainty and reset type. Test negative/fault conditions only after electrical review and safe fixture approval. Stop on any deviation/overcurrent. No unattended test.

Run `python3 qualification/check_capture.py meta.json trace.csv` to check the **rail-only** capture envelope (see script schema). Synthetic tests explicitly not physical. An envelope result cannot validate electrical bandwidth, reset safety, off-state leakage or vendor authorization, and never promotes PG-R5/PG-ADMIT automatically. Add raw measurements to a dedicated evidence handover after review. Do not present synthetic fixtures as captures.

## DevBase dependency

Do not import the F0-PG circuit into AUX DevBase #5 while any PG-R1/2/3/5/6/ADMIT gate is HOLD or FAIL. Continue only mechanical architecture/interface/host simulation planning that does not commit to an unqualified memory tile. F0-PG retains priority for investigation, not default manufacture. Explicitly preserve fallback design and evidence; no silent topology substitution.

## DS-4 primary-source refresh for PR #10

The full Raspberry Pi DS-4 release-9 PDF was retrieved and hashed:
`b048edd5bed92643912697e04c70f3e482c9b7db88375863d21faf1cae09c537`.

- Section 6.1.2 (p. 400) specifies a nominal QSPI IO supply of 1.8–3.3 V
  and tells firmware to set the 1.8 V receiver thresholds appropriately.
- Section 6.1.8 (p. 401) permits supply sequencing, with the VREG supply
  restriction; that does not specify a normal CPU/SWD/ROM operating mode
  with the QSPI bank intentionally held off.
- Section 14.9.5 Table 1688 (p. 1340) gives 1.62–3.63 V for RP2350
  QSPI_IOVDD under the stated conditions. 0 V is outside that operating range.
- The RP2350A pin table confirms QSPI pins 55–60 and the reset-pull
  directions. In particular SD2 and SD3 start pulled high, while the
  PSRAM requires its DQ pins low through its startup interval.

**F0-PG remains electrical HOLD**, including the RAM-DNP rail fixture.
No manufacturer contact was made, and no power/reset claim has been upgraded.
The independently routed sibling is the isolated F0 topology, not a PG layout.
