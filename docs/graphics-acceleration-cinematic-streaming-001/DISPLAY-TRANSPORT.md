# Display transport and prepared-frame playback

**Disposition: Experimental / Draft / HOLD. No new physical board or display measurement.**

The working candidate is a standalone classic-CYD ESP-IDF application with immutable prepared frames, exact indexed or wire-order source formats, internal DMA staging, finite peripheral waits and independently counted retirements. It builds against pinned ESP-IDF 5.5.1. The portable ownership/dirty-region implementation passes host functional fault and reconstruction tests. Those facts establish an executable laboratory, not a physically fastest architecture.

## What is implemented

| Capability | Status and limit |
| --- | --- |
| Native 320×240 RGB565 output | Implemented; every successful full frame covers 76,800 pixels with non-overlapping regions |
| Prepared raw RGB565_BE | Immutable, preconverted display bytes copied into DMA-capable internal SRAM |
| Exact INDEX8 | Sequence palette is 256 two-byte RGB565_BE entries; expansion writes DMA staging directly |
| RLE8, PackBits and LZ4 blocks | Real C decoders integrated into prepared clip selection; decoded size/CRC checked |
| Reference blocking / asynchronous pipeline | Implemented using the same finite queue/result API; blocking mode drains each strip |
| Full-frame RAMWR window | Optional `address frame-stream`, full updates only; ordered strips validated, panel continuation physically unqualified |
| One/two/three buffers | Explicit allocations, generation-fenced leases and capacity refusal |
| Strip rows 1,2,4,8,16,32,60,120,240 | Menu choices; large combinations can be refused by real heap admission |
| 20/26.666667/40/80 MHz request | 80 MHz requires a separate experimental build; SDK-reported divider result retained |
| 15/20/25/30/40/50/60 FPS and uncapped | Absolute rational schedule, ordered frames and explicit deadline misses |
| Full, scanline, row-bound, fixed-tile, merged-tile updates | Implemented exact planners and framebuffer reconstruction oracle |
| Flash / internal SRAM / conditional PSRAM source | Prepared payload remains explicitly resident; unsupported capacity is refused |
| Interactive controls and live metrics | Serial menu and JSONL; on-panel menu/touch UI deferred |
| Authentic corpus embedding | Deterministic host tool with source SHA256/CRC checks and C-header receipt |
| Full native unique-frame, transfer and repeat counters | Retirements only; duplicate IDs/content and zero-change updates cannot inflate unique counts |
| Direct external-memory DMA, SD, remote display backend | Not implemented in this target; separate memory/transport applications retain their own scope |
| LCD GRAM readback, TE, optical scanout and tearing | Not measured by this firmware; later external/board campaigns required |

Implementation and operator instructions are in [`runtime/graphics/targets/cyd-playback`](../../runtime/graphics/targets/cyd-playback/README.md). Shared portable source is in [`runtime/graphics/display`](../../runtime/graphics/display/gfx_display.h).

## Analytical ceilings and authenticated historical observations

A complete native frame is 153,600 RGB565 bytes. The ideal one-bit SPI payload ceiling, excluding commands, gaps, decoding and scanout, is:

| Requested clock | Payload-only frame time | Payload-only ceiling |
| --- | ---: | ---: |
| 20 MHz | 61.44 ms | 16.276 FPS |
| 40 MHz | 30.72 ms | 32.552 FPS |
| 80 MHz | 15.36 ms | 65.104 FPS |

These are arithmetic limits. A 60 FPS full-screen pipeline at 80 MHz has only about 1.31 ms/frame left for all non-overlapped work and transport gaps. At 40 MHz, 40–60 FPS fresh full-screen RGB565 transfer is analytically impossible over this single-bit SPI link. Partial updates have a different payload and must be named separately.

