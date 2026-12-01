# Target diagnostic build — NOT executed in this session

- Raspberry Pi Pico SDK tag **2.1.1**, including submodules: https://github.com/raspberrypi/pico-sdk/tree/2.1.1
- Arm GNU Toolchain **13.3.Rel1**, CMake 3.13+ and Ninja. Record exact version output and SDK commit including submodule SHAs before qualification.
- Use a fresh build directory and explicit `PICO_SDK_PATH`; no overclock. Generic boot2 03h/div8 is a candidate only. Verify exact 1.8 V flash ROM and boot2 compatibility, QSPI pad threshold initialization, XOSC and clock before physical use.
```sh
git clone --branch 2.1.1 --recurse-submodules https://github.com/raspberrypi/pico-sdk.git pico-sdk-2.1.1
export PICO_SDK_PATH="$PWD/pico-sdk-2.1.1"
cd firmware/rp2040-ramserver
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
node host/test.mjs
node host/diagnostic-test.mjs
node host/model-perf.mjs
```
Build the safe-idle target first. **No flashing until full schematic review, rail and flash boot gates pass.** The destructive build requires a separate directory with `-DRAMSERVER_ENABLE_DESTRUCTIVE_DIAG=ON` and explicit T over USB console after verified cold power-up with clients disconnected. It overwrites three 12 B ranges on each chip. Program and scope one chip on a reversible bench first, then all four. Abort on any ID mismatch, CE fault, or corruption; cold power cycle, investigate, no automatic retry. SWD probe must support 1.8 V target I/O. No physical device was flashed by this mission.

The 11-instruction program uses mode-0 single-bit SPI 15.625 MHz (125 MHz /2 /4), two PIO blocks, one state machine and two DMA channels per bank. At most 11 frame bytes including 4-byte command/address, 7 bytes data. Preload TX count + at most 3 words (including boundary sentinel); RX 3 or fewer words, fits FIFO despite stalled DMA. CE low theoretically ~5.65 us at 125 MHz; prove at pads under clock variation and faults. DMA is used for FIFO staging, not streaming. No quad mode, DMA concurrency, client transport, management I2C or target service scheduler. The two banks are accessed sequentially by this diagnostic. Runtime mode transition, fast bounded QPI, RX input synchronizer timing and hardware CS fail-safe still need engineering. No third S3 controller assumption.
