# PSRAM characterisation and memory appliances

**Disposition: Experimental / Draft / HOLD.** The mission provides executable firmware, configuration profiles, host integrity tests and build qualification. It has not operated a board, measured memory bandwidth, verified temperature stability, or admitted a clock profile for physical use.

## Hardware and supported-mode boundaries

The selected SDK is **ESP-IDF v5.5.1**, commit `fcae32885b0296b32044cb99ecbdc50d98dddb83`. New laboratory targets use that pin; inherited firmware remains on its existing SDK until separately ported.

The [official Espressif supported-mode tables](https://docs.espressif.com/projects/esp-idf/en/v5.5.1/esp32s3/api-guides/flash_psram_config.html) distinguish quad SDR from octal DDR and couple flash/PSRAM clock choices. The [selected SDK Kconfig](https://github.com/espressif/esp-idf/blob/v5.5.1/components/esp_psram/esp32s3/Kconfig.spiram) exposes quad 120 MHz directly, while octal 120 MHz requires experimental features. A supported controller mode is not proof that an unidentified board or memory component is stable at that speed. Octal 120 MHz timing depends on startup calibration and temperature; its separate profile enables periodic temperature-based timing adjustment.

| Configuration | Laboratory overlay | Flash/PSRAM request | Status and constraint |
|---|---|---|---|
| No PSRAM control | `sdkconfig.defaults` | Quad flash 40 MHz, PSRAM disabled | No PSRAM presumed on an unnamed SuperMini |
| Quad PSRAM 40 | `sdkconfig.quad40` | Flash 40 / PSRAM 40 | Conditional F4R4 stock-board profile |
| Quad PSRAM 80 | `sdkconfig.quad80` | Flash 80 / PSRAM 80 | Components must support both requests |
| Quad PSRAM 120 | `sdkconfig.quad120-conditional` | Flash 40 / PSRAM 120 | SDK-supported F4R4 pairing; isolated physical campaign |
| Octal PSRAM 40 | `sdkconfig.octal40` | Quad flash 40 / octal PSRAM 40 | Conditional F4R8 profile |
| Octal PSRAM 80 | `sdkconfig.octal80` | Quad flash 80 / octal PSRAM 80 | Conditional F4R8 profile |
| Octal PSRAM 120 | `sdkconfig.octal120-EXPERIMENTAL` | Quad flash 120 / octal PSRAM 120 | Experimental; verified 120 MHz/HPM flash, temperature tuning and recovery image required |

The quad 120 profile deliberately retains 40 MHz flash, a supported F4R4 combination. Flash 80/quad-PSRAM 120 is not an allowed pairing in the selected table. The octal 120 profile must not be applied to ordinary 40/80 MHz-only flash hardware. These defaults assume quad flash; octal-flash boards require a separately identified F8R8 profile. Classic ESP32 PSRAM 120 and ordinary ESP8266 native memory-mapped PSRAM are not admitted by this work.

The selected SDK distinguishes the flash runtime request from ROM boot-header metadata. Its [esptool Kconfig](https://github.com/espressif/esp-idf/blob/fcae32885b0296b32044cb99ecbdc50d98dddb83/components/esptool_py/Kconfig.projbuild) deliberately stores `CONFIG_ESPTOOLPY_FLASHFREQ="80m"` when `CONFIG_ESPTOOLPY_FLASHFREQ_120M=y`. The checker validates both fields independently. Its initial rejection of this legitimate combination was a host-validator defect, now corrected with the adverse receipt retained. Neither field is a measured peripheral clock. The HPM-enabled build also emits the SDK's dummy-cycle/bootloader compatibility warning; exact flash support and a matched compatible bootloader remain explicit physical prerequisites.

The theoretical signalling ceilings remain analytical: quad SDR 40/80/120 MHz gives 20/40/60 MB/s, while octal DDR gives 80/160/240 MB/s. Cache misses, transaction overhead, shared memory paths and concurrent access determine application throughput. No measured bandwidth is substituted for these ceilings.

## Stock-board evidence

For the user-selected Matrix **FH4R2** variant, [Espressif's datasheet Table 1-1](https://documentation.espressif.com/esp32-s3_datasheet_en.pdf) identifies 4 MB quad flash and 2 MB quad PSRAM. The [current generic Matrix documentation](https://docs.waveshare.com/ESP32-S3-Matrix) lists 4 MB flash but omits a PSRAM statement; the actual package marking therefore remains necessary. The [current GEEK documentation](https://docs.waveshare.com/ESP32-S3-GEEK) identifies RH2, 16 MB flash and 2 MB PSRAM; older documentation says R2 and contains a contradictory stray 8 MB statement. The selected candidate is therefore **a separately identified RH2/R2, 2 MB quad-PSRAM GEEK**, with the exact physical revision still required. Its 240×135 screen is not the native 320×240 CYD display baseline.

No PSRAM capacity, flash mode, voltage or pin assignment is inferred from the commercial phrase “S3 SuperMini.” The parent hardware matrix holds conditional variants until GFX-P0 records package markings, board revision, boot logs and detected resources. The memory target does not claim a physically observed inventory.

## Executable memory laboratory

Source: [`targets/s3-memory`](../../runtime/graphics/targets/s3-memory). It builds a display-independent memory characteriser or an explicitly addressed resident memory appliance. It does not initialise display pins, wire a shared SPI bus, start Wi-Fi, write flash, change eFuses or operate an external memory interface.

The characterisation firmware remains idle after startup. An externally assigned 16-hex run token identifies evidence; it is not authorisation and does not replace the DevRig lease. Commands are finite:

```text
IDENT 0123456789abcdef
BENCH 0123456789abcdef 3 1048576
```

`BENCH` admits 1–5 repeats and maximum blocks 4096–4194304 bytes. It screens 4 KiB, 16 KiB, 64 KiB, 256 KiB, 1 MiB, 2 MiB and 4 MiB sizes up to the selected cap, at aligned and one-byte-offset addresses. A size requiring unavailable memory is recorded as an allocation skip. The firmware has a campaign deadline checked between bounded workloads; it is not an indefinitely running soak test.

Implemented operations include sequential volatile reads, memset writes, copies with full comparison, pseudorandom addressed reads, short strided bursts, mixed flash-rodata/memory reads, two CPU cores working on independent buffers, PackBits decode from PSRAM into PSRAM, and actual frame-ring allocation. Integrity patterns cover address-derived values, walking-one, walking-zero and deterministic pseudorandom values; each walking pattern runs all 32 phases so every bit position in a word is exercised. The checker records all mismatches, the first offset/value pair and a CRC. Guard bytes detect overwrite outside the selected span. Corruption ends the run and prevents another benchmark admission in the same boot.

The dual-core path has finite start/join waits. If worker creation is partial or completion ownership cannot be established, its storage and event resources remain quarantined. No timeout releases a buffer that may still be referenced. CPU-only completed tests can safely free their allocations; that fact does not extend to unrelated display DMA buffers.

The identity record reports detected PSRAM, allocator-integrated bytes, free bytes, largest free block, internal reservation, chip revision, core count and requested PSRAM clock independently. Each raw sample includes elapsed microseconds, operation/working-set/alignment, checksum, heap observations and stack high-water. A temperature reading is included only when the sensor can be installed/read; otherwise it is null. Timing tuning may already own the sensor on an experimental profile. External temperature evidence is still needed when requested by the physical campaign.

The ring-capacity probe allocates actual 153,600-byte RGB565 frames and 76,800-byte index frames while keeping a 64 KiB reserve. It reports allocation count, payload bytes and allocator consumption separately. Its label is `standalone_lab_no_network`; this is not a prediction of the capacity available after a full game, networking stack or decoder has been loaded. The probe is capped at 64 frames and reports when that cap, rather than available memory, terminates it.

## Console and failure boundaries

The memory target uses the selected SDK's USB Serial/JTAG driver directly. All read, write and TX-retirement calls receive zero-wait timeouts; a foreground wrapper enforces one absolute 250 ms deadline. The inspected driver uses the supplied timeout for its mutex and ring-buffer operations. Ordinary stdio device I/O has been removed from active campaigns; logging is disabled and there is one console owner. Formatting still uses bounded `vsnprintf` into a static buffer.

A truncated or timed-out telemetry write is sticky and fails the campaign. The capture must require a complete matching end record; missing/truncated output cannot be treated as success. Telemetry occurs outside each timed memory operation. It still affects inter-sample thermal/cache conditions, so these microbenchmarks must not be described as a clean integrated display pipeline measurement. Quiet whole-pipeline throughput and display-concurrent testing remain separate work.

Six host fault-model tests compile the actual console adapter against a deterministic driver substitute. They cover successful I/O, blocked TX, blocked TX retirement, formatter overflow, an already-owned peripheral and driver-install failure. Both blocked paths reach the 250 ms failure boundary, and every driver timeout argument is asserted zero. This is evidence of the wrapper's failure semantics, not a physical USB reliability or throughput measurement. Startup text is queued without waiting for an attached reader; the first requested identity response and later active commands use the bounded flush.

Firmware startup and ESP-IDF PSRAM bootstrap occur before command admission. Experimental timing firmware can therefore fail before the menu appears. The separate recovery image and owner-approved physical procedure are prerequisites, not features that make an unsupported clock safe.

## Explicit memory backends and read-ahead

[`gfx_block_store.c`](../../runtime/graphics/memory/gfx_block_store.c) supplies synchronous bounded 960-byte reads/writes over an explicit capacity and generation. It can represent internal memory, flash, a file or an admitted peripheral memory backend without exposing a remote pointer. A two-line read cache offers explicit prefetch, hit/miss/backend-byte counters and generation checks. The owner invalidates caches before writes or rebinds. Backend failure quarantines the cache rather than reusing uncertain contents.

The block-stream helper checks cancellation generation, total extent and final CRC. A failed open invalidates the previous stream; cancellation or backend failure prevents subsequent publication. Host tests deliberately inject bit flips, bad generation, out-of-range access, readonly writes, cancellation, bad stream CRC and failed storage callbacks. These establish software behaviour, not physical flash/microSD/PSRAM performance.

Remote banks retain separate addressing, ownership and synchronisation. These adapters do not make MEMTILE, cordwood or CYD U4 memory coherent shared RAM. The experimental hardware's electrical HOLD and bus-isolation prerequisites remain unchanged.

## S3 resident memory appliance

Build with `GFX_MEMORY_ROLE=appliance`. `ARMM` admits externally supplied client/bank identities, their epochs and a bounded page-aligned capacity. The service allocates a native PSRAM bank when capacity is available, or internal SRAM when explicitly possible. It preserves the inherited ESPluster 1024-byte slot, 960-byte block, CRC, owner, generation, replay and sequence contracts.

```text
IDENT 0123456789abcdef
ARMM 0123456789abcdef 1 2 101 201 1048576
X <2048 lowercase hex characters encoding one ESPL v0 slot>
STOP
```

The console's `X`/`Y` envelope is for inspection and repeatable bring-up; it is not a high-throughput interconnect result. The session ends after 600 seconds or a 5-second incomplete-slot timeout, and cannot silently rearm with reused epochs. The firmware opens no physical SPI transport. The supplied host client/capture tools can generate and verify the unchanged packets after later physical authorisation.

## ESP8266 appliance

[`targets/esp8266-appliance`](../../runtime/graphics/targets/esp8266-appliance) defines separate SRAM and immutable-flash firmware environments. It pins PlatformIO espressif8266 v4.2.1, Arduino core 3.1.2 and its Xtensa toolchain. The `esp12e` 4 MB/80 MHz CPU/40 MHz flash profile is conditional; it does not identify an owner's board. No external PSRAM pins or native memory-mapping are assumed.

The SRAM role offers an 8 KiB resident bank. The flash role imports one sealed object over an explicitly addressed read callback; allocation/mutation opcodes are denied. Both use the inherited protocol. Legacy `FR_HELLO` advertises generic v0 features for compatibility, so a client must also check the narrowed appliance role record and `write_permitted` field. A generic feature bit does not authorise flash writes.

The Arduino core's ordinary UART write contains an unbounded FIFO wait. This firmware uses a single-owner FIFO adapter with an explicit deadline instead; SDK debug output is disabled. It performs no `Serial.write`, `printf` or `flush` calls after admission. Wi-Fi persistence is disabled before the radio is put to sleep; no filesystem is mounted or autoformatted.

The immutable payload can be generated from the actual corpus:

```sh
python3 runtime/graphics/targets/esp8266-appliance/embed_sequence.py \
  build/corpus-screen/manifest.json --frames 16
```

The default 16-frame Crystal Run fixture is 612,762 bytes of exact INDEX8/LZ4 assets and palette, with SHA-256 `15cdc35526da7dbe7475a67cbc4e41f7fddbc10a8917da5600f05f65c3880b77`. A JSON catalogue records each frame's explicit offset, size, codec, palette identity and reference hash. Generated C/data files are excluded from source control to avoid duplicating reproducible corpus storage; the firmware build receipt must retain their identities. A tiny synthetic fallback exists only for compilation smoke checks and must not be sold as an authentic streaming benchmark.

The earlier 20-frame payload was 773,042 bytes, SHA-256 `c273ca2569af5abbdb481fc3ce63effaabc864439e52caaa316c140e5d42b603`. Its actual flash-target CI build at source `7ebfe40e11cf06a52a04b442f73a78e6e041e35f` failed the application mapping: 1,050,483 bytes exceeded 1,044,464 bytes by 6,019. The SRAM target compiled in that run. This is a retained resource limit, not a physical throughput result. Reducing only the resident fixture to 16 independent native frames removes 160,280 payload bytes; final target receipts establish the resulting image and memory use.

ESP8266 participation has **not earned a performance admission**. UART 115200 with an ASCII hex envelope is unsuitable for native real-time frame streaming. Flash capacity can be useful for preloading compressed clips, but useful payload bandwidth, host CPU cost, serial/SPI/Wi-Fi alternatives and economics still require measurement. Wireless, microSD and explicit external SPI PSRAM backends remain unimplemented hardware paths in this delivery.

For this implemented diagnostic path, a maximal read exchanges one 2,051-character request and one 2,051-character reply. At 115,200 baud, 8-N-1 and sequential request/reply operation, serialization alone takes at least 0.3561 seconds per 960 useful bytes: an analytical ceiling of about **2.70 kB/s**. The 612,762-byte fixture therefore needs at least 639 reads and about **227.5 seconds** just for serial characters, before host/core processing. This rules out native cinematic streaming through the delivered envelope. It motivates a compact binary or bulk-data transport before further performance claims; the existing implementation remains useful for bounded protocol and immutable-storage qualification.

## Build checking and physical handoff

The profiles file records hardware conditions; `verify_profile.py` reads the **expanded** sdkconfig and fails mismatched/ignored mode or clock settings:

```sh
python3 runtime/graphics/targets/s3-memory/verify_profile.py s3-quad80 path/to/sdkconfig
```

Negative controls apply the actual quad40 expanded config to the quad80, octal40 and no-PSRAM profiles. All three are rejected, while its own quad40 profile passes. These checks establish that incompatible configuration identities cannot silently earn a passing receipt.

Build success is a target resource observation. Consult the final board-specific receipts for actual binaries, source/configuration hashes and compiler output. No configuration should be called physically qualified until its source-matched GFX-P campaign passes in issue #29 under the owner-approved board lease.

Still unmeasured: all memory bandwidth/tail latency, actual board PSRAM capacity, cache-cold access, display-DMA contention, simultaneous storage/networking, microSD, mixed flash writes, extended fragmentation, repeated cold boots, ten-minute playback, experimental-clock endurance, temperature/power and physical recovery. The next finite campaigns should establish 40/80 MHz controls before any supported 120 MHz request, preserve every corruption/timeout, and compare three matched repetitions per finalist. A faster corrupt configuration is a failed configuration.
