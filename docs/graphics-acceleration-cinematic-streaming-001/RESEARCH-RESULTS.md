# Graphics acceleration, memory appliances and cinematic streaming — results

**Experimental / Draft / HOLD.** This mission establishes executable software,
source-pinned build candidates and reproducible host evidence. It does not
establish a newly measured physical maximum FPS. See `EVALUATION-CANDIDATE.json`
for the selected firmware source, build receipts and CI identity; later report
publication commits do not silently replace that firmware source.

The selected firmware source is
[`61a714ed597226d3be3168f315a396ae38f89e7b`](https://github.com/techrote/espluster/tree/61a714ed597226d3be3168f315a396ae38f89e7b),
source tree `61d5893784bd41600562214ed6b52b3017e09bf4`.
[CI run 48998974980](https://github.com/techrote/espluster/actions/runs/48998974980)
completed all 20 jobs successfully, covering three host qualification jobs and
18 target profiles. These are host and compiled-target results; physical board
and display campaigns remain **NOT_RUN**. Later delivery-report commits describe
this selected source and do not change the firmware identities.

## Principal conclusions

The strongest implemented standalone playback candidate is an exact native
RGB565/INDEX8 pipeline with bounded internal-SRAM DMA staging, independent frame
decoding, explicit descriptor retirement and full-frame transfer. Its optional
single-address-window mode removes repeated LCD address setup while preserving
strip staging. Two buffers are a sensible first physical candidate; strip size,
buffer count and the single-window assumption remain measured choices for the
actual panel. There is no physical evidence yet that triple buffering is faster.

Exact INDEX8 with the original palette is the most useful initial representation
for these authentic renderer scenes. LZ4 is the implemented embedded compressed
baseline. A new matched host study makes Heatshrink W11/L4 a serious storage
candidate, but its slower decoding prevents selecting it as the playback winner
before MCU measurement. Photographic input is separately represented as RGB565;
it is not silently quantized into an allegedly exact256-colour palette.

Resident memory substantially reduces the cost of an offloaded operation when
inputs and outputs can remain there. Nevertheless, **none of the measured host
offload cases beat matched local C execution plus the same CRC calculation**.
The present1024-byte stop-and-wait control exchange is expensive. The ESP8266
UART-hex appliance is a working storage/control reference with a clear negative
live-streaming result, not a cheap native-rate video server.

The S3 has actual dedicated firmware and linked optional vector instructions.
All supported/buildable memory profiles are separately named, including isolated
120 MHz candidates. Build success proves configuration/toolchain compatibility;
physical integrity, thermal stability and performance still require the finite
DevRig campaigns. No custom memory hardware was enabled.

## Evidence populations and comparability

| Population | Work performed | Measurement class |
|---|---|---|
| Common screen corpus |360 frames across18 clips;240 authentic Crystal Run/Roofed Atlas/Longwood frames and120 varied synthetic frames | Deterministic host-generated reference assets |
| Longer staged corpus |750 authentic frame positions;3s/30FPS,5s/20FPS,1s/60FPS in each scene | Host functional corpus generation |
| Two-second supplement | 660 authentic frame positions across 9 clips; 2 s at 20/30/60 FPS in each of the three scenes; 360 unique reference assets shared across sample grids | Separate host functional corpus generation |
| Photographic supplement |20 native photographic pan frames from a source-attributed NASA image | Independent non-palette reference population |
| Main exact codec comparison |3,760 frame/format/codec cases;11,280 retained measured decode samples | Host C decoder/functionality and host benchmark |
| Photographic codec comparison |120 exact cases;360 measured samples | Separate host population |
| Additional codec study |20 matched frames,528 retained timing samples,176 frame/codec negative controls | Host QOI/Heatshrink/JPEG/LZ4 comparison |
| Dirty-region study |1,800 frame/mode rows;228 authentic consecutive-frame pairs after clip starts | Actual portable C planner and analytical wire accounting |
| Distributed camera rendering |Three runs at each of1/2/4/8 independent native processes,20 fixed camera positions per run | Actual host parallel execution, not MCU emulation |
| Offload crossover |Two cohorts, each225 measured samples plus45 warm-ups | Actual C service and independent encoded client over host pipes |
| Firmware |Classic ESP32, S3, ESP8266 and stock RP2350 source builds | Compiled target/resource observations |
| New physical boards/displays |No physical session | NOT_RUN |

The full1/2/3/5-second by20/30/60-FPS camera-generation cross-product is supported
by the generator but was not exhaustively materialized. Content-addressed assets
avoid duplicating identical reference images. Scene, camera, palette, timestamp,
frame hashes, actual generator-input hashes and reproducible commands accompany
the manifests. No host timing is promoted to an embedded performance result.

The two-second supplement follows the curved trajectory in Crystal Run, Roofed
Atlas and Longwood. Its `build/corpus-two-second/manifest.json` records 40, 60 and
120 frame positions per scene at 20, 30 and 60 FPS, respectively: 660 positions in
nine clips, backed by 360 unique content-addressed RGB565 assets. The manifest
SHA-256 is `96a6b39b2c2dc0433c4a4110be0eb7d0dd88f12a64f70524bbf7ad04c400fa25`.
This is an additional generation/exactness population; it is not included in
the original 3,760-case compression comparison or its timing sample count.

## Standalone display architecture

The classic CYD application offers serial selection of clips, finite duration,
rate/unlimited mode, supported clock, strips, one/two/three buffers, blocking or
asynchronous transport, full/partial updates, source storage, integrity checking
and instrumentation. It is an independently usable lab application, not a new
CYD-WANDERER navigation mode. The supplied diagnostic controls and the separate
one-second authentic20-frame LZ4 image have distinct fixture identities.

The driver uses explicit finite SPI queue/result waits and exclusive bounded
console output. It tracks accepted versus retired descriptors and never treats
a timeout as proof that DMA released its buffer. Coverage validation rejects
duplicate halves/overlapping rectangles as a supposedly complete fresh frame.
Cancellation retains or quarantines uncertain ownership. The authentic fixture
is independently decoded using the actual emitted C header and firmware decoder:
all3,072,000 display bytes match the reference, with20 corruption controls.

At16-row strips, ordinary region addressing uses15 address windows,165 address
command bytes and90 SPI descriptors. `address frame-stream` uses one address
window,11 command bytes and20 descriptors while sending the same153,600 pixel
bytes. Its benefit must be measured; actual ILI9341 continuation across the
selected chip-select transaction gaps remains a physical acceptance condition.

| Requested SPI clock | Raw full-screen payload time | Payload-only ceiling |
|---:|---:|---:|
|20MHz |61.44ms |16.28FPS |
|40MHz |30.72ms |32.55FPS |
|80MHz |15.36ms |65.10FPS |

At40MHz,30FPS leaves about2.61ms beyond the raw payload; at80MHz,60FPS leaves
about1.31ms. Address setup, scheduling, DMA gaps, memory/cache contention and
non-overlapped decode eat those margins. Buffering overlaps work but cannot
increase the wire's bit rate. Actual achieved peripheral clock and optical
refresh require independent measurement.

Historical CYD-WANDERER evidence was recovered rather than estimated: three
samples per clock yielded median transfer-equivalent36.347ms at40MHz and
20.966ms at80MHz, corresponding to27.51 and47.70 completed transfer equivalents
per second. These older observations are not a new sustained playback or optical
result. Their touch/foreground defects remain adverse context. The separate
CYD-VISI0NS PIPE1 evidence times final submission rather than final retirement;
it is not interchangeable with those transfer results.

### Partial updates did not justify a camera-motion default

For the authentic consecutive-frame population,61.89% of pixels changed, yet
merged16-pixel tiles transmitted97.51%. Mean addressing-inclusive bytes were
about149,974 versus153,765 for the comparable full-strip path: only2.47% saved.
Unmerged tiles required about108.84 windows per frame versus15 full strips.
Fine changes distributed across most tiles consume nearly a full refresh plus
extra setup. Interfaces and localized animation can differ; the planner retains
scanlines, fixed/merged tiles, bounds and full-frame fallback for those workloads.

## Exact encoding and storage

The main240-authentic-frame comparison finds mean storage of31,415.50 bytes for
exact INDEX8/LZ4 when charging the shared sequence palette appropriately: about
4.89 times smaller than153,600-byte raw RGB565. INDEX8/PackBits averages34,525.59
bytes and INDEX8/RLE37,863.41. Byte-RLE and PackBits on raw RGB565 expand this
population; naive XOR/PackBits does not beat independent LZ4. These are corpus
statistics, not a guarantee for every camera motion.

An apples-to-apples additional study uses the same twelve authentic frames and
charges512 palette bytes per independent indexed frame:

| Exact representation | Mean bytes/frame | Host median decode |
|---|---:|---:|
|Raw RGB565 |153,600 |Copy baseline; no compressed-decoder claim |
|LZ4 RGB565 |51,357 |200.5µs |
|Heatshrink W11/L4 RGB565 |24,692 |887.6µs |
|QOI canonical RGB888, reconstructed exactly to565 |35,652 |297.3µs |
|LZ4 exact INDEX8 + palette |33,572 |122.7µs |
|Heatshrink W11/L4 exact INDEX8 + palette |18,031 |713.9µs |

These medians time the host ctypes call into the C decoder, including its
allocations and output copies. They exclude file I/O, RGB565/RGB888 conversion,
palette expansion, CRC/SHA verification, visual-error calculation and display
transport. In particular, the INDEX8 and QOI values are **not complete frame
preparation times**. The exact RGB565 comparison is performed separately, as
recorded in the [additional codec study](ADDITIONAL-CODEC-STUDY.md).

Thus Heatshrink's matched indexed storage is46.3% smaller, while median host
decode takes about5.8 times longer. Different frame populations and palette
charges explain why the main LZ4 mean differs; do not compare them as though
they were the same experiment. All exact modes are verified at the final RGB565
display-byte boundary. LZ4 interoperability was also checked independently with
system liblz4 in both directions.

For the three photographic frames in the matched additional study, LZ4 RGB565
averages106,144 bytes and Heatshrink W11 RGB56595,823. QOI averages139,175. On
entropy frames, QOI reaches306,868 bytes and Heatshrink roughly172KB, larger than
raw. Raw fallback is mandatory. QOI's unmodified full-frame RGB888 allocation
also makes it a poor assumed fit for classic CYD memory.

JPEG quality75 averages9,081 bytes on the twelve authentic frames and14,015 on
the three photographs, but changes about66.6% and75.5% of final565 pixels.
RGB8 mean absolute errors are3.184 and3.861 respectively; high-entropy error is
much worse. This is useful evidence for an explicitly lossy independent-frame
pipeline, not an exact replacement or an embedded MJPEG qualification. Registered
visual comparisons, quality50/90 results and the library's error recovery control
are retained. The JPEG internal peak allocation remains unmeasured.

### Capacity must use measured available memory

At20FPS, raw565 consumes3,072,000 bytes/s (about2.93MiB/s), while raw INDEX8
consumes1,536,000 bytes/s (about1.46MiB/s), plus palettes and metadata. An
advertised2/8MiB PSRAM capacity is not all available to clips. The memory firmware
reports detection, allocation, free/largest block and a bounded frame-ring probe;
network/engine/DMA reservations and the eventual application's actual working set
must be deducted separately. The current ring probe is capped at64 allocations
and reports that cap; it cannot establish final-game capacity by itself.

## PSRAM configuration status

Pinned ESP-IDF5.5.1 supports distinct quad and octal configurations; each compiled
profile records its actual expanded SDK settings. The supplied set includes no-
PSRAM control, quad40/80/conditional120, octal40/80/experimental120 and a quad40
memory-appliance role. Quad120 and octal120 have different flash pairing and
stability conditions. The latter remains isolated experimental software with a
recovery prerequisite, including possible failure during boot calibration.

The signalling ceilings are20/40/60MB/s for quad SDR at40/80/120MHz and
80/160/240MB/s for octal DDR. These are not application memory bandwidth. The
implemented finite benchmark covers address/walking-bit/pseudorandom integrity,
sequential reads/writes and copies, random-byte and strided short-burst reads,
multiple block sizes/alignments, dual-core work,
checksums and bounded allocation probes. Target frequency, throughput, thermal
stability and corruption rates remain physically unmeasured. See the official
sources and explicit profile admission in [PSRAM-CHARACTERISATION.md](PSRAM-CHARACTERISATION.md).

## S3 kernels and resident execution

Portable references and candidates cover palette expansion, copies, byte order,
XOR, blending, indexed composition, scaling, comparisons, dirty tiles and CRC.
Their awkward sizes, alignment, tails, overlap rules and guarded extents have
3,177,714 host checks. The encoded RG01 service has602 independent host checks;
the scheduler has1,028. Optional S3 vector copy/XOR instructions are actually
linked and inspected (`EE.VLD.128.IP`, `EE.XORQ`, `EE.VST.128.IP`), with scalar
fallbacks. No host SIMD result is used to qualify an S3 speedup.

RG01 extends the existing ESPL capability/service, preserving legacy capability
responses and wire framing. It does not allocate a parallel incompatible RPC.
Implemented remote operations include transforms and checksum-backed immutable
publication; other proposed semantic operations are explicitly future work.
Local frame/sequence APIs retain owner, bank, epoch and object generation.
Independent review found and corrected a real stale-retirement/handle-reuse
defect; the original reproducer remains in the evidence.

The physical question "which S3 kernels justify dedicated acceleration?" remains
open. Palette conversion, copy/XOR and comparison are useful initial target
microbenchmarks, but usefulness depends on resident placement and communication.
Simple transforms with newly transferred input and fully returned output have
little arithmetic to amortize the link. Rendering, multi-operation chains and
small returned summaries are more promising next measurements.

## Offload crossover and distributed preparation

Matched GCC14.2 `-O2` host executables produced these first-cohort medians for
76,800 pixels. Output verification is kept comparable:

| Operation | Local C + CRC | Fresh-input pipeline | Resident, checksum result | Resident + full readback |
|---|---:|---:|---:|---:|
|Palette expansion |1.477ms |22.745ms |3.710ms |11.224ms |
|Copy |1.499ms |26.453ms |3.729ms |11.100ms |
|XOR |1.468ms |44.684ms |4.216ms |13.124ms |

Resident checksum-only operation is about6.13×/7.09×/10.60× faster than the
corresponding fresh-transfer pipeline, yet remains slower than local+CRC. A
second full cohort retains the same negative crossover conclusion. The native
worker executes four service quanta per request; its round-trip counts must not
be projected onto the physical S3 foreground loop.

Complete-frame camera generation is genuinely parallelizable. Three alternating
host runs gave median preparation times of402.52ms with one process,203.50ms
with two,111.52ms with four and73.11ms with eight: about5.51× speedup at eight
processes,68.8% parallel efficiency. Each process computed its assigned actual
poses; the coordinator verified every source/palette/pose/hash before publishing
the ordered sequence. This is host evidence, not eight S3 boards. The complete
camera renderer is not yet installed in S3 firmware.

The scheduler handles out-of-order results, duplicates, cancellation, retries,
worker loss and scene/palette invalidation. It does not publish a sequence with
missing required frames. A32-object resident bank cannot hold an arbitrary
300-frame clip as separate frame handles; segmented/packed frame-bank storage
is a concrete next architectural task, not implied coherent shared memory.

## Interconnect and ESP8266 findings

Native20FPS needs1.536MB/s indexed or3.072MB/s565;60FPS needs4.608/9.216MB/s.
USB full-speed12Mbit/s cannot carry even uncompressed native indexed20FPS before
overhead. The existing fabric's minimum two1024-byte slots per960 useful bytes
limits stop-and-wait payload efficiency to46.875% before setup/ready delays.

ESP8266 firmware provides a bounded volatile8KiB bank or immutable authentic
flash sequence, with inherited CRC/replay/ownership semantics. Sixteen compressed
authentic frames occupy612,762 bytes in the selected flash fixture. Both appliance
roles have `BUILD_ONLY_MATCHED` receipts at the selected `61a714ed` source in
[CI run 48998974980](https://github.com/techrote/espluster/actions/runs/48998974980).
The retrieved receipts at
`build/delivery-inputs/artifacts/esp8266/esp8266-{sram,flash}/receipt.json`
verify source/profile/core/role markers, the 4 MiB DIO/40 MHz image headers,
actual package pins, and byte-identical BIN reconstruction from each ELF. The
flash receipt additionally verifies the exact payload and decoded references.

| Selected-source ESP8266 role | Application section bytes / limit | Static RAM bytes / reported limit |
|---|---:|---:|
| 8 KiB volatile SRAM bank | 276,471 / 1,044,464 | 65,176 / 81,920 |
| Immutable 16-frame flash bank | 890,195 / 1,044,464 | 57,172 / 81,920 |

The SRAM role already uses **79.6% of the reported static RAM budget** to offer
an 8 KiB bank. Its 16,744-byte budget remainder is not measured free heap and
provides no established allowance for runtime stacks, networking or additional
decoders. This is a material constraint on extending that appliance. The flash
application has 154,269 bytes of application-budget headroom; these section
counts are distinct from the complete BIN file sizes. Runtime memory,
throughput and reliability remain physically unmeasured.

The earlier twenty-frame image at source `7ebfe40e` exceeded the admitted
application slot by 6,019 bytes and remains a rejected configuration; the later
16-frame pass does not erase that resource failure.

The115200-baud8N1 hex envelope has about2.70kB/s theoretical useful bandwidth,
requiring at least about228 seconds to read the sixteen-frame fixture. It can
contribute inspectable cheap storage or preload capacity, but this implementation
does not establish an economic or throughput advantage over other storage.

No Wi-Fi/SPI/SD/native-PSRAM ESP8266 acceleration claim is made. A negative result
is acceptable: retain the appliance only if later capacity, transfer, power and
cost measurements justify it. Do not add it merely to increase processor count.

## Hardware implications and next decisions

The next ESPluster design should prioritize independently owned resident banks,
efficient bulk movement, local operation chains, reliable retirement and useful
capacity after reservations. Processor count alone is a weak design metric.
Multiple banks remain explicit addressed resources, not cache-coherent RAM.
Stock-board diagnosis should precede custom carrier or memory-tile integration.

The first physical decisions are the actual CYD40/80 transport frontier, S3
quad/octal memory integrity and decoder speed, and the value of resident S3
operations under an admitted link. Those findings determine whether to invest
next in faster wired transport, more resident capacity, tighter decoder memory
use or full camera-worker porting. The broader waypoint-cinema navigation mode
belongs to its subsequent consumer mission.

The executable scope, negative results and missing physical measurements remain
visible in [FAILURE-AND-LIMITATION-LEDGER.md](FAILURE-AND-LIMITATION-LEDGER.md).
Finite local campaigns are in [PHYSICAL-QUALIFICATION.md](PHYSICAL-QUALIFICATION.md);
they do not grant device-operation authorization.
