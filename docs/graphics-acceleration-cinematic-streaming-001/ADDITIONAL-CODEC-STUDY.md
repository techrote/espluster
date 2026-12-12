# Additional codec study: QOI, Heatshrink and independent JPEG frames

**Experimental / Draft / HOLD. Host functionality and host timing only.**
The study adds working pinned encoders and decoders for the three requested
families. It does not add target codec IDs or declare an embedded decoder
qualified. On the matched authentic frames, Heatshrink W11/L4 on exact INDEX8
stores less than this lab's LZ4 baseline, with a higher host decode cost.
QOI is particularly effective on the selected flat interface frames. Both
QOI and Heatshrink expand high-entropy input, making an explicit raw fallback
necessary. JPEG offers the smallest stored frames here, with measurable loss.

## Implementations and source identity

| Implementation | Exact source | Licence / build |
|---|---|---|
| QOI reference encoder/decoder | [`ffb2d2cb74a1de60819b21b939f7209aa53e91c1`](https://github.com/phoboslab/qoi/tree/ffb2d2cb74a1de60819b21b939f7209aa53e91c1) | Original `qoi.h`, MIT; compiled C at O2 |
| Heatshrink | [`7d419e1fa4830d0b919b9b6a91fe2fb786cf3280`](https://github.com/atomicobject/heatshrink/tree/7d419e1fa4830d0b919b9b6a91fe2fb786cf3280) | ISC; unchanged C source, static W8/L4 and W11/L4 configurations, O2 |
| Libjpeg-turbo 3.2.0 | [`c85e6b905bf237038faa936dab160ebfc5da0344`](https://github.com/libjpeg-turbo/libjpeg-turbo/tree/c85e6b905bf237038faa936dab160ebfc5da0344) | Self-built libjpeg API, O2, upstream assembly SIMD disabled; IJG and retained upstream notices |
| Existing LZ4 baseline | `runtime/graphics/codecs/gfx_codecs.c`, `codec_formats.py` | Existing C decoder unchanged, O2; deterministic Python encoder used for stored-byte baseline |

Full file hashes, notices and compiler commands are in
[`VENDOR-PINS.json`](../../runtime/graphics/codec_research/VENDOR-PINS.json) and
the [build receipt](../../runtime/graphics/codec_research/evidence/build-receipt.json).
Compiler optimizations are permitted; disabling upstream JPEG assembly SIMD
does not constitute an instruction-level proof that the host uses no vector
instructions. No host instruction result is transferred to an ESP32 claim.

This software is based in part on the work of the Independent JPEG Group.

## Population and method

Twenty native 320×240 frames were selected by stable identities from the
authenticated screening and photographic manifests:

- Twelve authentic frames: Crystal Run corridor and complex cavern, Roofed
  Atlas stacked geometry, and Longwood forward motion, at frames 0, 9 and 19.
- Three NASA photographic pan frames, at 0, 9 and 19.
- Three deliberately high-entropy frames, at 0, 9 and 19.
- Two synthetic interface frames, at 0 and 19.

This is a 20-frame additional screening population, separate from the earlier
360-frame corpus/codec study. Exact INDEX8 comparisons use the twelve authentic
frames with verified index/palette sidecars; the other populations are not
silently quantized to make them eligible.

Each applicable frame/codec receives one warm-up and three measured repeats,
with forward/reverse codec order alternated. There are **528 retained raw
timing samples**, 176 half-truncation/integrity checks and an additional malformed
JPEG error-recovery check. All 65,536 possible RGB565 values pass the canonical
RGB565→RGB888→RGB565 mapping. Every lossless decoded display frame matches its
original 153,600 bytes exactly. The selected-frame manifest retains reference
hashes, source camera/crop metadata and original corpus identities.

Timing encloses the Python ctypes call into C, including the codec's allocations
and output copies. It excludes file I/O, colour conversion, palette expansion,
CRC/SHA verification and error calculation. JPEG uses ordinary independent
4:2:0 frames, integer slow DCT, fancy decoder upsampling, non-optimized Huffman
coding and quality settings 50/75/90. This evaluates the intraframe building
block used by MJPEG; no AVI/multipart container, temporal decoder or on-device
MJPEG player is implemented.

LZ4 uses the existing deterministic greedy Python encoder once per
frame/representation. Its tool cost is recorded separately; it is not compared
to C encoding throughput. Its C decoder is measured with the same O2 host
harness. This compares the laboratory implementations, not every possible
encoder for these formats. All slow samples remain in the evidence.

## Exact storage comparison on the same frames

Mean stored bytes per independently decodable frame follow. Raw RGB565 is
153,600 bytes throughout. INDEX8 rows include the same 512-byte palette charge
per frame for both Heatshrink and LZ4. A reusable sequence palette could
amortize that charge, but is not assumed here.

| Exact representation / codec | Authentic, 12 frames | Photography, 3 | Entropy, 3 | Interface, 2 |
|---|---:|---:|---:|---:|
| Raw RGB565 |153600|153600|153600|153600|
| LZ4 RGB565 |51357|106144|154203|10412|
| Heatshrink W8/L4 RGB565 |33849|116021|172407|21379|
| Heatshrink W11/L4 RGB565 |24692|95823|172777|19291|
| QOI canonical RGB888 |35652|139175|306868|7853|
| Raw exact INDEX8 + palette |77312|ineligible|ineligible|ineligible|
| LZ4 exact INDEX8 + palette |33572|ineligible|ineligible|ineligible|
| Heatshrink W8/L4 INDEX8 + palette |24593|ineligible|ineligible|ineligible|
| Heatshrink W11/L4 INDEX8 + palette |18031|ineligible|ineligible|ineligible|

Heatshrink W11/L4 indexed storage is approximately 46.3% smaller than this
matched LZ4 indexed baseline. QOI is lossless, but it represents the canonical
RGB888 expansion; its compressed size is compared against 153,600 raw RGB565 bytes,
not the larger 230,400-byte RGB888 intermediate. It does not acquire a native RGB565
storage advantage merely by changing the denominator.

The entropy result is decisive: QOI approaches twice the raw RGB565 size, while
Heatshrink grows by roughly 12.2–12.5%. LZ4 adds about 603 bytes here. Select raw
when compression expands a frame, with that selection carried explicitly in
the frame metadata. These codecs do not create a universal compression ratio.

Heatshrink and LZ4 block sizes exclude a new outer metadata envelope; window
parameters, exact decoded length and integrity metadata are external. QOI
and JPEG include their intrinsic headers. These small framing differences do
not explain the multi-kilobyte results, but must be charged in a final package.

## Host decoding and its limits

These are matched authentic-frame C-call latencies, in microseconds. Each row
has 36 samples. They exclude palette expansion and display transport.

| Decoder / representation | Median | p95 | Maximum |
|---|---:|---:|---:|
| LZ4 INDEX8 |122.7|180.3|258.0|
| Heatshrink W8/L4 INDEX8 |882.6|1186.2|1320.3|
| Heatshrink W11/L4 INDEX8 |713.9|1022.1|1055.0|
| LZ4 RGB565 |200.5|227.3|274.9|
| Heatshrink W8/L4 RGB565 |1172.3|1645.8|1780.8|
| Heatshrink W11/L4 RGB565 |887.6|1161.4|5541.8|
| QOI RGB888 |297.3|471.4|630.6|
| JPEG q75 RGB888 |499.0|722.2|1593.5|

The indexed Heatshrink candidate therefore exchanges substantially smaller
storage for approximately 5.8× the host median decode time of this LZ4 decoder.
That is a host implementation tradeoff, not an S3 speed estimate. The
5541.8 µs Heatshrink tail and the 4543.7 µs QOI entropy tail remain in the raw data;
the shared host is not a real-time timing source. Three repetitions and small
population tails are screening evidence, not a stable target p99 qualification.

Encoding medians and all p95/p99/max values are retained in the
[summary](../../runtime/graphics/codec_research/evidence/summary.json) and
[raw samples](../../runtime/graphics/codec_research/evidence/raw-samples.csv).
An earlier O3 trial is preserved under `evidence/preliminary-o3`; it is not mixed
with this final O2 comparison.

## JPEG quality and photographic storage

RGB888 errors are calculated against the bit-replicated RGB565 reference,
without a colour-space transfer function. They are code-value errors, not a
perceptual score. The raw data also records RMSE, PSNR, maximum channel error,
and the number of changed pixels after truncation back to RGB565.

| JPEG setting | Authentic mean bytes / RGB8 MAE | Photograph mean bytes / RGB8 MAE | Entropy RGB8 MAE |
|---|---:|---:|---:|
| q50,4:2:0 |5679 /3.760|9722 /4.727|52.625|
| q75,4:2:0 |9081 /3.184|14015 /3.861|48.597|
| q90,4:2:0 |17033 /2.487|23298 /2.952|47.546|

At q75, roughly 66.6% of authentic display pixels and 75.5% of photographic display
pixels differ from the exact RGB565 reference. Worst observed channel errors in
those populations are 68 and 79 respectively. The entropy population reaches 255,
and remains strongly distorted even at q90. JPEG quality settings cannot be
treated as exact palette compression.

Registered comparisons retain the same coordinates and show reference,
q75 decoded RGB888 and absolute RGB8 error amplified 8×. The lossless modes require
no visual tolerance because byte equality is mandatory.

![Photographic reference, JPEG and amplified error](../../runtime/graphics/codec_research/evidence/photography-comparison.png)

Full-sequence flicker, ringing during motion, random seek from external
storage and reverse playback I/O remain unmeasured. All frames are independent,
so there is no reference-chain corruption and no temporal compression benefit.

## Memory contract and admission decision

Heatshrink uses static codec objects with no dynamic allocation. On this
host, the encoder/decoder objects are 1554/302 bytes at W8/L4 and 12306/2094 bytes
at W11/L4. The W11 decoder contains a 2048-byte history window, 32-byte input
queue and 14 bytes of state/alignment. These are `sizeof` observations for the
selected compiled ABI, not process-heap measurements or target stack peaks.
The caller still owns input and output storage. The harness writes a complete
decoded frame; a future streaming adapter could feed strips, with its own
integrity/publication and DMA ownership rules.

The unmodified QOI reference encoder requests up to 307222 bytes for this RGB
image, and its decoder requests 230400 bytes. The harness additionally owns
the RGB888 source/output and its staging arrays. A 64-entry RGBA index and other
locals also consume stack. This full-frame reference implementation has not
been admitted to classic CYD memory; a streaming or smaller-block adaptation
would be a separate implementation and qualification task.

JPEG internal allocation peaks were not instrumented. The host caller's RGB888
buffer is 230400 bytes; that alone is not the decoder's complete working set.
No embedded JPEG memory-fit claim follows from this successful host build.

The useful next candidates are exact indexed Heatshrink when resident clip
capacity matters, QOI for suitable interfaces, and JPEG for explicitly lossy
photographic storage. Keep the existing exact raw/LZ4 firmware paths as
qualified functional baselines. A target decoder build, adversarial stream
qualification, target working-memory observation and physical complete-pipeline
comparison are required before any new codec becomes an advertised appliance
capability.
