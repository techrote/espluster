# MT-A0 electrical contract and second-pass risk review

## Sources and procurement

| Source | Revision and scope |
|---|---|
| [RP2350 datasheet](https://pip-assets.raspberrypi.com/categories/1214-rp2350/documents/RP-008373-DS-4-rp2350-datasheet.pdf) | release 9, 2026-11-19, build f6dffdf503a8; pin tables, QMI, pads, XIP; PDF screenshot unavailable (size), text pin table cross-checked against product brief |
| [Hardware design with RP2350](https://pip-assets.raspberrypi.com/categories/1214-rp2350/documents/RP-008280-DS-2-hardware-design-with-rp2350.pdf) | release 3, 2026-08-20, build 06a7f75e58a1; figure 15 and power/clock/CS design |
| [APS6404L-SQN](https://datasheet.lcsc.com/datasheet/pdf/e4837c3ece8a80ee971ed0b5568c89a7.pdf?productCode=C5360304) | AP Memory rev 4.0 Jan 5 2024; pp 4–5,7–8,10–12,18–21,25–27; startup, SPI/QPI, pad order, AC limits |
| [A4 stepping](https://www.raspberrypi.com/news/rp2350-a4-rp2354-and-a-new-hacking-challenge/) | 2025-07-29; E9 pad leakage fix, ROM errata; require A4 lot/marking |
| [Bus switch SN74CBTLV3245A](https://www.ti.com/lit/ds/symlink/sn74cbtlv3245a.pdf) | SCDS034N June 2026, PW pinout and power-off/ron/off-leakage |
| [NAND SN74LVC1G10](https://www.ti.com/lit/ds/symlink/sn74lvc1g10.pdf) | SCES486 family, DBV pinout; current revision and slow-input limits must be reviewed |
| [AP2112K-1.8TRG1](https://www.lcsc.com/product-detail/C176944.html) | distributor pin/package and 1.8V 600mA candidate; manufacturer full data/derating HOLD |
| [W25Q128JWSIQ](https://www.lcsc.com/product-detail/C2763561.html) | 1.7–1.95V NOR candidate, 128Mbit, SOIC-8 208mil; exact flash boot compatibility HOLD |
| [SN74AXC2T245](https://www.ti.com/product/SN74AXC2T245) | F1 fixed A→B translated select candidate; exact part, OE and propagation budget HOLD |
| [Pico SDK 2.2.0](https://github.com/raspberrypi/pico-sdk/tree/a1438dff1d38bd9c65dbd693f0e5db4b9ae91779) | pinned commit, QMI and pad/XIP register headers inspected |

LCSC IDs U1 C42411118, U2 C5360304, U3 C7156, U4 C403721, U5 C176944. Listing A4 availability/lot not verified. Passive MPNs, actual source-document hashes, exact footprint library versions, JLC assembly/stock and quote all HOLD. Do not substitute SQNX extended grade; CE max differs. No purchases.

## Why isolated F0 rather than direct QMI

The selected APS6404L needs stable supply for >=150us, CE tracking VDD high within 200mV, clock and four DQ low throughout its ramp/init. It requires software reset after the delay. The RP2350 ROM probes flash CS0, and QSPI pad voltage select defaults to 3.3V thresholds. Connecting PSRAM permanently on CS0 is not proven safe; firmware starts too late to fix analogue startup. F0 isolates all six lines by U3, with U4 output OE_n=!(RUN & ARM & GP2). This avoids sharing QMI with flash and leaves SWD as the required loader. Added switch resistance/capacitance must be measured; this is not a peak-bandwidth release. 1.8V QSPI rail and PSRAM same rail; switch 3.3V supply passes 1.8V passively, not translation.

Pin mapping: RP2350A pad 60 CS, 56 CLK, 57 D0, 59 D1, 58 D2, 55 D3 → U3 channels 1,5,4,2,3,6 → RAM pads 1,6,5,2,3,7. Equivalent switch channel pairs were permuted in the first layout so the CPU side is ordered CS, D1, D2, D0, CLK, D3 across adjacent pins. No SoC or RAM pin changed. U1 pad54 and RAM pad8 V1V8, U1 EP61 and RAM pad4 GND. U1 DVDD/FB from reference core regulator 3.3uH, 4.7uF; VREG_AVDD 33R+4.7uF, reference 12MHz crystal 15pF loads and 1k series, per-pad decoupling. Check actual parts, current/derating and EP paste/land. U1 USB data not connected, USB_OTP supply still present. J1 regulated current-limited 3.3V, GND, RUN, SWD and UART; parent handles protection and isolation. No 5V or VBUS. R3 1k memory-side CE pull to V1V8, R4–8 2.2k to ground for startup clock/DQ, R9/R10 2.2k enable and ARM low, R11 4.7k OE high, R12 10k RUN high, R13 10k Q-side CS high. Bias selected to reduce leakage error; calculate worst-case device+switch leakage and ramp tracking, then scope. U3 Ioff applies when U3 supply is off, not when 1.8V alone fails; no partial power guarantees. U4 input transition limits and power-ramp glitch require review. ARM absent at cold boot; set strap only with power off after review; external RUN fixture with clean edges; if necessary add rail-good/reset supervision before layout. Independent SWD required even with AUX boot orchestration.

| State | ARM | RUN | GP2 | OE_n |
|---|---|---|---|---|
| cold/ROM/initial test | 0 | X | X | high (candidate) |
| reset | X | 0 | X | high |
| firmware idle | X | 1 | 0 | high |
| deliberate diag | 1 | 1 | 1 | low |
| fault | X | 0 | X | high |

Truth table is digital only. Warm debug/watchdog reset that does not pull RUN low may preserve pad state. No warm-reset/rejoin admission until independent physical test; cold power cycle after fail. No halt/step with memory coupled. Unplug all external sources before power change; no hot plug. Scope both sides of switch and rail/CE before any coupling; if unsafe stop and revise. Safe default ELF only reports/status/stop. Experimental ELF deliberately requires build option, physical ARM and serial INIT. Use SWD SRAM ELF only, never load to flash/OTP; verify linker/map/entry/stack in SRAM. Stop/timeout diagnostics cannot prove analogue protection.

F1: 1.8V NOR on CS0, PSRAM on CS1 using GPIO0/8/19 and fixed A→B 3.3→1.8V translator (AXC2T245 with OE pulled inactive, select pulled high on RAM side). GPIO0 reset pulls low, so do not connect directly. Preserve separate isolation for PSRAM startup while NOR is on shared bus; qualify flash ROM voltage thresholds and boot compatibility, SRAM-resident command path, XIP contention and select hold. F2: all 3.3V flash/PSRAM removes translator but still must solve startup/refresh, exact parts/voltage/footprint and cost. Only isolated F0 represented in A0 schematic. No final winner until physical evidence. Direct F0 without switch needs demonstrated ROM startup plus safe warm reset.

## Timing and service resource contract

SQN-SN standard temperature grade: 8us maximum CE-low, minimum CE-high 18ns, 1KiB wrapped page, 23 valid address bits with 24-bit wire address. Power-up SPI mode, serial 0x66 then 0x99, >=50ns delay, serial 0x9f ID immediately after reset <=33MHz, 24 address bits followed by eight ID bytes. KGD 0x5d and density 010 checked; validate vendor ID from actual lot/approved part documentation before R6. Retain SPI mode (no QPI state toggle), 0xEB prefix serial, address quad, 6 dummy clocks, data quad; 0x38 serial prefix, quad address/data. No wrap-toggle. 144MHz part limit not board rate; package load <=15pF at stated rating. First target <=25MHz via ceil(sys/25MHz) divider, 120–150MHz sys range. COOLDOWN=0, pagebreak=1024 (not active with cooldown zero), MAX_SELECT=4 (64 system clocks/unit), MIN_DESELECT=8 additional sys clocks, setup/hold added. At 150MHz/6, 20 prefix/addr/dummy clocks + 64 clocks for 32B cache line = 3.36us, plus 1.707us MAX_SELECT and margin ≈5.2us, below 8us derived. Test sweep over 120–150MHz. Hardware may finish transaction after timer; direct mode not protected by MAX_SELECT. Software timeout is not a hard CE bound; scope all direct frames and any stalls. Actual QMI clock/edge, RXDELAY, drive/slew, turnaround and full line tail require measured margin. ID timeout and failure deassert enable; external RUN required if CPU or bus stalls. Do not use SQNX 3us extended grade. No higher rate or cooldown until proof. No cache/CPU/DMA/core1 sharing until explicit coherency rules; current test uses uncached/untranslated secure alias 0x1c000000; verify security access and physical bank mapping. Full two-pass address pattern + inverse, writes and independent reads entire 8MiB; exact output 32MiB aggregate read+write. Stop after first mismatch and isolate; if hard fault, use external RUN. Test duration not a physical throughput claim.

GPIO reserved: GP0 UART TX, GP1 RX, GP2 enable, GP3 ARM sense; 26 exposed remaining. Candidate GP4–7 SPI0 + GP8 READY; GP9–15 peer PIO; GP16/17 I2C; GP18 SYNC; GP19–29 free. No actual client assigned in diagnostic; S3 board manifest and isolation remain DevBase. No third S3 GP-SPI. No PIO/DMAs allocated in diagnostics. Runtime provisional SRAM: <=128KiB firmware, 16KiB stacks, 64KiB pools, 32KiB descriptors, 16KiB control, 264KiB nominal margin; verify linker/live usage, SM program memory, DREQ/IRQ and dual-core ownership separately.

## Layout and bring-up gates

Suggested four-layer coupon with solid GND under QMI, U1 QSPI top edge near U3, U2 close beyond switch, minimal stubs and short return paths; place local caps at corresponding pads and RP core buck loop tight. QFN EP vendor land/paste review, correct SOP narrow 150mil and TSSOP orientation, regulator/oscillator/footprint verified. 3.3V and 1.8V routing distinct; scope pads tiny and passive; no high-speed connector breakout. No PCB layout, Gerbers, CPL or DRC yet. Never order.

R0 programme defined; R1 partial (exact source docs hash, A4 lot, LDO datasheet, reset/power thresholds and worst-case leakage missing); R2 candidate (editable legacy schematic needs import, netlist/ERC and footprint proof, SDK compile). R3/4 layout/assembly and fabrication HOLD. R5 cold rails with ARM absent, scope CE/clock/DQ startup and power-off, external SWD and safe idle, verify gate truth and warm reset/brownout; R6 authorized one tile ID and full range patterns, boundary tests, <=25MHz scope and measured rate, 100 cold/warm/rejoin cycles; R7–R10 client, dual-tile concurrency, mechanical/thermal and acceptance in DevBase. All physical gates HOLD. If unavailable bench, provide evidence checklist, never report PASS. Prior RP2040 #1/#2 remain untouched.

Second-pass blockers: switch may glitch during analogue power ramp; partial 1.8V rail failure not protected; warm resets may keep GP2 high; QFN/inductor/oscillator exact library/MPN unknown; translator/flash F1 not implemented; direct frame software timeout cannot guarantee CE; SDK compile/link map and actual KiCad netlist not yet observed. Before layout, review and close or explicitly reject each. No relaxation of gates, no unattended hardware action.

The additive [first-article checkpoint](first-article/README.md) supersedes the historic no-layout statements above. It does not change the analogue/reset gates.
