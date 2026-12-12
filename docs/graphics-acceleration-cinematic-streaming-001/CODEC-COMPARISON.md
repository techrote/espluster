# Codec comparison — executable exact formats and retained adverse findings

**Disposition: Experimental / Draft / HOLD.** The measurements in this document are host functional tests and host benchmarks. No decoder throughput, playback FPS, PSRAM bandwidth or optical observation has been measured on a board in this mission.

## Selected result

For the selected 240 authentic native-resolution CYD-WANDERER frames, exact INDEX8 plus the implemented LZ4 block encoder uses **31,415.50 bytes per frame**, including a sequence palette when first encountered. This is **4.889× smaller than raw RGB565** for this corpus. Exact INDEX8 PackBits uses 34,525.59 bytes per frame; RLE8 on indices uses 37,863.41. These are useful candidates for physical screening, not a target-speed ranking.

The negative findings matter. Applying byte RLE directly to RGB565 almost doubles storage: 307,031.70 bytes per frame. PackBits directly on these RGB565 bytes also expands them to 154,800 bytes per frame. Adjacent pixels often repeat as two-byte values, while the two bytes inside a pixel differ. Word RLE recognises this structure; byte RLE does not. The implemented XOR/PackBits delta path is less space-efficient than independent LZ4 frames for this authentic corpus, despite camera continuity. It therefore does not earn default selection merely because the frames are temporal neighbours.

## Exact implementations and contracts

The portable source is [`gfx_codecs.c`](../../runtime/graphics/codecs/gfx_codecs.c), with an explicit public contract in [`gfx_codecs.h`](../../runtime/graphics/codecs/gfx_codecs.h). Pixel representation and codec are independent fields:

| ID | Codec | Target implementation | Byte interpretation | Recovery/random access |
|---:|---|---|---|---|
| 0 | Raw | Encode and decode | Exact source bytes | Independent frame |
| 1 | RLE8 | Encode and decode | One-byte runs; count 1–255 | Independent block |
| 2 | RLE16 | Encode and decode | Two-byte runs; count 1–255; byte order preserved | Independent block |
| 3 | PackBits | Encode and decode | Literal/run byte packets; NOP 128 refused | Independent block |
| 4 | LZ4 block | Decode in C; deterministic encoder in Python | Standard independent LZ4 block; separate framing required | Independent block |
| 5 | XOR + PackBits | Encode and decode | XOR against exactly identified previous decoded bytes | Previous keyframe and verified dependency chain |

The display reference is RGB565 in **big-endian wire order**. Exact INDEX8 uses a separately identified 512-byte palette containing 256 RGB565_BE entries. It is admitted only when expansion reproduces every display byte. RGB332 is a different, lossy representation and is never labelled exact indexed colour. RGB565_LE is a source conversion format; raw bytes in that order are not the normative display reference.

All C codecs are synchronous, allocation-free and independent of hardware. They accept unaligned byte buffers. Input and destination must not overlap; the destination also must not overlap the previous frame. An error reports zero published bytes and invalidates the entire destination. The caller must not use partially decoded output. Decoders check exact output extent and consume the complete encoded block; RLE zero runs, truncated literals, malformed LZ4 offsets, unsupported IDs and excess output are rejected. Reference CRC checking and palette expansion belong to the surrounding frame transaction, not the block decoder's timing.

