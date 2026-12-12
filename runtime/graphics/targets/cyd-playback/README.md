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

`verify 0` is an explicitly weaker clean-throughput mode: the compiled/preloaded assets are checked before timing, but runtime memory corruption after verification is not rechecked per frame. Do not pool its samples with `verify 1` or describe it as sustained memory-integrity evidence.

## Licence and inherited limitations

The initialization table preserves the selected donor's `Panel_ILI9341_2` settings from LovyanGFX 1.2.32. Its original and inherited licence notices are in [`../../display/licenses/LovyanGFX-license.txt`](../../display/licenses/LovyanGFX-license.txt). MADCTL `0x28` matches donor rotation5 with BGR order; optical orientation/color correctness still requires the physical corner/color controls.

The target has compiled successfully; boot, real heap availability, actual clock, GRAM readback, optical presentation and sustained throughput remain physically unmeasured. See [DISPLAY-TRANSPORT.md](../../../../docs/graphics-acceleration-cinematic-streaming-001/DISPLAY-TRANSPORT.md) for evidence classes, historical comparisons and unresolved experimental paths.
