# Failure and limitation ledger

Disposition is **Experimental / Draft / HOLD**. Passing host tests or target
compilation does not erase adverse measurements or authorize physical use.

The selected corrected firmware source is `61a714ed597226d3be3168f315a396ae38f89e7b`.
CI48998974980 passed all20 jobs, including Windows37/37, GCC38/38 and sanitized
Clang38/38. The earlier failed sources and their raw logs remain retained;
statements below about required follow-up gates describe the original defects,
whose host/build corrections are now independently covered by this selected run.

## Corrected defects with retained adverse evidence

| ID | Finding | Correction and retained evidence |
|---|---|---|
| F01 | A local resident borrow ticket could alias a new ticket after bank epoch renewal/store reinitialisation; an old retirement reduced the new loan count | Complete bank/owner/object identity now travels with local handles and tickets; reinitialisation/adoption is constrained.353 resident checks include the original reproduction. `runtime/graphics/resident/evidence/aba-review.json` pins the rejected7ebfe40 checkpoint behaviour |
| F02 | Windows worker termination can raise `OSError(EINVAL)`, rather than only `BrokenPipeError` | Treat all pipe `OSError` cases as unknown request outcome and preserve the pending sequence. Initial CI48993358611 Windows test failure is retained; final CI must independently pass |
| F03 | ESP8266 twenty-frame authentic flash image exceeded the admitted application slot by6,019 bytes | Reduce the separately labelled fixture to sixteen frames; preserve the20-frame build log and exact size. Do not change partition/flash capacity merely to suppress the failure |
| F04 | Octal120 checker compared the ROM boot-header clock string with runtime120 selection and falsely rejected a compiled profile | Verify expanded runtime Kconfig selections and the documented80 MHz boot-header pairing separately; keep initial failing CI result |
| F05 | A dirty-update counter could equate zero-region completed frame positions with actual display transfers | Aggregation distinguishes frame positions, fresh nonzero transfers and full/partial coverage; no optical inference |
| F06 | Interim `status` summaries, malformed telemetry or a mismatched identity/token could create a false successful capture | Identity-first admission, exact run/token/final record matching, malformed/failure rejection and explicit aggregate-only mode; host negative controls retained |
| F07 | Memory test failure could be obscured by later buffer writes | Integrity failure is sticky and aborts/quarantines the affected campaign; console fault controls verify bounded failure paths |
| F08 | Queued display completion initially needed stronger coverage/lease proof | Independent rectangle coverage validation, duplicate/overlap rejection, accepted/retired descriptor tracking, bounded drain and quarantine prevent submission being counted as safe reuse |
| F09 | Repeated SPI result errors could renew the500ms drain deadline indefinitely, retaining resources without ever reaching a finite terminal state | Only the first fault starts a deadline; an existing cancellation deadline is preserved.110 host checks execute extracted actual branches with the real buffer pool, retain active loans and reject restoration of the old renewal. GCC/Clang harness; MSVC is explicitly not supported by that extracted-source compiler wrapper |
| F10 | A later independent S3 kernel benchmark omitted self-test telemetry because an earlier result was cached | Each BENCHG performs a fresh finite self-test and emits its own evidence before timing; no earlier capture is silently assumed present |
| F11 | Clean-source Windows CI at cbef789 rejected a GCC-only printf format annotation in the shared memory-console declaration | Retain the format check for GCC/Clang and use the ordinary C declaration on MSVC. Hosted run48998048302/job150707858376 preserves the compile error; the corrected source requires its own Windows build/test pass |
| F12 | Windows debug stack initialization exposed an uninitialized `gd_frame` in the new address-window test; its valid active-frame guard correctly refused the indeterminate state | Zero-initialize the test caller and explicitly document the existing first-use contract. GCC pattern initialization reproduces the old failure; corrected debug/optimized/sanitized tests pass5,652,173 checks. A negative control removing the active guard fails. Runtime ownership behavior is unchanged; eb7/run48998354649/job150708920289 remains adverse evidence |
| F13 | The initial evaluator producer selected20 frames while retaining whole-corpus totals in the copied manifest | The later delivery-only producer recomputes subset totals, retains the original manifest separately, verifies INDEX8 expansion and matches every ordered frame to both firmware fixtures. The runtime snapshot remains selected61; SOURCE-MAP.json identifies the corrected producer/report revision independently |

## Negative experimental findings

