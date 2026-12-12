# Finite DevRig campaigns — Experimental / Draft / HOLD

All new physical results are **NOT_RUN**. This document prepares campaigns; it
does not authorize a board operation. The permanent authority remains
[issue #29](https://github.com/techrote/espluster/issues/29), including its existing
lease, identification, isolation, reset-ownership and prerequisite rules.
The intake body and linked prerequisites are retained under `intake/`.

## Candidate identity and admission

Selected firmware source:
`61a714ed597226d3be3168f315a396ae38f89e7b`; selected source tree:
`61d5893784bd41600562214ed6b52b3017e09bf4`.
The source-matched build matrix is
[48998974980](https://github.com/techrote/espluster/actions/runs/48998974980)
(20 jobs passed; 18 firmware profiles). All physical campaign results below
remain **NOT_RUN** or **BLOCKED**. Later report-only publication does not replace
this selected firmware source.

Use the exact `firmware_source_commit`, profile, SDK, expanded configuration and
binary SHA-256 from the delivered `EVALUATION-CANDIDATE.json` and that profile's
`receipt.json`/`SHA256SUMS`. A branch name, this document's later publication
commit, an old preflight binary or the latest donor head is not a substitute.
If the candidate manifest is absent, the package has not reached delivery.
Firmware built with `preflight_unqualified: true` is not the selected candidate.

Before any physical session, the owner/local DevRig must identify the actual
board, obtain the applicable authorization and exclusive shared board lease,
and verify the installed candidate. Loading firmware, reset, wiring, changing
boot straps, eFuse/OTP operations and storage writes are separate operations;
none was authorized or performed by the cloud mission. Do not infer an admitted
pin map or PSRAM type from an ambiguous marketplace name.

The capture tools require an existing owner-issued lease with exact port,
board alias, source/image hashes, expiry and allowed command strings. They never
discover ports or manufacture authorization. The operator must independently
confirm that opening the particular connector with DTR/RTS deasserted does not
reset the board. A software flag cannot prove that electrical property. Tokens
label records; durable externally assigned epochs fence resident sessions.

## Campaign readiness

| Campaign | Prepared experiment | Readiness after owner admission |
|---|---|---|
| GFX-P0 | Actual stock-board inventory | Identification procedure ready; no board inferred present |
| GFX-P1 | Classic CYD 40 MHz display baseline | Firmware and finite command procedure ready |
| GFX-P2 | Classic CYD 80 MHz qualification | Separate experimental image; contingent on P1 and actual panel acceptance |
| GFX-P3 | S3 internal/40/80 MHz memory comparison | Conditional profiles; exact package/pin population must match |
| GFX-P4 | Quad 120 MHz | Isolated conditional profile; prior 40/80 integrity required |
| GFX-P5 | Octal 120 MHz | Isolated experimental profile with separately authorized recovery |
| GFX-P6 | S3 graphics kernels | Portable and optional PIE builds; finite benchmark/protocol tools |
| GFX-P7 | One S3 offload | Host-to-S3 diagnostic ready; direct CYD bulk integration **BLOCKED** |
| GFX-P8 | Two S3 offload | Independent diagnostic sessions possible; direct CYD two-worker consumer **BLOCKED** |
| GFX-P9 | ESP8266 storage appliance | SRAM/immutable-flash firmware; diagnostic transport only |
| GFX-P10 | Multi-worker camera sequence | Actual host-process experiment ready; MCU camera worker **BLOCKED** |
| GFX-P11 | Sustained display/memory integrity | Finite display and memory procedures; external optical/thermal instrumentation conditional |

Blocked subexperiments must remain BLOCKED, not be reported as zero-FPS failures
or silently replaced by a host timing result. The stock RP2350 SRAM/SWD reference
is a separately identified build; it has no implemented RP2350/S3 bulk link.

## Common evidence and acceptance rules

Retain the candidate manifest, image and SDK hashes, actual article photographs
and markings, connector/pin identification, lease ID, command file, raw serial
bytes, parsed records, capture receipt and aggregation output. Record actual
detected/allocatable memory, largest free block, clock requests, power supply,
ambient and measured component temperatures when instruments exist. Missing
temperature, optical or power data stays null. Do not identify a requested clock
as a measured peripheral frequency.

Screen alternatives with short finite runs, then alternate control/candidate
order. Finalists require three independent 60-second intervals after a separate
warm-up. Retain all slow samples. Selected endurance runs last ten minutes;
experimental-clock startup/longer stability work is separately finite and
owner-approved. No open-ended loop or uncontrolled heating is prescribed.

Software/transfer functional PASS requires matching prepared-frame bytes/CRC,
no unaccounted telemetry loss, successful matching final records, no unresolved
ownership and no unexpected reset. On CYD, `verify 1` checks decoded data and its
expanded RGB565 representation before submission. It does not read back LCD GRAM
or verify photons; those observations require independently admitted equipment.
A deadline-consistent rate additionally requires zero deadline misses, zero
unplanned repeats/drops and at least 99% of the requested useful rate, using the
reported device `elapsed_us` as denominator. Report the highest passing tested
rate as a tested lower bound on the maximum, alongside the uncapped transfer
result and its complete raw latency distribution. A passing capture/aggregation
receipt establishes evidence completeness; the rate and panel criteria still
need evaluation.

A loop through twenty different clip frames counts ordered completed frame
positions; it is not an unlimited supply of globally novel content. Identity
verification must detect a stuck frame or duplicate position. Partial updates
report changed coverage, transmitted coverage and transactions independently;
a zero-region frame is not a new completed LCD transfer.

Stop admitting work on corruption, unmatched identity, power anomaly, lost
telemetry, lease/capture/ownership deadline expiry, refusal, unexpected reset or
resource quarantine. An ordinary frame-pacing deadline miss is retained as a
performance failure; it need not abort an otherwise safe finite frontier test.
Preserve the first adverse record and subsequent bounded retirement evidence.
Timeout alone never permits freeing a DMA loan or releasing the physical lease.
If retirement cannot be established, retain HOLD and escalate to the separately
authorized local recovery procedure. Do not automatically reset, reflash or
switch clock profiles to make a failed result disappear.

## Windows invocation and offline plan validation

Use Python 3.10 or later. `pyserial==3.5` is needed only for a later physical
capture; offline validation and result aggregation use the standard library.
Console syntax and timing semantics below are checked against the
[CYD implementation](../../runtime/graphics/targets/cyd-playback/main/main.c),
[capture validator](../../runtime/graphics/tools/capture_serial.py) and
[aggregator](../../runtime/graphics/tools/aggregate_results.py).
These examples assume an already installed and identified image. Replace
`SOURCE40`, `COM_PORT`, `BOARD_ALIAS` and paths with actual admitted values.

```text
py -3 runtime/graphics/tools/capture_serial.py --port COM_PORT --baud 921600 --board-alias BOARD_ALIAS --source SOURCE40 --lease owner-lease.json --seconds 80 --commands p1.txt --output results/p1-run1 --validate-only
py -3 runtime/graphics/tools/capture_serial.py --port COM_PORT --baud 921600 --board-alias BOARD_ALIAS --source SOURCE40 --lease owner-lease.json --seconds 80 --commands p1.txt --output results/p1-run1
py -3 runtime/graphics/tools/aggregate_results.py results/p1-run1/records.jsonl --capture-receipt results/p1-run1/capture-receipt.json --output results/p1-run1/aggregate.json
```

The first command checks the plan offline; the second requires actual physical
authorization and a valid lease. The third aggregates saved evidence offline.
Capture output directories must be new. `SOURCE40` must be the complete
40-character source commit in the image receipt. The capture duration is finite
and must be 1–3600 seconds; the lease must remain valid for that entire duration
plus five seconds. Command strings must exactly match the lease. The validator
checks lease/plan structure, not whether every display argument is supported or
whether startup plus playback fits the capture allowance; check both explicitly.
An illustrative lease schema is not an issued lease: do not set
`owner_authorized` to true merely to satisfy the program.

## GFX-P0 — identify the articles

Produce one inventory row per actual board: alias, SoC/module/package marking,
revision, flash part/capacity/mode, PSRAM part/capacity/mode, exposed connectors,
power source and board-specific pin reservations. Read existing records and
photograph the actual article before selecting an image. Do not energize an
unknown article under this paperwork task. Observations of running firmware,
if needed, require their own authorized lease.

Expected outcome: a board-specific mapping to a conditional profile or an
explicit unresolved field. PASS is complete identification, not a benchmark.
Unknown SuperMini PSRAM, an unverified FH4R2 marking or a GEEK's different flash
capacity is a reason to withhold that profile. The classic CYD ILI9341_2 pin map
and the GEEK's 240×135 native screen must not be conflated.

## GFX-P1 — classic CYD 40 MHz

Prerequisites: P0; verified classic ESP32/ILI9341_2; compatible installed
partition layout; `cyd40` image and its exact fixture receipt. Start with raw
wire-order diagnostic frames; repeat with the separate `cyd40-cinematic20`
authentic twenty-frame INDEX8/LZ4 image. The default diagnostic fixture uses
`clip 4` for raw RGB565_BE; the cinematic20 image has only `clip 0`.
An image built with a different embedded subset has its own indices. Obtain the
`clips` response in an admitted identity-first inventory session, then match its
numeric `index`, stable string `id`, frame count, format and codec to the fixture
receipt before forming the workload's final allowed-command list. The command
parser accepts `clip N`, not the string clip ID.

Example finite command file for the default raw RGB565_BE diagnostic fixture:

```text
status
clip 4
fps 20
duration 60
clock 40000000
strip 16
buffers 2
transfer async
update full
address region
storage flash
instrument 1
verify 1
run
```

For the separately admitted cinematic20 image, replace only `clip 4` with
`clip 0` and use that image's source/profile/hash and lease. `clock` takes integer
**hertz**: the standard image accepts exactly `20000000`, `26666667` and
`40000000`; the isolated experimental image additionally accepts `80000000`.
`clock 40` and `clock 80` are refused. Requested Hz and driver-computed kHz are
separate telemetry fields; neither is a measured electrical clock.

The plan has one `run`, explicit `instrument 1`, and no command after `run`.
The initial `status` proves source identity before the tool sends settings;
its old/zero-run summary is excluded from the new workload. The tool sends
subsequent lines at least 250 ms apart and requires exactly one final summary
for the newly observed run ID. `status`/`export` after `run` are rejected by plan
validation because they can print an interim summary. `stop` is cancellation,
not a successful finite-run terminal. `clear` is reserved for reviewed recovery
after real descriptor retirement and is not a routine benchmark preamble.

An on-time `duration 60` / `fps 20` full-update run should produce 1,200
consecutive `gfx_frame` records, indices 0–1199, with no repeats or drops for
these distinct-frame fixtures. Require each `corpus_frame_index` to equal
`frame_index % fixture_frame_count` and its `content_crc32` to match the receipt's
reference CRC at that position. Current aggregation reconciles counters,
content transitions, chronology and rational deadlines; matching the actual
fixture's per-position CRC table is an additional offline review, not an
automatically enforced manifest check. The twenty-frame clip repeats sixty
times at 20 FPS; it does not become 1,200 globally different images.

Asset verification and panel initialization precede `epoch_us` and appear in
`startup_us`. The firmware stops admitting frames at the finite end and retires
an already active frame, which can extend the actual interval. Keep that sample
and any missed deadline. `timestamp_us` is the final-DMA-retirement deadline,
`epoch_us + floor((frame_index + 1) * 1000000 / fps)`, not the corpus pose timestamp
or a visible refresh time. Use device `elapsed_us`, retained retirement times
and all frame samples; do not divide by the host's 80-second capture allowance.
That allowance includes command transmission, startup and receipt collection.
If it expires before the matching terminal, retain INCONCLUSIVE/FAIL and enlarge
a separately admitted finite capture rather than treating a prefix as complete.

Screen strip heights 1,2,4,8,16,32,60,120,240 and one/two/three buffers using
separate finite files. Retain explicit allocation refusals. Compare blocking
and async and `address region` versus `address frame-stream`; the latter is
full-frame only and depends on actual panel continuation across chip-select
gaps. Compare instrumented and explicitly `--aggregate-only` instrumentation-off
runs using `instrument 0` in the corresponding command file, without inventing
missing per-frame latency samples. Keep `verify 1` for integrity qualification;
`verify 0` only verifies assets before timing and is a separate, weaker
throughput experiment. `storage psram` is unavailable on the no-PSRAM classic
profile, and SRAM copies of a large clip can fail admission. SD and remote
accelerator selections are **NOT_IMPLEMENTED** in this display application.

Rate order: 15,20,25,30,40,50,60,0 (uncapped), stop screening after sufficient
failures establish the useful frontier. A full native transfer above the
40 MHz payload ceiling of 32.55 FPS is a counter/coverage problem until proved
otherwise. Thresholds are the common exactness/retirement rules; do not require
the new driver to equal a historical measurement with different work included.

## GFX-P2 — classic CYD 80 MHz

Prerequisites: passing P1 integrity, explicit owner admission of the particular
panel/connection at 80 MHz and the separate `cyd80` experimental image. Begin
with the same raw controls and inspect colour order, addressing and any panel
readback available through separately admitted instrumentation. Use the same
finite command plan with `clock 80000000`, matched corpus and strip/buffer
configuration. Compare intermediate driver-supported clocks independently.

The accepted request between 20 and 40 MHz is `clock 26666667`. This firmware
does not expose arbitrary 50/60 MHz display-clock settings. Playback `fps 50`
or `fps 60` is independent of the SPI clock. Use `cyd80-cinematic20` when the
authentic twenty-frame fixture is required, with its own candidate receipt.

Expected maximum payload ceiling is 65.10 FPS before command/setup/decoding
cost. Test 40,50,60 and uncapped; 60 FPS leaves only about 1.31 ms of a frame
period beyond the raw payload. Stop on any corruption or unexpected panel
response. Returning to the P1 image is a separate authorized operation, not an
automatic fallback. Optical tearing and input-to-photon measurements require
external equipment and remain separate outcomes from DMA retirement.

## GFX-P3 — S3 memory 40/80 MHz

Prerequisites: P0 and matching quad/octal population. Use internal control,
40 MHz and80 MHz source-matched profiles in separately authorized sessions.
USB Serial/JTAG must be the identified connector; an arbitrary UART bridge is
not interchangeable. The clock comparison must retain the board's flash mode,
CPU settings and actual reserved memory.

```text
IDENT 0123456789abcdef
BENCH 0123456789abcdef 3 1048576
```

Capture with baud115200, matching exact token in the lease, a finite allowance
such as180 seconds, and a new output directory. The baud setting is a host
interface parameter, not USB payload throughput. Start at1 MiB, then use the
supported4 MiB cap only on sufficient allocatable memory. These are maximum
block caps, not a claim every board can allocate them.

Require matching `GFX_MEMORY_END` with `ok:true`, every expected sample and no
corruption/quarantine. Retain actual skips and allocation limits. Compare
sequential/random/bursty/copy/dual-core/ring results separately. Current firmware
does not supply cache-cold, LCD-concurrent, live-network or final-game reservation
measurements; label those NOT_IMPLEMENTED rather than filling spreadsheet cells
with the simpler standalone result.

## GFX-P4 — supported conditional quad 120 MHz

Prerequisites: P3 on that exact quad article; `s3-quad120-conditional` expanded
configuration and source-matched build; documented compatible flash pairing;
separately authorized recovery to the qualified slower profile. Use the P3
command protocol. First run the smaller cap, then the full memory workload and
three matched finalist intervals. Repeat startups only under a separate finite
owner-authorized procedure, retaining each failure.

Zero integrity errors are mandatory. A bandwidth gain never excuses corruption.
Measure startup reliability and temperature where instruments exist; don't
claim this supported SDK setting is qualified on every quad board.

## GFX-P5 — experimental octal 120 MHz

Prerequisites: identified octal part, P3 at40/80, exact experimental configuration,
owner-approved startup/calibration and recovery plan. This image can fail before
console admission. Do not move it into the ordinary default directory.

The SDK's boot-header `FLASHFREQ="80m"` can coexist with runtime
`FLASHFREQ_120M=y`; use the supplied configuration verifier. Actual operating
frequency still needs measurement. Use the P3 finite tests, then separately
approved repeated-start and longer integrity sessions. Temperature-tuning
configuration is not a measured temperature record. Missing startup telemetry
is INCONCLUSIVE/FAIL as appropriate, never a passing zero-sample run.

## GFX-P6 — S3 kernels and resident transformations

Prerequisites: identified UART0 connector; portable `s3-accelerator` first;
conditional PSRAM-bank and optional PIE images tested separately. Diagnostic
serial runs at115200. A finite kernel command pair is:

```text
IDENTG 0123456789abcdef
BENCHG 0123456789abcdef 10
```

Capture with matching source/lease, allow60 seconds and require complete
`GFX_BENCH_DONE`, all raw controls/candidates and no dropped telemetry. The
firmware's bounded guard/tail/alignment/alias checks must pass. Verify target
ELF instructions with `kernels/inspect_target.py`; compare measured target
results, not host SIMD or host speed ratios. Keep copy/XOR PIE optional until
actual target exactness and useful speedup are established.

For encoded resident operation, use `probe_accelerator.py --help`, then its
`--validate-only` mode. Supply the exact owner-issued `ARMG` command and fresh
client/bank epochs. A256-pixel/15-second session screens the control path.
A76800-pixel test requires at least120 seconds and an explicit authentic
manifest/clip/frame; whole-frame mode needs the larger admitted bank. The
ordinary64 KiB bank uses strips. The tool waits for finite session retirement;
an unknown result retains ownership/HOLD instead of sending speculative frees.

## GFX-P7 and GFX-P8 — one/two accelerators

The P6 encoded probe is a real host-to-S3 functional diagnostic. It is **not** a
working direct CYD/S3 bulk display pipeline. UART diagnostic throughput already
rules out native real-time full-frame round trips. Run each identified S3 under
its own lease/epochs and compare local, fresh-transfer and resident-output
cases when sufficient physical instrumentation exists. For two workers, use
distinct identities and retain per-worker results; do not multiply single-board
clock rates to invent speedup.

Direct one/two-worker CYD display campaigns remain BLOCKED pending an admitted
bulk link and display consumer. SPI REQ/READY, shared-MISO isolation, reserved
flash/PSRAM pins and reset ownership remain prerequisites. Nothing here enables
unqualified carrier hardware or changes the inherited fabric contract.

## GFX-P9 — ESP8266 storage appliance

Prerequisites: exact stock ESP8266 article, identified UART connector and source-
matched SRAM or immutable-flash image. The final flash candidate uses sixteen
authentic frames; the rejected twenty-frame build is adverse evidence. No
external/native PSRAM, Wi-Fi stream server, SPI slave path or SD implementation
is claimed by this target.

The target README defines `IDENT`, `ARMM`, hexadecimal `X`/`Y`1024-byte ESPL
slots and `STOP`; sessions expire after600 seconds. Use externally assigned
epochs. Match `GFX_ESP8266_CORPUS` to the generated fixture receipt before
reading its returned immutable handle. Compare bounded block sizes and verify
every returned frame against the source hashes. SRAM writes affect the admitted
volatile bank only; flash-role mutation is refused. Preserve the `END` counters
and source/raw bytes. A correct but slow result is a useful negative finding.

The115200-baud hex diagnostic envelope has an analytical useful ceiling near
2.70 kB/s; the612,762-byte fixture needs at least about228 seconds before extra
commands and scheduling. Do not advertise cinematic live streaming on this
path. A later useful fast appliance needs a different admitted transport.

The executable consumer is `tools/probe_memory_appliance.py`. First use
`--validate-only` with the owner-issued lease. An example complete flash read,
after separate physical admission, is:

```text
py -3 runtime/graphics/tools/probe_memory_appliance.py --role esp8266-flash --port COM_PORT --board-alias BOARD_ALIAS --source SOURCE40 --token 0123456789abcdef --lease owner-lease.json --client-epoch CLIENT_EPOCH --bank-epoch BANK_EPOCH --flash-bin flash-sequence.bin --flash-catalogue flash-sequence.json --seconds 300 --output results/p9-flash
```

The exact lease must include `IDENT`, `ARMM` with the authority-issued identities
and `STOP`. `esp8266-sram` and `s3-appliance` roles perform an at-most8KiB volatile
round trip; the flash role never writes. The S3 `ARMM` includes its explicit
capacity. The helper preserves partial hex replies/unknown outcomes, verifies
all flash frame hashes and requires matched terminal counters. A complete END
is required before the lease can be considered retired.

## GFX-P10 — complete-frame distributed rendering

Reproduce the host experiment without any hardware:

```text
py -3 runtime/graphics/tools/render_parallel.py --help
```

Use the exact capture executable/corpus receipt, one/two/four/eight processes,
three alternating repetitions and immutable frame-hash/pose verification. The
stored experiment renders the same twenty Crystal Run camera positions in
independent processes, then validates ordered assembly. Scheduler tests cover
missing/duplicate/stale/cancelled results and worker loss separately.

The scalar camera renderer is not yet installed as an S3 resident kernel.
Physical one/two/four/eight-worker camera-rendering measurements are therefore
BLOCKED, not emulated by the host process timings. P6 transforms and publication
are the actual compiled S3 operation subset.

## GFX-P11 — sustained presentation and memory stability

Prerequisites: relevant short campaigns pass. Select a finite `duration 600` display
run using the strongest exact full-frame candidate, then a separate dirty-region
candidate if screening justified it. A `--seconds 620` capture allows command
transmission, startup, 600 measured seconds and final receipt collection; verify
the actual startup fits and the lease covers the full capture plus five seconds.
Require full retirement and clean telemetry. Repeat three 60-second finalist runs separately
for the statistical comparison. Memory campaigns use finite `BENCH` invocations
with explicit caps; they are not relabelled as continuous ten-minute traffic.

Optical qualification needs a high-speed camera/photodiode or equivalent
independent observation, visible frame identity and recorded panel-refresh
behaviour. Report GRAM transfer, optical refresh, tearing and input latency as
different metrics. Do not claim optical PASS from a software counter. Longer
clock integrity, safe rated-temperature variation and power measurement remain
separately specified local campaigns with instruments and owner authorization.

## Registering results

Append one issue #29 result per actual campaign: candidate/profile, hardware
alias, lease, finite command, raw evidence location, PASS/FAIL/INCONCLUSIVE/
BLOCKED/NOT_RUN, material findings and exact retirement/recovery state. Keep the
permanent issue open. A failed candidate and its logs remain recoverable even
when a later source correction is tested.
