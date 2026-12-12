# Additional codecs: bounded host study

Experimental / Draft / HOLD. This directory adds executable QOI, Heatshrink and
independent JPEG-frame experiments after the working firmware codec baseline.
It introduces no target codec IDs, decoder capability claims or firmware changes.

See [the research report](../../../docs/graphics-acceleration-cinematic-streaming-001/ADDITIONAL-CODEC-STUDY.md),
[source pins](VENDOR-PINS.json), [raw samples](evidence/raw-samples.csv),
[summary](evidence/summary.json) and [exact selected frames](evidence/selection.json).

## Reproduce

Requirements: Linux, Git, CMake, a C11 compiler, Python 3, NumPy and Pillow.
The source build and benchmark were exercised on Linux x86-64. Windows owners
can use WSL 2 for these host experiments; native Windows builds are unqualified.
No serial port, connected board or device lease is needed.

From the ESPluster repository root, after generating the two corpus manifests:

```sh
python3 runtime/graphics/codec_research/build_host.py \
  --upstream-root build/codec-upstream --output build/additional-codecs
python3 runtime/graphics/codec_research/study.py \
  --screen build/corpus-screen/manifest.json \
  --photography build/corpus-photography/manifest.json \
  --libraries build/additional-codecs \
  --output build/additional-codecs/results --repetitions 3
```

The builder fetches only the pinned libjpeg-turbo 3.2.0 source if absent, verifies
its full Git commit and clean state, verifies vendored QOI/Heatshrink hashes,
and compiles the selected libraries. Both Heatshrink window variants use
32-byte input queues, 32-byte sink calls, 64-byte poll spans, four lookahead
bits and static storage. No vendored source is modified. Compile-time override
definitions replace the upstream configuration header's defaults explicitly.
The older upstream encoder's intentional switch fallthrough remains a compiler
warning, with `-Wno-error=implicit-fallthrough`; other warnings are errors.

`study.py` selects exactly 20 frames by stable clip/frame identities and verifies
source SHA256 and CRC32 before use. It retains every timed repetition, exact
encoded/display hashes, error measurements and negative controls. Encoded
samples are written to the chosen output directory, and can be regenerated
from their hashes without duplicating the corpus in the repository. The
committed evidence includes registered PNG comparisons for authentic,
photographic, interface and entropy cases.

The benchmark's C ABI is an owner-controlled host harness, not an untrusted
transport endpoint. Full-sized source/output storage belongs to the harness.
Input allocation validity remains the caller's responsibility. Heatshrink
streams require expected length and reference integrity metadata outside the
codec. The study never interprets a successful decoder return alone as proof
that a frame is correct.

## Licensing and provenance

QOI's original header and MIT licence are retained under `vendor/qoi`.
Heatshrink's original C implementation, headers and ISC licence are retained
under `vendor/heatshrink`. Libjpeg-turbo is fetched at an immutable pin; its
complete `LICENSE.md` and `README.ijg` are retained under `vendor/libjpeg-turbo`.

**This software is based in part on the work of the Independent JPEG Group.**

The existing ESPluster LZ4 C decoder and deterministic Python encoder are used
unchanged. The build receipt binds their exact hashes. LZ4 Python encoding time
is a separately labelled tool cost and is not ranked against C encoder timing.
No host decoder speed is evidence of S3 SIMD, target memory fit or LCD FPS.
