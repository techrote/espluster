# Rev-A electrical design review

## Reference basis

RP2350A is QFN-60 7×7 mm and has a dedicated QSPI IO supply; current Raspberry Pi documentation lists QSPI_IOVDD as nominal 1.8–3.3 V and provides an official RP2350A Minimal KiCad reference. APS6404L-SQN-SN is the 64 Mbit / 8 MiB SOP-8 part, with a 1.62–1.98 V supply and QSPI/QPI up to 144 MHz. Rev-A therefore selects a nominal 1.8 V common QSPI/PSRAM rail for each bank. This is a design choice, not a claim of qualified maximum QMI clock.

The default first memory population is A-MEM: continuous nominal 1.8 V to both RP QSPI_IOVDD and PSRAM VDD. A-PG uses a mutually-exclusive alternative source path and remains experimental. The design does not depend on QSPI_IOVDD=0 V for normal first-article boot.

## Per-tile architecture

1. External regulated 3V3 feeds RP IOVDD, USB/OTP supply and regulator input. VREG analogue input is RC-filtered per reference intent; ADC supply is separately filtered/decoupled.
2. RP internal buck generates core DVDD through the specified 3.3 uH inductor. Keep switch loop compact.
3. Two alternative AP2112K-1.8 footprints represent static and experimental power-gated QSPI supply. Exactly one source and one corresponding 0-ohm selection link is assembled. This makes the as-built state visible in BOM/CPL rather than relying on a field jumper.
4. Selected 1V8_QSPI rail powers both QSPI_IOVDD and APS6404L VDD. 1uF + 100nF at PSRAM; local decoupling at RP QSPI supply. Test point adjacent to GND.
5. Six QMI signals route directly between the paired ICs with no series switching in A-MEM. Test pads are measurement-only and kept stub-minimal.
6. SWD/RUN is independent per RP. Fabric ports are independent of QMI and use 3V3 Bank0 GPIO.
7. A-SAFE is a DNP-memory build but retains a valid QSPI_IOVDD rail. It exists for debug/fabric bring-up, not to emulate the final memory load.

## Layout contract

Four layers: L1 components/high-speed, L2 uninterrupted GND, L3 power/slow control, L4 low-speed/fabric as needed. Place each PSRAM immediately adjacent to its RP QSPI side and its rail capacitors. Place core inductor/caps at regulator pins. Do not cross L2 splits because L2 has none under QMI/fabric clocks. Route QMI on one layer where practical; if vias are unavoidable, use the same transition style and adjacent return via. No length-matching fiction before actual placement: constrain compact topology first and record post-route lengths.

Rev-A design rules intentionally exceed current JLC regular minima: 0.15/0.15 mm general signal/space, 0.30 mm finished drill target with 0.60 mm via diameter, 0.30 mm copper-to-routed-edge target. Fine QFN escape may locally use smaller geometry only when the final DRC rule documents it and remains inside JLC's published multilayer capability.

## Fabric contract

Each RP exposes two primary S3 worker ports. Physical RP remains SPI clock master in TRANSPORT-003; logical memory client/server orientation is independent. Each port reserves SCK, CS, MOSI, MISO, REQ, READY, STOP, DONE. RP-driven edges receive optional source-series footprints; receiver-side idle bias is provided at the connector/worker side where applicable. No shared MISO bus in Rev-A; point-to-point segments.

## Test access

Per tile: 3V3, GND, 1V1/DVDD, selected 1V8, RUN, SWCLK, SWD, QMI CS, CLK and DQ0..3 plus fabric handshake test access. Pads are for controlled bench probing; QMI pads must not add long stubs.

## Explicit non-closures

This review does not establish: actual assembled rail stability, QMI signal integrity, maximum clock, PG-domain safety, S3 Z-clearance, final cordwood stack pitch, JLC stock at order time, or physical qualification. Those remain gates, not waivers.