The previously quoted 27.5/47.7 rates are authenticated as **short historical GRAM-write equivalents**, not newly measured sustained frame rates. The retained [Crystal Run 020 COM9 samples](https://github.com/techrote/CYD-WANDERER/blob/1e579c617395fd44cb869ee819696d10527cc40b/experiments/voxel-frontiers-003/evidence/crystal-run-020-com9/samples.json) record firmware `da4b0cc0b76b6e8b45a516687800d9c254aad080`:

| Historical request | Three complete-write samples | Median | Reciprocal of median |
| --- | --- | ---: | ---: |
| 40 MHz | 36,681; 36,347; 36,331 µs | 36.347 ms | 27.5126 transfer-equivalent FPS |
| 80 MHz | 21,164; 20,966; 20,966 µs | 20.966 ms | 47.6963 transfer-equivalent FPS |

Recorded readback mismatches were zero for the three patterns at each clock. The median includes approximately 5.63/5.61 ms beyond the ideal pixel payload time. This is a useful hypothesis for investigating fixed driver/command cost; it is **not** an attribution of the entire excess to one known mechanism. The historical record does not establish electrical clock observation, optical refresh, moving FPS or endurance. Its full-native interactive comparison was invalid after touch-queue high-water 31 and 17 dropped events. The record and adverse status are preserved in [`historical-spi-intake.json`](../../runtime/graphics/display/evidence/historical-spi-intake.json).

### A closer-to-ceiling historical pipeline, with a timing caveat

CYD-VISI0NS's separate retro candidate 002 used one frame-wide LCD window, two 16-row wire-order strips and preparation across the frame boundary. Its retained serial capture reports 140 scene aggregates, each derived from 40 samples × 3 repetitions after 3 warmups per repetition. The worst scene p95 was 30.774 ms at requested 40 MHz, a reciprocal p95 equivalent of 32.49 FPS. This establishes a useful historical transport hypothesis. It does not establish a maximum all-frame deadline rate.

This mission independently fetched the exact packaged source ZIP and raw serial bytes, reproduced their SHA256 hashes and recomputed the running image's 54-input source digest `6ff500db40d3b4e62cc4a42cbd60146606fd905acca4945bd820a24c4563403d`. The full app hash from the manifest and receipt is `9b9bfb77c28b168262cbb149680138cb45eeecaada358bb8e5ecd84d560ead6c`; the donor prose omits its final character. The source ZIP at immutable evidence ref `7ef683d33c76ad155d4369bd24be71c4c85c3fe0` is the exact source identity, rather than its older base-commit field. See the [donor report](https://github.com/techrote/CYD-VISI0NS/blob/7ef683d33c76ad155d4369bd24be71c4c85c3fe0/experiments/physical-envelope-001/evidence/retro-catalog-candidate-002/TRANSPORT-QUALIFICATION-001.md) and this lab's [source/evidence intake](../../runtime/graphics/display/evidence/additional-donor-intake.json).

**The exact source narrows the report's wording:** with `PIPE 1`, `renderDisplayedFrameFast` returns while the current frame's final DMA remains active; `benchGroup` timestamps that return plus cooperative yield. The next frame waits for the preceding final transfer, and the scene ends with an untimed drain. The raw marker correctly says `render_plus_dma_submit_pipelined`. Treat 30.774 ms as a physical steady-state service/submission cadence, not independently timestamped per-frame retirement. The retained raw serial contains scene aggregates, not all 16,800 individual timer samples. Three separately captured GRAM endpoints matched host references; this is not optical scanout or per-timed-frame uniqueness proof.

The new lab already prepares canonical wire-order pixels into free internal DMA strips and can overlap strip filling with queued transfers. Its default still addresses each strip independently. The optional `address frame-stream` mode now isolates the full-window mechanism: 15 native 16-row regions send 11 rather than 165 address bytes, and 20 rather than 90 SPI descriptors, while transmitting the same 153,600 pixel bytes. The portable validator rejects partial mode, out-of-order strips, overlaps, gaps and incomplete terminal coverage. Actual controller continuation across chip-select gaps remains **PHYSICAL_HOLD**. Every frame starts a fresh window, and real final retirement is still required before next-frame preparation; the donor's cross-frame preparation is a separate future experiment.

The same intake records later CYD-VISI0NS exact-renderer/async ownership findings and FM-1-VIBEWARE's bounded panel queues and applied-state redraws. Neither original repository declares a blanket public licence; no original donor implementation was copied. VIBEWARE's retained virtual/audio evidence does not supply an ESP32 display-throughput comparator. Its companion repository is identified for a later focused intake.

The earlier physical renderer comparison, 435.140→418.676 ms, is likewise distinct from host rendering ratios. This display target consumes prepared frames and does not assume that a renderer optimization converts directly to display FPS.

## Dirty-region result: camera motion leaves little useful display saving

The actual C planner was run on the authenticated screening corpus: 360 frames across 18 clips, five update modes and 1,800 retained sample rows. Excluding first frames, the authentic scalar-rendered population contains **228 frame pairs**; the synthetic population contains 114. This is the fixed screening population identified by the manifest hash in the evidence, not an assertion that every requested future duration/rate combination was measured.

For the authentic camera sequences, **61.89% of individual pixels changed on average**, but the changes were spread over most of the screen:

| Planner, authentic pairs | Mean changed-pixel coverage | Mean transmitted-pixel coverage | Mean 16-row address windows | Mean bytes including address commands |
| --- | ---: | ---: | ---: | ---: |
| Full refresh | 61.89% | 100.00% | 15.00 | 153,765 |
| Changed scanlines | 61.89% | 99.96% | 15.07 | 153,704 |
| Independent 16×16 tiles | 61.89% | 97.95% | 108.84 | 151,644 |
| Merged 16×16 tiles | 61.89% | 97.51% | 17.86 | 149,974 |
| Row bounds | 61.89% | 97.89% | 60.61 | 151,029 |

The best of these simple native camera-motion planners saves only about **2.47% of payload-plus-address bytes**. It adds comparison work and often more transactions. That finding makes dirty refresh a weak default candidate for these clips. It may be useful for sparse interfaces and some synthetic workloads; a sparse GUI result must not be generalized to navigation footage. A future precomputed command stream can remove runtime comparison work, but it cannot recover pixels already included inside dirty rectangles.

`analyse_dirty.py` preserves per-frame data, exact source/corpus hashes and host invocation times. Its wire-time columns are analytical lower bounds. Host timings were incidental single invocations, with all slow samples retained; they do not qualify a board speed ranking. The portable reconstruction oracle independently applies every emitted rectangle to the previous image and requires exact equality with the new reference, including odd dimensions, padding, capacity fallback and palette changes.

## Buffer ownership and finite failure boundaries

The selected SDK's [`esp_lcd_panel_io_spi.c`](https://github.com/espressif/esp-idf/blob/fcae32885b0296b32044cb99ecbdc50d98dddb83/components/esp_lcd/spi/esp_lcd_panel_io_spi.c) contains indefinite bus acquisition, queue, retirement and polling calls. Adding a callback timeout around that driver would not bound the earlier call. The lab therefore uses a dedicated LCD-only SPI2 device and the lower-level [SPI queue/result API](https://github.com/espressif/esp-idf/blob/fcae32885b0296b32044cb99ecbdc50d98dddb83/components/esp_driver_spi/src/gpspi/spi_master.c) with finite waits.

Each stable packet owns up to sixteen transaction descriptors and generation-stamped metadata. Pixel buffers stay borrowed from the first accepted operation until all accepted descriptors have returned through `spi_device_get_trans_result`. Timeouts and cancellation retain memory. A partial queue submission cannot be treated as an unsubmitted frame. An independent accepted/retired bitset also prevents an internal accounting failure from releasing data whose ownership cannot be proved.

The portable frame tracker verifies rectangle bounds, pairwise non-overlap, required region count and total extent. Thus two overlapping half-frame updates cannot be counted as a complete fresh native frame. A delayed completion with an obsolete generation, a duplicate descriptor result or a completion for an unaccepted descriptor is rejected. Generation exhaustion refuses another lease instead of wrapping into a stale handle.

A transfer timeout is 250 ms, followed by a bounded 500 ms recovery drain. If proof of retirement never arrives, the app preserves resources and reports quarantine. It does not free/reallocate a DMA-borrowed allocation, destroy the SPI device, retry into the same buffer, or automatically reset the owner’s board.

The serial path also required a source audit: [`uart_tx_chars`](https://github.com/espressif/esp-idf/blob/fcae32885b0296b32044cb99ecbdc50d98dddb83/components/esp_driver_uart/src/uart.c) takes its TX mutex with `portMAX_DELAY`. The target instead owns UART0 exclusively and uses bounded [LL FIFO reads/writes](https://github.com/espressif/esp-idf/blob/fcae32885b0296b32044cb99ecbdc50d98dddb83/components/hal/esp32/include/hal/uart_ll.h). SDK logging is disabled, and a fixed ring reports log loss. A full log ring does not stall the display indefinitely or silently discard evidence.

## Clock, staging and memory admission

Single-bit SPI is retained; no wider LCD interface is inferred for the stock CYD. The configured frequency and `spi_device_get_actual_freq` result are recorded separately. Only a later logic-analyzer/oscilloscope observation can establish the actual pin clock and its signal quality.

The pixel source may live in flash or an admitted memory allocation. DMA staging is explicitly internal SRAM. Native-width row payloads are naturally multiples of four bytes. Odd partial rectangles may use the SDK's alignment fallback; those samples are not labelled zero-copy. Long payloads are split into at most 32,760-byte SPI transactions, retaining the controller's RAMWR address progression and persistent ownership until every chunk retires. Physical correctness across chip-select gaps remains a named panel qualification check.

| Staging choice | Pixel allocation alone |
| --- | ---: |
| Two 8-row native strips | 10,240 bytes |
| Two 16-row native strips | 20,480 bytes |
| Three 32-row native strips | 61,440 bytes |
| Three 60-row native strips | 115,200 bytes |
| One complete native frame | 153,600 bytes |
| Two complete native frames | 307,200 bytes |

These values exclude the SDK, queues, descriptors, logging, decoder and source data. The app queries actual allocatable blocks and refuses configurations that do not fit. It never substitutes a smaller frame or a different buffer count silently. Compressed partial updates can need two decoded frames so that previous-image data stays immutable; this capacity cost is explicit.

## Evidence and remaining qualification

The portable suite includes randomized out-of-order descriptor retirement, stale/duplicate completions, partial queue failure, generation exhaustion, timeout/cancellation, schedule arithmetic, incorrect full-frame claims and exact dirty reconstruction. Deliberately corrupted output fails the generated-asset verifier. Strict C11 and sanitizer runs are recorded separately from actual ESP32 compilation.

The added address-stream suite models the LCD's row-major address counter independently of the strip generator. It reconstructs complete frames across both address modes, all requested strip heights, native and awkward dimensions; checks command counts; and rejects duplicate, skipped, overlapping or undersized strips. Strict and ASan/UBSan runs pass 5,652,171 assertions, recorded in [`host-tests-window.json`](../../runtime/graphics/display/evidence/host-tests-window.json). The prior suite and the executor's retained LeakSanitizer failure remain in `host-tests.json`; leak detection is explicitly disabled for the successful ASan/UBSan run because the executor uses ptrace.

Firmware compilation establishes app-slot fit and selected configuration. It does not establish a successful boot, free heap on the running board, sustainable cadence, LCD controller state, optical correctness or thermal stability. Earlier oversized fixture exploration is a resource-admission finding; only the final source-pinned app and receipt are eligible for a later package.

The default compact target supplies three distinct prepared frames in six format/control variants. The authentic corpus and embedding tool support source-matched alternatives with more frames when the selected app slot and encoding permit. A complete one-second sequence can be a separate compressed image instead of combining every variant into one large app.

The strongest next physical comparison is native preconverted wire-order data versus exact palette expansion, each using the same finite SPI engine, matched strip/buffer choices, verification setting and corpus. First establish 40 MHz completion, integrity and optical behavior; then evaluate the isolated 80 MHz image. Screen strip/buffer choices, retain three 60-second finalist runs, then ten-minute endurance. Register those campaigns under issue #29 with actual board identity and the DevRig lease. No clock or pipeline is promoted by this source/build-only mission.
