# Benchmark contract v1

## Evidence classes

Every receipt has an explicit class. These categories cannot substitute for one
another: analytical ceiling; host functional test; host benchmark; compiled
target resource observation; genuine target emulation; physical board
measurement; physical display observation. This mission uses the first four.
Native C workers are host execution, not Xtensa or RP2350 emulation. Historical
physical samples remain separately attributed to their original source/image.

## Required identity

Record source commit and tree, source file hashes where compilation precedes a
commit, exact SDK/toolchain identity, expanded configuration, image/ELF/map
hashes, board alias and actual part markings, storage mode, requested clock,
observed peripheral clock if available, panel identity, driver, core assignment,
corpus manifest hash, clip ID, palette hash, frame SHA-256/CRC32, decoder and
buffer policy. Do not replace unknown inventory with an inferred USB label.

Use an externally generated run ID and a fresh session token. Durable external
authority supplies fabric epochs. A newly started firmware must not reuse a
constant epoch and present it as reboot-safe. Runtime generation counters fence
handles inside an admitted session; they do not create persistent authority.

## Frame definitions and timing boundaries

A native full-screen frame is exactly76,800 pixels /153,600 RGB565 display
bytes. An INDEX8 frame is76,800 indices plus an identified512-byte palette.
RGB332 is a lossy colour representation, not exact INDEX8.

Record preparation completion, first submission, each transaction retirement,
last retirement and expected presentation deadline separately. SDK retirement
is evidence of a completed bus transaction. It does not by itself establish
LCD GRAM coherency, panel optical refresh, absence of tearing or input-to-photon
latency. The latter require an independently instrumented physical campaign.

An accepted sequence position and a new pixel image are distinct. A static
camera may legitimately generate identical bytes. Retain sequence index and
content identity, count repeated content explicitly, and report both valid
positions completed and distinct-content transitions. Never increase a display
counter at enqueue time or count a replayed/retried transaction twice.

Maximum source generation, decoder, submission, full-frame bus retirement,
deadline-consistent playback, partial-update and verified optical rates are
separate results. Partial updates report actual changed-pixel coverage and
transmitted coverage. Command/setup bytes and fallback refreshes are included.

## Samples and aggregation

Raw rows are authoritative and remain published. Retain all slow, failed and
warm-up samples with explicit tags. Do not silently trim tails. State units,
timer source, timer resolution, sample count and measurement overhead. Use
monotonic integer microseconds/nanoseconds; reject negative elapsed intervals.

Report median, p95, p99 and maximum. Percentiles are nearest-rank on sorted
samples (`ceil(p*N)-1`), unless a retained donor report explicitly identifies a
different method; do not silently compare incompatible definitions. Small
samples do not support confident tails: a three-run maximum is an observed
maximum, not a reliable p99 population estimate. Keep per-frame samples and
independent-run aggregates separate. Report throughput as total verified work
divided by its whole measured interval, not the mean reciprocal of frame times.

Decoder timings in the Python comparison measure that host implementation,
including its Python costs. The C decoder exactness suite independently checks
the actual portable target code. Neither yields an S3 decoder rate. Calculated
decoder buffer requirements are labelled requirements, not measured peak heap.
Target static sections are not runtime minimum heap or stack high-water.

## Staged experiment design

First isolate storage reads, memory copies, decode, palette expansion and LCD
transfer. Screen strip heights1/2/4/8/16/32/60/120/240, one/two/three buffers,
native formats and40/80 MHz LCD profiles where admitted. Reject unsupported
allocations explicitly. Retain the simplest successful control. Advance a small
set of finalists into matched end-to-end pipelines.

For later physical finalists: warm up without counting it as the sustained
interval; alternate candidate/control order; run at least three independent
60-second intervals; use10-minute endurance for selected pipelines. Experimental
memory clocks require longer finite integrity/startup/temperature campaigns.
These durations are planned thresholds, not work performed in the cloud.

The host parallel renderer alternates1/2/4/8 worker order over three runs and
compares every result with a one-worker reference. Elapsed time includes actual
child processes and output assembly. Coordinator CPU time is retained. Host
scheduling, cache and filesystem effects prevent direct extrapolation to MCU
worker counts or network transfer rates.

## Integrity and fault admission

Exact modes must decode to identical RGB565 display bytes and the expected
hash. Keep the canonical uncompressed path. Test truncation, corrupt data,
invalid extents, arithmetic overflow, aliases, stale handles, wrong epochs,
duplicate/reordered slots, incomplete sequences, worker loss, cancellation,
allocation failure, queue exhaustion and timeouts. Deliberately broken hashes,
missing results and duplicate results must fail the verifier itself.

DMA buffers remain borrowed after a timeout. Only an actual driver retirement
may release that ownership; otherwise quarantine until a separately authorized
recovery establishes safety. A cancelled sequence releases its own pins, not a
driver's remaining loans. Lost replies retry the identical sequence and bytes;
an unknown mutation outcome blocks new operations until resolved or the whole
session is safely retired.

Any telemetry loss, truncated capture, missing final record, invalid hash,
memory error, unexplained reset or optical mismatch disqualifies a performance
result. Outcome vocabulary is PASS, FAIL, INCONCLUSIVE, BLOCKED or NOT_RUN, with
the applicable evidence class. Do not convert a timeout to a slow successful
sample or discard it because another worker remained alive.
