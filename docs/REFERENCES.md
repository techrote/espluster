# References and evidence conventions

Vendor references consulted or identified for follow-up, 2026-11-30. Use chip-specific documentation and pin a specific ESP-IDF release in implementation; links using latest can change. Data sheets describe chip capability, not the PCB design, regulator, RF or exposed pins of a third-party SuperMini.

## Primary technical sources

- [ESP-IDF S3 SPI master](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/peripherals/spi_master.html) — two user SPI controllers, hardware CS count, DMA/transaction costs and modes.
- [ESP-IDF S3 SPI slave](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/peripherals/spi_slave.html) — full duplex, queued transfers, READY handshake, alignment, documented clock ceiling.
- [ESP-IDF C3 SPI slave](https://docs.espressif.com/projects/esp-idf/en/latest/esp32c3/api-reference/peripherals/spi_slave.html) — corresponding C3 details, native pin map.
- [S3 SPI slave HD](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/peripherals/spi_slave_hd.html), [C3 SPI slave HD](https://docs.espressif.com/projects/esp-idf/en/latest/esp32c3/api-reference/peripherals/spi_slave_hd.html) — hardware command protocol, half-duplex operation and DMA.
- [S3 GPIO](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/peripherals/gpio.html), [C3 GPIO](https://docs.espressif.com/projects/esp-idf/en/latest/esp32c3/api-reference/peripherals/gpio.html) — reserved pins, strapping, matrix and USB; consult exact variant.
- [S3 hardware layout guidelines](https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s3/pcb-layout-design.html) — exposed pad/vias, RF clearance, power and USB layout.
- [C3 I2S](https://docs.espressif.com/projects/esp-idf/en/latest/esp32c3/api-reference/peripherals/i2s.html), [S3 I2S](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/peripherals/i2s.html) — DMA and shared-clock full duplex, supported configurations.
- [S3 UART](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/peripherals/uart.html), [C3 UART](https://docs.espressif.com/projects/esp-idf/en/latest/esp32c3/api-reference/peripherals/uart.html), [S3 I2C](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/peripherals/i2c.html) — alternative interfaces; verify exact rates and modes.
- [ESP32-S3 datasheet](https://www.espressif.com/sites/default/files/documentation/esp32-s3_datasheet_en.pdf), [ESP32-C3 datasheet](https://www.espressif.com/sites/default/files/documentation/esp32-c3_datasheet_en.pdf), [ESP32-C6 datasheet](https://www.espressif.com/sites/default/files/documentation/esp32-c6_datasheet_en.pdf), [ESP32-H2 datasheet](https://www.espressif.com/sites/default/files/documentation/esp32-h2_datasheet_en.pdf) — chip capability reference; inspect exact part and revision before hardware.
- [S3 ESP-IDF API reference](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/index.html), [C6 ESP-IDF API reference](https://docs.espressif.com/projects/esp-idf/en/latest/esp32c6/api-reference/index.html) — USB, TWAI, temperature sensor, PARLIO and SDIO options for follow-up; exact support to be verified in respective mission.
- [ESP-IDF examples](https://github.com/espressif/esp-idf/tree/master/examples/peripherals) — starting points only; pin version and respect upstream licenses.

## Origin and evidence boundaries

Owner discussion: stackable C3/S3 SuperMinis, history of underclocking from overheating, rear thermal via/copper busbar approach, short cordwood wiring, global SPI plus private SPI pairs, S3 preference at £3, C3 tiny OLED at £2.66, and CYD interface devices. Earlier alternatives (nearest-neighbour SPI, UART chains, shared buses, I2S streaming, wireless gateways and heterogeneous C3/C6/H2 experiments) preserved. No exact PCB pinout or schematic was supplied, so symbolic assignments and staged qualification are intentional.

Use these labels consistently:
- **Vendor capability:** source specification; not an achieved physical measurement.
- **Derived:** arithmetic or model, with assumptions, units and direction.
- **Target:** proposed engineering objective; not a pass.
- **Measured:** raw run evidence with exact provenance and conditions.
- **HOLD:** not demonstrated, unavailable hardware or incomplete evidence.
- **Owner preference:** design direction, not electrical qualification.

Exact board diagrams, part ratings, buffer/regulator data sheets and physical evidence should be added to the repo when identified. This baseline is documentation only.
