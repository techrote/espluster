# Electrical and architectural investigation

## CYD revision classes
R-PUBLISHED = third-party modified CYD reported to recognise APS6404L-3SQR-SN, approximately 4 MiB allocatable. Not evidence of the owner's exact board. R-DUAL = dual-USB original ESP32 board, unmeasured; multiple vendor/display/routing variants exist. R-UNKNOWN = any other module/board, reject automatic pin configuration.
Published pin reports disagree on RGB colour assignment; GPIO16/17 are generally LED-associated, GPIO4 another channel. Pin assignments must be measured; no assumption about LED colour. TFT/SD/touch often occupy both general-purpose SPI controllers plus matrix routing; display, touch, audio, SD and console share limited remaining pins. A connector count cannot establish revision or U4 continuity.

## U4 net hypothesis (not measured)
Conventional SOIC flash footprint, assuming standard ESP32-WROOM flash wiring. Numbers below are **SoC GPIO**, not module castellated pin number. Verify each before proceeding.

| U4 pad | hypothesis | action |
|---|---|---|
| 1 | flash CS0 / GPIO11 (CMD) | NO CONTACT; never use as RAM CE |
| 2 | flash DO / GPIO7, IO1 | candidate shared D1 |
| 3 | flash WP / GPIO10, IO2 | candidate shared D2 |
| 4 | GND | verify return |
| 5 | flash DI / GPIO8, IO0 | candidate shared D0 |
| 6 | flash CLK / GPIO6 | NO CONTACT in separate-clock population |
| 7 | flash HOLD / GPIO9, IO3 | candidate shared D3 |
| 8 | flash-domain 3.3 V | verify supply and matching flash IO voltage |

Proposed independent CE GPIO16 and CLK GPIO17, only after RGB loads/driver connections are isolated and SoC revision/config confirmed. Alternative shared-clock configuration is a distinct unimplemented revision, not a solder jumper to bridge active clock outputs. 3.3V and 1.8V parts must never be substituted. APS6404L-3SQR-SN is a candidate 64 Mbit SOIC-8 2.7–3.6 V part; verify exact suffix, revision, sourcing and timing before ordering. 40 MHz initial qualification; 80 MHz conditional on device/silicon/SDK support and actual board waveforms. The vendor's maximum clock is not an assembled board rating.

### Owner evidence gate
With all USB/power disconnected, discharge and confirm 0V, identify module silkscreen, PCB revision, U4 pin-1 mark and orientation; obtain perpendicular scaled board images, pad width/pitch/length, component/enclosure clearance. Measure continuity of each U4 pad to module pin and GND/rail, and resistance to adjacent pads, rail and ground, recording actual readings (not just beep). Measure LED resistor endpoints for GPIO16 and 17. Do not probe powered flash bus with meter continuity mode. On stock board only, qualified operator measures U4 supply vs ground under normal boot, using high-impedance probe, verifies flash rail and absence of unexpected rail domains. No solder or firmware changes before review. A photo alone is not a routing proof. Confirm exact flash chip/module and SoC revision from existing diagnostics.
Gate: documented mapping plus independent review, boot flash baseline, no unapproved loads, power sequencing and reset-bias analysis, effective decoupling, SI and mechanical review, ERC/DRC, then controlled first article. A pull-up on CE is a hypothesis, not an independent hardware reset guarantee. Do not connect auxiliary separately powered devices to the flash pins.

## ESP32 RAM semantics
SPI0/SPI1 share the external memory pins; SPI1 participates in memory/flash operations, not an unused general purpose bus. Host cache/MMU provide at most 4 MiB mapping on original ESP32. Physical 8 MiB does not guarantee full heap access. Himem 32 KiB bank mapping may recover additional capacity subject to IDF configuration and target revision. Keep DMA buffers/descriptors, time-critical interrupt state, stack and flash-operation paths internal. Flash cache disable makes PSRAM inaccessible. Large scans can displace flash instructions/data in shared cache. No external BSS/stack in first diagnostic. PSRAM init runs before app_main, so a build-time opt-in is required; absent-memory handling does not make an incorrectly wired device safe. Rev0 silicon cannot use mapped external RAM per Espressif documentation. 80 MHz may consume an additional SPI host depending on silicon, RAM and clock configuration; inspect actual pinned Kconfig and driver, not just a menu screenshot.
No efuse changes.

