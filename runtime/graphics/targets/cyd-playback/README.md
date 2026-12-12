# Standalone CYD prepared-frame playback laboratory

**Experimental / Draft / HOLD. Build-only delivery. No board execution occurred in the cloud mission.**

This ESP-IDF 5.5.1 application displays immutable native 320×240 prepared frames using a dedicated SPI2 bus. It provides a serial interactive benchmark menu, finite transfer waits, retained raw frame records and explicit buffer quarantine. It does not import the donor LCD/touch driver or its indefinite waits.

The default profile is the classic ESP32 CYD with the named ILI9341_2 panel configuration: SCLK14, MOSI13, DC2, CS15 and backlight21. MISO is disabled because this first transport implementation does not claim GRAM readback. The touch bus, radio and auxiliary processors are not initialized. The board and panel must still be identified before a later physical campaign.

## Build

Use ESP-IDF **v5.5.1**, commit `fcae32885b0296b32044cb99ecbdc50d98dddb83`. The inherited compute/fabric firmware remains on its own SDK; this project does not change it.

From an activated IDF terminal in this directory:

```powershell
$gfxSource = git rev-parse HEAD
idf.py -B build-cyd40 -D "SDKCONFIG=build-cyd40/sdkconfig" -D "GFX_SOURCE_SHA=$gfxSource" build
```

The app build is gated against a `0x140000`-byte partition extent. The supplied partition CSV is a **build constraint**, not authorization to write a partition table. The deliverable is the app binary and its exact source/configuration receipt. A later operator must inspect the actual board's boot and partition state; do not follow IDF's automatically printed whole-flash recipe.

Create the isolated experimental display-clock image separately:

```powershell
idf.py -B build-cyd80-experimental -D "SDKCONFIG=build-cyd80-experimental/sdkconfig" -D "GFX_SOURCE_SHA=$gfxSource" -D GFX_LCD_HZ=80000000 -D GFX_ALLOW_EXPERIMENTAL_80MHZ=ON build
```

The standard 40 MHz build refuses runtime clock requests above 40 MHz. The experimental image permits 20, 26.666667, 40 and 80 MHz requests. The driver-computed clock is reported independently of the request; neither is an electrical clock measurement.

`EXTERNAL_SPI_ILI9341` is a conditional build interface, not a qualified S3 board profile. It requires explicit `GFX_LCD_SCLK`, `GFX_LCD_MOSI`, `GFX_LCD_DC`, `GFX_LCD_CS` and `GFX_LCD_BL`, an appropriate target and a board-specific SDK configuration, including UART pins. No S3 pinout is inferred from a generic board name.

## Prepared assets and exact representations

The default build generates six compact synthetic controls into the build directory:

| Selection | Representation |
| --- | --- |
| 0 | Prepared panel sequence, exact INDEX8, raw |
| 1 | Same panel sequence, exact INDEX8, RLE8 |
| 2 | Same panel sequence, exact INDEX8, PackBits |
| 3 | Same panel sequence, exact INDEX8, LZ4 block |
| 4 | Same panel sequence, preconverted RGB565_BE |
| 5 | Independent high-entropy sequence, exact INDEX8, raw |

Each fixture has three distinct native frames. They are small transfer and codec controls, **not** the authentic cinematic corpus or a claim of a three-frame maximum. The reusable corpus contains independently rendered camera sequences. Flash capacity and app-slot limits are explicit reasons to select a subset for a particular image.

To embed authentic corpus frames, run from the repository root:

```powershell
python runtime/graphics/display/tools/embed_clip.py --manifest build/corpus-screen/manifest.json --clip crystal-run-corridor-1s-20fps --frames 4 --format index8 --codec raw --codec lz4_block --output build/display-embedded/crystal_clip.h
```

Then build this target with `-D GFX_EMBEDDED_CLIP_HEADER=<absolute path to crystal_clip.h>`. The header replaces the default fixture set. The generator verifies every source SHA256 and CRC32, derives an exact sequence palette, independently decodes compressed frames, and emits a sibling JSON receipt. INDEX8 fails if the selected sequence needs more than 256 colors; it never silently quantizes RGB565. The offset/length and decoded/display CRC tables are part of the compiled asset identity.