The LZ4 decoder follows the [upstream block format](https://github.com/lz4/lz4/blob/v1.10.0/doc/lz4_Block_format.md). It supports overlapping matches and validates end-of-block restrictions. It does not accept the unrelated `.lz4` frame container as a block. Its implementation is original code based on the published format; no upstream LZ4 source was copied into the target. The interoperability tool dynamically uses the host's independently installed liblz4 and records its version.

## Reproduction

From the repository root, with a C compiler and Python 3.10 or newer:

```sh
python3 runtime/graphics/codecs/codec_lab.py interop --output build/gfx-codec-interop
python3 runtime/graphics/codecs/codec_lab.py compare build/corpus-screen/manifest.json \
  --output build/gfx-codec-comparison --repeats 3 --warmup 2 --lossy
```

On Windows, `py -3` may replace `python3`; pass `--library path\to\gfx_codecs.dll` if the target library was built separately. The comparison refuses to silently substitute Python decoder timing when a C compiler/library is unavailable. Corpus and package generation use only Python's standard library. The independent LZ4 interoperability test additionally requires liblz4.

The tool verifies each reference SHA-256, CRC32 and extent before use, then checks the C decoder's complete output against the input representation. Palette expansion is independently checked against the RGB565 reference. Native functions are called through `ctypes`; all buffers are allocated before timed samples. Two warmups precede three measured repeats, and variant order alternates. Every measured sample is retained, including the slowest. The raw CSV contains clip, frame, representation, codec, actual keyframe codec, repeat and order.

The fixture selected for the first complete comparison is the **360-frame / 18-clip screen corpus**. It contains 240 authentic scalar-renderer frames and 120 deliberately separate synthetic frames. The authentic camera sequences cover Crystal Run, Roofed Atlas and Longwood. Synthetic panels, text, particles, cellular automata, procedural texture and entropy stress are present. Any later photographic supplement must retain its own manifest identity and result set rather than retroactively changing this comparison's population.

## Selected authentic corpus storage results

The figures below include each newly encountered sequence palette once. They exclude a transport/container header, index tables, alignment padding and filesystem allocation overhead. All 240 native frames are 153,600 display bytes. A decoder's output still has to reach the LCD; compression of storage does not reduce full-screen RGB565 display traffic.

| Representation | Codec | Mean bytes/frame | Ratio against raw display bytes | Exact display bytes? |
|---|---|---:|---:|---|
| RGB565_BE | Raw | 153,600.00 | 1.000× | Yes |
| RGB565_BE | RLE8 | 307,031.70 | 0.500× | Yes |
| RGB565_BE | RLE16 | 56,756.71 | 2.706× | Yes |
| RGB565_BE | PackBits | 154,800.00 | 0.992× | Yes |
| RGB565_BE | LZ4 block | 48,918.01 | 3.140× | Yes |
| RGB565_BE | XOR/PackBits, periodic raw keyframes | 114,379.55 | 1.343× | Yes |
| INDEX8 | Raw | 76,825.60 | 1.999× | Yes |
| INDEX8 | RLE8 | 37,863.41 | 4.057× | Yes |
| INDEX8 | PackBits | 34,525.59 | 4.449× | Yes |
| INDEX8 | LZ4 block | 31,415.50 | 4.889× | Yes |
| INDEX8 | XOR/PackBits, periodic raw keyframes | 47,739.19 | 3.217× | Yes |

Corpus-wide averages can hide workload differences. The retained JSON contains one entry per clip/representation/codec; use those entries when selecting an application. In particular, a deterministic high-entropy image should not be forced into a palette or compression format that expands it. An eventual automatic selector should compare **complete resident bytes plus decoder cost** and retain raw fallback. This mission does not present such a host storage winner as a measured target pipeline winner.

### Photographic supplement

A separate 20-frame photographic pan from the pinned NASA astronaut asset was subsequently compared without changing the 360-frame screen population. Its references contain more than 256 exact colours, so the tool correctly refused exact INDEX8. The supplement passed 120 exact codec variants with 360 raw host timing samples. It is retained under `build/gfx-codec-photography` with a distinct manifest hash.

| Photographic RGB565_BE codec | Mean bytes/frame | Ratio against raw display bytes |
|---|---:|---:|
| Raw | 153,600.00 | 1.000× |
| RLE8 | 273,241.30 | 0.562× |
| RLE16 | 174,335.10 | 0.881× |
| PackBits | 139,394.80 | 1.102× |
| LZ4 block | 107,400.85 | 1.430× |
| XOR/PackBits with raw keyframes | 144,365.55 | 1.064× |

This changes the engineering conclusion: the 4.889× exact storage result depends on an authentic palette-based renderer. It does not transfer to photographic imagery. Even word RLE expands this supplement. LZ4 remains useful for storage here, but the gain is much smaller; physical decoder cost could consume the saved read time on a fast local memory path. Both the uncompressed control and a raw fallback must remain available.

At 20 FPS, the selected authentic INDEX8/LZ4 payload average corresponds analytically to 628,310 bytes/s of compressed storage reads. That calculation is not observed streaming throughput, and a deadline budget must use individual large/slow frames, not only the mean. LCD output remains 3,072,000 bytes/s at 20 FPS for full native refresh.

## Qualification evidence

| Evidence | Observed result | Scope |
|---|---|---|
| `test_codecs.c` | 340,496 checks passed, including 100,000 seeded malformed-input cases | Native host C; AddressSanitizer and UndefinedBehaviorSanitizer |
| Independent interoperability | 75 source populations passed | Python encoder→liblz4 decoder; liblz4 encoder→C and Python decoders; Python baseline encoders→C decoder |
| Selected corpus | 3,760 exact decode variants passed | 360 frames; native RGB565 and admitted exact INDEX8 variants |
| Raw decoder samples | 11,280 retained | C block decode via Python FFI, host only |
| Photographic supplement | 120 exact variants and 360 raw samples passed | 20 native frames; no exact INDEX8 admitted |
| Temporal fault tests | Passed | Wrong CRC, poisoned chain, changed cancellation/scene/palette generation, missing frame and keyframe recovery |

The native host compiler was GCC 14.2.0 and the independent LZ4 library reported 1.10.0. Full compiler commands, library/source hashes, host metadata and corpus manifest hash are in the receipts. LeakSanitizer could not run under this execution environment's ptrace constraints; it was explicitly disabled while AddressSanitizer and UndefinedBehaviorSanitizer remained active. The codec uses no allocation, and the test harness frees its own buffers. This limitation is retained, not presented as a LeakSanitizer pass.

The benchmark JSON records median, p95, p99 and maximum host latency, Python encoding cost, exact payload sizes and **calculated decoder buffer requirements**. A buffer requirement is not a measured process memory peak. Host encoding uses a small deterministic Python encoder and is not a performance implementation. `ctypes` overhead is included in C decode timings. No fitted host-to-S3 multiplier is used.

## Temporal integrity and publication

[`gfx_temporal.c`](../../runtime/graphics/codecs/gfx_temporal.c) is a bounded state helper around the block codec. It checks scene, palette and cancellation generation, consecutive frame index, expected previous-frame CRC, exact decoded extent and current-frame CRC. A failed delta invalidates the chain; subsequent deltas cannot quietly continue. Recovery requires a non-delta keyframe. The screening comparison uses a maximum 20-frame keyframe interval, with earlier keyframes on missing bases or changed palettes.

Independent compressed frames support direct seek and reverse order. Delta sequences require replay from the preceding keyframe or an additional decoded-frame cache. No random-access timing has been measured on a physical storage device. The previous buffer remains caller-owned throughout decode, and display DMA ownership is a separate constraint: passing a CRC does not permit reuse of a buffer still borrowed by DMA.

## Reduced representations and visual checks

The host comparison includes separately labelled RGB332, a coarse 16-colour RGB121 palette with and without ordered dithering, and half-resolution nearest-neighbour rendering/playback reconstruction. It saves a registered RGB565 reconstruction for one midpoint frame of each clip, with changed-pixel count, RGB8 mean absolute error, mean squared error and maximum channel error. These are host representation studies; there is no claim that their target playback decoders or temporal visual quality have been qualified.

A low error on a single frame does not establish good motion quality. Dither flicker, fine foliage loss and edge stepping need registered clip playback and owner inspection. Exact modes remain independently available. The corpus reviewer and stored reconstructions permit such comparisons without changing the reference renderer.

## Storage, tiles and remaining codec scope

The display source contract can package independently encoded frame/strip blocks; the C decoder operates on one explicitly bounded block. General independent compressed-tile packaging, motion-compensated tile deltas, QOI, Heatshrink, MJPEG and lightweight video are **not target-qualified implementations** in this delivery. They must not appear in a capability response as working codecs.

The most useful next comparison is native exact INDEX8 LZ4 versus PackBits versus RLE on an actual S3, with decoder output placed first in internal SRAM and then PSRAM. Measure palette expansion and display submission separately, then the overlapped pipeline. Keep raw/indexed controls. Select codecs based on measured tail latency and usable clip duration after networking, decoder and frame-cache reservations, not the advertised PSRAM capacity or compression ratio alone.