## Computational host architecture
At parent #18, runtime/compute/targets/esp32s3/main/main.c uses a *physical slave*, mode 0, DMA, explicit ARMC, 1024-byte FR_SLOT and separate REQ/READY/STOP/DONE. The RP2350 is physical master. runtime/compute/transport-resources.json confirms four worker ports across two tiles and internal SRAM DMA staging. Logical client/master terminology is not the electrical role. Preserve encoded FR/CM protocol, generations, epochs, replays and quarantine. Existing resident_client.c, fir_client.c and client_demo.c are reusable logical workloads.
Original ESP32 SPI slave DMA restrictions differ: mode 1/3 preferred, mode 0 requires changed sampling timing; MISO may drive when CS inactive. No direct substitution of S3 pin map. Dedicated bus or qualified MISO gating, changed matching peer timing if required, eight-signal allocation, reset containment and measurement are prerequisites. SD/touch/display sacrifices require explicit owner choice. No repurposing SPI0/1. Direct candidate is blocked rather than silently compile-time driving unverified pins.
Hierarchical: CYD UI exchanges bounded application commands and observations with S3 over dedicated UART or wireless transport, S3 retains full existing worker handshake and resident objects. Avoid putting UART0 USB bridge and independent drivers in contention. GPIO22/27 expansion is a candidate after measurement, GPIO35 input only. Wireless is a candidate for control/observations, not guaranteed audio deadlines. S3 admission untouched. No competing protocol; bridge must forward bounded operations with per-session epochs, integrity, explicit timeouts and request backpressure. Capability contract is an application-side discovery model, not a new FR wire format.

## Memory peripheral
Start with isolated SPI fixture and dedicated RP2350 SRAM response buffer. No boot flash integration, no existing native QMI domain changes. A synthetic fixed command/read window is not native PSRAM compatibility. Model sweeps 150 MHz assumed PIO clock with ideal 4- and 6-instruction bit/nibble loops. At 40 MHz only 3.75 PIO cycles per host clock, at 80 MHz 1.875. These bounds exclude synchronisers, phase uncertainty, pad/setup, CS tri-state, DMA stalls and memory lookup. Dummy interval (six clocks as illustrative only) must include complete address-dependent response preparation. Quad nibble response still requires per-clock deadlines. An FPGA/CPLD or conventional RPC only merits investigation after a measurable advantage. No RP2350 PIO endpoint implemented or qualified in this initial checkpoint.

## Exclusive memory ownership
Keep MEMTILE-18 integrated and independent, do not connect it to 3.3 V hosts. MEMTILE-33 conceptual design shares only logical test contracts. Native heap surrender requires all tasks/ISRs/speculative accesses fenced and cache written back then invalidated with documented controller support. No proof for general ESP32 live heap; reject it for this checkpoint. Dedicated explicitly controlled external memory not part of normal cache/allocator, with hardware authority and break-before-make, is the only continued lab candidate. Hardware must deassert both selects and isolate all signals on async reset, partial power, debugger halt or timeout. Software flags are insufficient. The model deliberately implements only logical events: reset/fault means neither master granted and quarantine; fresh external session and verified release prerequisites. It is not a circuit or proof of reset cutoff. Compare handover overhead against *resident* workloads, not only repeated bulk copy. Resident objects require neither full input upload nor output download every frame.

## Physical design and qualification
Native schematic/placement sources are early bench-coupon candidates, not physical drop-in dimensions. No copper paths, stack-up, ERC, DRC, signal integrity, manufacturing exports or order. Verify exact mechanical pad geometry before compact solder-down. No power from an independent supply; no contact to U4 flash CS/CLK. Pull-up/series values provisional, decoupling layout and effective capacitance unverified. C/R exact orderable MPNs pending BOM closure. Unpopulated/disabled means physically not attached to U4 (DNP memory alone does not eliminate bus stubs). Keep retained first-article PCB and P0–P7 dispositions untouched.

Firmware tests internal and allocated external heap, whole-range unique pattern with complement, reverse verification, walking bits, bounded chunk timings (sequential only) and absent-memory reporting. No Himem boundary tests, concurrency stress, physical resets, audio or display workload measurements yet. Distinguish heap largest-block vs physical memory vs free total. No claimed physical throughput. Add cache-stride/random and application load campaigns after stock and PSRAM40 builds, known hardware, and measurement gate. Reuse cyd-diviner/actual application workload fixtures in successor after source recovery; not inspected here.

## Successor decisions
CYD-U4-FIRST-ARTICLE-002: highest priority, conditional on owner continuity/geometry, actual firmware builds, exact part and native CAD validation.
MULTI-HOST-COMPUTE-CONVERGENCE-002: parallel hierarchical prototype; actual bounded bridge and application deadlines, direct host only after electrical pin/timing feasibility.
MEMORY-PERIPHERAL-RENAISSANCE-002: not yet justified for live cache-backed use; isolated low-speed PIO lab may falsify the assumptions.
EXCLUSIVE-MEMORY-OWNERSHIP-002: HOLD; require dedicated memory, independent hardware containment and measured crossover against resident RPC.
