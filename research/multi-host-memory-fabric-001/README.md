# ESPLUSTER — MULTI-HOST-MEMORY-FABRIC-001
## Initial implementation checkpoint — Draft / HOLD

**Not an electrical release, fabrication package, validated host port, or physical performance result.**
This additive research lane is based on PR #18 (resident compute). No changes to existing S3/RP2350 firmware, pin assignments, first-article sources, safeguards or workflows. PR #23 and its successor #24 are references, not inherited electrical approvals.

### Source ledger (retrieved 2026-12-04)

| PR | Exact head | Treatment |
|---|---|---|
| #16 | 501ce8f34a75a1dc9f31a027c6c105bd82f009db | dual-tile hardware reference |
| #17 | 347207ee256c089deffbcd38a601636bb1e7d6a9 | inherited architecture |
| #18 | a10f71d661c7e0d7a5c7518700438345ec3dd106 | exact research parent |
| #23 | 5ec3c29708e69d7c1ebf49811fea69a2c19c99d2 | isolation reference, electrical HOLD |
| #24 | b047ece16c20b72552b0b843057a53743ba6db50 | reset interlock reference, electrical HOLD |

Sources: [CYD independent experiment](https://8dcc.github.io/hardware/esp32-cyd-psram.html), [ESP-IDF external RAM](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/external-ram.html), [Himem](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/system/himem.html), [ESP32 SPI slave caveats](https://docs.espressif.com/projects/esp-idf/en/v5.3/esp32/api-reference/peripherals/spi_slave.html), [ESP-IDF original ESP32 PSRAM Kconfig](https://github.com/espressif/esp-idf/blob/master/components/esp_psram/esp32/Kconfig.spiram), [AP Memory APS6404L-3SQR Rev 2.7](https://www.apmemory.com/en/downloadFiles/032411212009597427). External web sources are retrieval-date references, not vendored or hash-pinned documents. IDF build baseline inherited from #18: v5.4.2, f5c3654a1c2d2a01f7f67def7a0dc48e691f63c0; exact target compilation remains required.

### Reproduce

- `node model.cjs` (Node.js 18+ on Windows/Linux): deterministic abstract state tests, bus and handover cost sweep; no external package dependencies. JSON stdout. No physical claims.
- `hardware/CYD-U4-MEM.kicad_sch` and `hardware/CYD-U4-MEM.kicad_pcb`: native provisional schematic and placement-only board. No trace routing; no ERC/DRC executed; no mechanical-fit or manufacturing claim. The board is a short-wire bench coupon, not a verified drop-in footprint.
- `firmware/cyd-memory`: isolated ESP-IDF diagnostic project; default stock profile, optional PSRAM40 build profile. See firmware README. SDK build NOT_RUN at this checkpoint.
- `hardware/connection-contract.json`: logical connectivity and required isolation. U4 pin 1 and pin 6 are not contacted in the separate-clock design.
- `ENGINEERING.md`: board identification, host compatibility and qualification decisions.
- `model-evidence.json`: output of the exact model executed during source assembly.

### Admission state

Native RAM adapter: conditional on revision measurements and electrical/CAD closure.
CYD/S3 hierarchical host: preferred computational successor, not yet a working bridge.
Direct CYD physical worker: blocked on pin allocation, mode/edge compatibility and isolation.
Memory peripheral: isolated low-speed synthetic experiment only; no native cache-compatible endpoint demonstrated.
Exclusive ownership: model only, no switching design authorised for live native flash/PSRAM.
No fabrication, flash programming, OTP, production merge or physical acceptance.