The default generator and authentic subset header are independently checked by `display/verify_rom_clip.c`, using the same portable C decoder that is linked into firmware. Its bit-flipped output control must fail the reference CRC. These are host functional checks, not a board test.

### Separate authentic cinematic20 fixture

`embed_corpus.py` adds the separately identified `cinematic20-authentic-index8-lz4-v1` preset. It embeds the entire `crystal-run-corridor-1s-20fps` clip: **20 distinct native frames over one second at an intended 20 FPS**, stored as exact INDEX8 and independent LZ4 blocks. It contains one selectable clip (`clip 0`). The normal six synthetic control variants and the older generic subset invocation above remain unchanged.

The strict helper requires scalar source `1e579c617395fd44cb869ee819696d10527cc40b` and native-adapter source `7573580ba0296506f0e0ddccf39cabaf5da3944b`, authentic scene classification, native dimensions, no permitted quality loss, exact timestamps `0,50000,...,950000` microseconds and 20 different reference hashes. It refuses a mismatched source or optional expected-manifest hash. `--clip` may select another authenticated clip that satisfies the same contract. The source sequence is not a seamless loop; repeated benchmark playback includes the end-to-start camera discontinuity.

From the repository root, with a host C11 compiler available:

```powershell
python runtime/graphics/targets/cyd-playback/embed_corpus.py --manifest build/corpus-screen/manifest.json --output build/cyd40-cinematic20/authentic_clip.h
$gfxHeader = (Resolve-Path build/cyd40-cinematic20/authentic_clip.h).Path
$gfxSource = (git rev-parse HEAD).Trim()
Push-Location runtime/graphics/targets/cyd-playback
idf.py -B build-cinematic20 -D "SDKCONFIG=build-cinematic20/sdkconfig" -D "GFX_SOURCE_SHA=$gfxSource" -D GFX_LCD_HZ=40000000 -D GFX_ALLOW_EXPERIMENTAL_80MHZ=OFF -D "GFX_EMBEDDED_CLIP_HEADER=$gfxHeader" build
Pop-Location
```

The helper uses the actual emitted C header and the unchanged firmware C decoder, expands its palette, and compares **all 3,072,000 display bytes** to the original 20 RGB565 assets. It also exercises 20 bit-corruption controls. The sibling `authentic_clip.h.json` records every source frame, camera state, timestamp, SHA256, CRC32, encoded extent, compiler identity and decoder hash. The host compile is mandatory; use `--cc` to select a compatible C compiler. Linux verification is executed; native Windows handling is provided but remains unqualified. The generic Python-only generator remains available independently.

The retained 40 MHz preflight compiled successfully with ESP-IDF 5.5.1 at `fcae32885b0296b32044cb99ecbdc50d98dddb83`. Its application is **987,184 bytes** (`0xf1030`) and leaves **323,536 bytes** in the `0x140000` app slot. The encoded frames occupy 772,530 bytes plus one 512-byte sequence palette. Compiled DRAM is 61,164 bytes and IRAM 55,063 bytes; these link observations do not establish runtime allocation success or frame rate. The image carries `PRECOMMIT-CINEMATIC20-UNQUALIFIED`, so the final package must be rebuilt from its frozen source. No board execution is claimed.

| Preflight identity | Value |
|---|---|
| Corpus manifest SHA256 | `f4eb8e91eb5a828835001aa13c05991af062261cf335a44fe8fbfa259b3010a5` |
| Embedded header SHA256 | `9a1d2b959fbb5f193ba6de6785de6ba3bef3c8f81487d0729ed1da2329225bac` |
| PRECOMMIT app SHA256 | `c1af420dab15f1db6f14dd168f09f24630fe9c8b0aa281813dc6418564725ec5` |

All reference CRC32 values below cover the complete RGB565_BE display bytes. Each was independently reproduced by the C decoder and followed by byte-for-byte source comparison.