| ID | Evidence | Design consequence |
|---|---|---|
| N01 | On authentic camera pairs, merged16-pixel tiles transmitted about97.51% of pixels despite61.89% actually changing; addressing/fragmentation remain | Full-frame transfer remains the default candidate. Dirty regions must earn selection on each workload |
| N02 | Raw565 byte-RLE and PackBits expanded camera data; naive XOR/PackBits did not beat independent indexed LZ4 | Keep raw fallback and independent recovery segments; temporal encoding is not automatically beneficial |
| N03 | Matched20-frame study: QOI entropy nearly2× raw565; Heatshrink entropy about12% larger | Per-frame size admission and raw fallback are mandatory |
| N04 | Heatshrink W11 indexed is46.3% smaller than matched LZ4 indexed, but host median decode is about5.8× longer | Separate storage winner from playback winner; board decode tests decide |
| N05 | JPEG75 changed about66.6% of authentic display pixels and75.5% of photographic pixels | Explicit lossy mode only; small files cannot be described as exact palettes |
| N06 | None of the measured host offload cases beat matched local C plus CRC, including resident checksum-only cases | Resident placement removes transfers but does not prove acceleration; reduce control/verification costs and measure target crossover |
| N07 | Existing stop-and-wait fabric uses at least2×1024 wire bytes per960 useful bytes | Its theoretical bulk efficiency is46.875% before overhead; high-rate playback needs resident data or a separately versioned/admitted streaming path |
| N08 | ESP8266 UART hex path has only about2.70kB/s theoretical useful bandwidth | Useful as an inspectable store/control reference, not a native live cinematic stream |
| N09 | Historical CYD-WANDERER hard-H physical time435.140→418.676ms was only3.78% lower | Host speed ratios must not become board FPS claims |
| N10 | CYD-VISI0NS PIPE1 historical timestamps ended at final DMA submission, with scene-end drain outside that interval | Keep those results in their own measurement class; they are not complete-transfer or optical FPS |

## Material implementation boundaries

The delivered working subset is bounded and useful, but not the entire proposed
programme. These omissions remain visible in the candidate disposition:

- The CYD display application uses an interactive serial menu. There is no
  touch-screen configuration UI, live graph overlay or ordinary-game integration.
- Direct CYD-to-S3 bulk acceleration and its one/two-worker display consumer are
  not implemented. Native host workers and the S3 encoded diagnostics exercise
  actual resident operations; they are not a substitute for that missing link.
- The authentic camera renderer runs in real independent host processes. S3
  firmware contains graphics transformations, not the complete camera renderer.
- RP2350 is a stock Pico2 SRAM/SWD reference. No RP/S3 bulk interconnect, custom
  QMI/PIO memory board, coherent shared memory or experimental carrier is enabled.
- ESP8266 has SRAM and immutable-flash roles over UART hex. Native PSRAM,
  external SPI PSRAM, Wi-Fi streaming, SD and a fast SPI appliance are absent.
- S3 characterisation covers implemented standalone workloads. Cache-cold
  attribution, flash-write/LCD/network contention, final-game reservations,
  prolonged fragmentation and thermal endurance remain unmeasured/unimplemented.
- The inherited fabric has32 object handles. A local sequence cannot represent
  an arbitrary300-frame clip with one object per frame; packed banks, paging or
  bounded segment publication are future work.
- QOI, Heatshrink and JPEG are executable host studies with licences and decoded
  comparisons. They are not new admitted wire codec IDs or embedded playback
  decoders. Target resource/performance qualification is still required.
- Optional S3 PIE assembly is actually compiled and inspected, but neither its
  target correctness nor its speedup has been observed on a board.
- Direct external-memory LCD DMA, an S3 panel driver, SD playback, wider-SPI,
  USB bulk, Wi-Fi, ESP-NOW and I2S transport are research candidates, not completed
  features in this delivery.
- Full frame-preparation/transfer/optical timing separation is designed into the
  contracts; GRAM/optical completion still needs physical instrumentation.

## Build and evaluation infrastructure limitations

The initial checkpoint7ebfe40 had a failing CI run and is not selected as a final
qualified image. Source-matched final receipts identify the corrected candidate.
Preflight outputs explicitly retain their uncommitted-source status.

The local PlatformIO registry download failed with HTTP403 for its toolchain;
the official fallback compiler was recoverable, but a legacy uploader package
then remained unavailable. GitHub CI is the independent ESP8266 build route.
No uploader was used on hardware.

The RP2350 CI upload contains the BIN, ELF, map, source and resource records,
but omitted the auxiliary disassembly and Intel HEX files named in its original
SHA256SUMS. The original manifest is retained unchanged; the candidate explicitly
lists those two missing auxiliary outputs. Supplied RP files were verified
against their original digests. No missing file is treated as delivered.

Headless browser execution of the desktop reviewer was blocked: the installed
Chromium launcher lacked its executable and Playwright had no bundled browser.
JavaScript syntax, embedded asset/reference hashes and generated registered PNG
comparisons were checked; an interactive DOM/playback observation is not claimed.

Local LeakSanitizer requires a ptrace capability unavailable in this environment.
Address/undefined-behaviour tests were run with leak detection disabled where
necessary; do not call that a successful leak test. Hosted sanitizer CI is
reported separately using its actual configuration.

## Physical status

No new board was identified, flashed, reset, wired or operated. No new display
FPS, PSRAM bandwidth/integrity, temperature, power, optical presentation or
multi-board speedup was measured. All such fields remain NOT_RUN or BLOCKED.
The80 MHz LCD and120 MHz memory images are separately experimental. Existing
custom-hardware electrical HOLDs and issue #29 remain authoritative.