| Frame | Intended time, µs | Display CRC32 | Frame | Intended time, µs | Display CRC32 |
|---:|---:|---|---:|---:|---|
|0|0|`ec53d75d`|10|500000|`930e3826`|
|1|50000|`cf165a52`|11|550000|`4a261c18`|
|2|100000|`89fd79a2`|12|600000|`20cd8a40`|
|3|150000|`b2c6be4c`|13|650000|`66fa44ab`|
|4|200000|`e4cf2524`|14|700000|`bc775dfe`|
|5|250000|`9c78e798`|15|750000|`316bbfcc`|
|6|300000|`98a3caa1`|16|800000|`40fcf8bb`|
|7|350000|`80f4ba97`|17|850000|`62428c6d`|
|8|400000|`43324c5b`|18|900000|`24e54bf8`|
|9|450000|`c27b98d4`|19|950000|`db32f0d0`|

## Serial operation for a separately authorized campaign

The lab uses UART0 at **921600 baud, 8N1**, with no flow control and no automatic benchmark. Configure the capture program without toggling DTR/RTS; opening a serial port with reset behavior is a physical action and is outside this cloud mission.

The menu is serial, with live JSONL metrics. An on-panel control menu/touch UI is not implemented. The LCD remains dedicated to corpus pixels during a benchmark.

| Command | Meaning |
| --- | --- |
| `help` / `clips` | Show commands or compiled clip identities |
| `clip N` | Select one compiled format/codec/corpus variant |
| `fps 0` | Uncapped throughput; all successful distinct frames still require retirement |
| `fps 15`, `20`, `25`, `30`, `40`, `50`, `60` | Absolute integer-rational frame schedule |
| `duration N` | Finite run of 1–3600 seconds; default 60 |
| `strip N` | Rows per staging buffer: 1, 2, 4, 8, 16, 32, 60, 120, 240 |
| `buffers 1`, `2`, `3` | Number of internal DMA-capable staging allocations |
| `transfer async` | Overlap filling another strip with queued DMA |
| `transfer blocking` | Drain each strip before submitting another, still with finite waits |
| `address region` | Default reference: independent CASET/RASET/RAMWR for every strip/region |
| `address frame-stream` | Experimental full-update-only mode: one full-screen window, then ordered payload strips; physical HOLD |
| `update full` | Complete native frame refresh; offline changed-pixel counts |
| `update scanlines`, `tiles`, `merged`, `bounds` | Exact dirty regions; full-frame fallback when fragmentation loses |
| `storage flash`, `sram`, `psram` | Immutable flash or a full resident copy of encoded clip payload |
| `clock HZ` | Change only within the admitted build's explicit choices |
| `instrument 0` / `1` | Suppress/enable per-frame UART JSON; aggregate counters remain |
| `verify 0` / `1` | Startup-only immutable-asset verification, or verification on every frame |
| `check` | Decode and verify the selected compiled assets without starting playback |
| `run` | Admit resources, verify assets, initialize the panel and begin the finite run |
| `stop` | Cancel, retain borrowed resources, and attempt a bounded drain |
| `status` / `export` | Emit configuration and counters |
| `clear` | Clear a fault only after every accepted descriptor is truly retired |

`psram` on the no-PSRAM classic profile fails capacity admission; it does not enable or overclock memory. Direct PSRAM DMA, SD streaming and remote accelerators are absent from this standalone target. Memory/accelerator work belongs to the separate lab applications.

For a later matched physical comparison, first run a short integrity/warmup control, then perform independent 60-second captures. Alternate candidate/control order and repeat each finalist three times. A clock/pipeline is not qualified merely because its binary links or a counter advances.

Example console configuration, sent one complete line at a time with replies observed:

```text
clip 4
clock 40000000
fps 20
strip 16
buffers 2
transfer async
update full
storage flash
verify 1
instrument 1
duration 60
run
```

## Ownership and cancellation

A staging allocation proceeds through `free → filling → ready → borrowed → retired → free`. Each reuse receives a new generation. A timeout/cancellation changes a borrowed allocation to quarantine, retaining its bytes, descriptors and callback metadata. Accepted and retired descriptor bitsets are checked independently. An internal accounting inconsistency sets an additional unproven-ownership fence.

The target uses `spi_device_queue_trans(..., 0)` and `spi_device_get_trans_result(..., 0 or 1 tick)`. It does not call SPI bus acquire, polling transmit, `esp_lcd`, `waitDMA`, or an indefinite worker join. Every transfer has a 250 ms absolute timeout and cancellation has a 500 ms bounded drain. A timeout does not cancel the peripheral or prove safe reuse. Late, matching driver results can retire a quarantined allocation. If retirement remains unproven, the allocation and SPI device stay resident and the app enters `FAULT_HOLD`; a later owner-controlled reset is the recovery path.

The serial path uses bounded UART LL FIFO operations and a fixed 32 KiB software TX ring. This avoids `uart_tx_chars`, which takes an indefinite TX mutex in the selected SDK. Logging overflow increments `log_drop_count` and invalidates a complete-sample timing campaign. Input overflow drops the entire affected command line. SDK logging is disabled so it cannot concurrently write the exclusively owned UART.

## Interpreting output

`gfx_config` reports source, SDK, profile, clip, representation, requested and driver-computed clock, buffering, integrity and instrumentation settings. `gfx_timing_origin` defines the monotonic epoch and UART request. Every successful frame emits `gfx_frame`; `gfx_summary` closes the run. A physical capture still needs independent board/lease/source attestation: a JSON field is not proof that a board was operated.

The final-retirement deadline is `epoch + floor((frame_index + 1) × 1000000 / fps)`. The first frame begins at `epoch`. The implementation preserves order and records missed deadlines; it does not silently skip slow frames. Frames with identical expanded CRCs are repeated images, even when their frame indices differ. A zero-region unchanged frame is also a repeat and cannot increase unique-frame throughput.

`display_transfer_us` spans first accepted region submission to last actual driver retirement. It includes gaps from overlap and scheduling; it is not isolated wire-active time. `preparation_us` includes decode, verification, dirty planning and strip copies but excludes time waiting for DMA. `spi_transactions`, `command_bytes`, changed pixels and transmitted pixels expose fragmentation and expansion overhead. Driver retirement confirms completed SPI transfer, not LCD optical refresh, coherent scanout, tearing absence, or input-to-photon latency.

Every run exposes heap minima/largest block and stack high-water. Allocation failure is a refused configuration. Full-screen double/triple staging is not promised to fit classic ESP32 SRAM. A failed configuration remains evidence; select a smaller strip or fewer buffers before a new run.

### Experimental full-frame address window

Select `update full` before `address frame-stream`. The portable sequence validator requires full-width strips in increasing row order, rejects duplicate/skipped strips and gaps, and requires the final strip to end at row 240. The first strip queues CASET/RASET/RAMWR for the entire 320×240 frame; later strips queue pixel bytes only. Each strip retains its own descriptor retirement and buffer lease. At 16 rows this changes 15 address windows / 165 command bytes to one window / 11 command bytes and, for the current 10,240-byte strips, 90 SPI descriptors to 20. Payload remains 153,600 bytes.

The mode is explicit and reports `address_mode=1` plus `frame_stream_physical_hold=true`. Panel address-counter continuation across chip-select gaps is unmeasured and requires exact GRAM/reference or equivalent visual qualification. This mode does not retain chip select across transactions. A new frame always establishes a fresh full-screen window. Partial-update modes require `address region`; even their full-frame fallback resets the address window for each region. A transfer fault stops submission and preserves existing quarantine rules. There is no cross-frame queueing: the final retirement still precedes preparation of the next frame.

Use matched `address region` and `address frame-stream` runs with the same clip, strip count, verification and instrumentation. A lower command count is a structural observation, not a measured speedup.

`verify 0` is an explicitly weaker clean-throughput mode: the compiled/preloaded assets are checked before timing, but runtime memory corruption after verification is not rechecked per frame. Do not pool its samples with `verify 1` or describe it as sustained memory-integrity evidence.

## Licence and inherited limitations

The initialization table preserves the selected donor's `Panel_ILI9341_2` settings from LovyanGFX 1.2.32. Its original and inherited licence notices are in [`../../display/licenses/LovyanGFX-license.txt`](../../display/licenses/LovyanGFX-license.txt). MADCTL `0x28` matches donor rotation5 with BGR order; optical orientation/color correctness still requires the physical corner/color controls.

The target has compiled successfully; boot, real heap availability, actual clock, GRAM readback, optical presentation and sustained throughput remain physically unmeasured. See [DISPLAY-TRANSPORT.md](../../../../docs/graphics-acceleration-cinematic-streaming-001/DISPLAY-TRANSPORT.md) for evidence classes, historical comparisons and unresolved experimental paths.
