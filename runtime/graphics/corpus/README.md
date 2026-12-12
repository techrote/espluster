# Reproducible native graphics corpus

`generate.py` produces independent 320×240 RGB565_BE frames from retained
CYD-WANDERER scalar scenes plus deliberately varied synthetic workloads. It
requires a read-only local donor repository containing the two pinned commits.
It never edits or fetches into that donor.

## Renderer provenance

- Primary authentic scalar lineage:
  `1e579c617395fd44cb869ee819696d10527cc40b`.
- Retained Roofed Rendering Alternatives report/native fixture adapter:
  `7573580ba0296506f0e0ddccf39cabaf5da3944b`.

The earlier scalar checkpoint exposes true native mode for Crystal Run but
forces 160×120 for the Atlas/Longwood scene cases. The selected retained report
contains `CAVERN_LAB_NATIVE`, which exposes native mode for those cases. The
generator builds that source-pinned retained adapter rather than silently
enlarging a low-resolution image. It verifies scalar ancestry, uses
`-DCAVERN_LAB_NATIVE -fno-fast-math`, and asserts **76,800 independently sampled
pixels**, repeat factor one and complete strip ownership for every frame.

The source archive is extracted under the ignored output build folder. No donor
renderer implementation is copied into ESPluster source. Existing donor notices
remain in the archived files. Repository/asset licence disposition is tracked
by the root provenance report; this adapter does not invent a licence grant.

The host fixture uses the retained private-access technique to set camera
states, without transplanting LCD, touch or foreground worker waits. Its
predefined poses are sampled for body clearance and recorded individually.
These are representative reproducible camera trajectories, not a completed
continuous collision/navigation planner.

## Generate and review

From the ESPluster repository root:

```sh
python runtime/graphics/corpus/generate.py --donor /path/to/CYD-WANDERER \
  --out build/corpus-screen --synthetic
python runtime/graphics/corpus/generate.py --donor /path/to/CYD-WANDERER \
  --out build/corpus-staged --motions curve --staged
python runtime/graphics/corpus/review.py --manifest build/corpus-screen/manifest.json \
  --out build/corpus-screen/reviewer.html --frames-per-clip 5
```

On Windows use `py -3` in place of `python` and an installed MinGW/LLVM compiler
compatible with the retained GNU private-access fixture. `--cxx` selects the C++
compiler. Native worker/protocol and portable C tests separately support MSVC;
the source-pinned renderer fixture is not claimed to compile under unmodified
MSVC. Commands never require a serial device or connected board.

The screen profile generates four motions per scene, one second at 20 FPS:
Crystal Run corridor/complex/curve/360° rotation; Roofed Atlas curve/stacked
geometry/pitch/180° rotation; Longwood forward/90° rotation/near-wall/lighting.
`--synthetic` adds panels, text scrolling, particles, a cellular pattern,
procedural texture and high-entropy data. Photography is supplied separately by
the source-pinned root photographic corpus tool and asset provenance record.

The staged profile selects 3 seconds at 30 FPS, 5 seconds at 20 FPS and 1 second
at 60 FPS for every requested motion. The full supported matrix can be generated
with `--profile extended --durations 1 2 3 5 --fps 20 30 60`; it is optional
because the complete cross-product is large. No performance result is inferred
for a combination that has only a generation interface.

Actual initial outputs were 360 screen frames/18 clips, including 240 authentic
frames and 120 synthetic frames; 357 unique reference assets were stored. The
staged run generated 750 authentic frames/9 clips, with 600 unique assets after
content deduplication. Every authentic frame had a native sample assertion,
body-clear pose and exact INDEX8 sidecar. Identical endpoint or shared-pose
references share files; they are not silently counted as additional distinct
visual content in throughput analysis.

The manifest records exact generator/capture hashes used at generation. Earlier
screen output precedes later CLI/partition additions; retain its recorded
identity or regenerate for the final source, rather than rewriting provenance.

## Manifest and assets

`espluster.graphics.corpus.v1` records source pins, compiler/build receipt,
resolution, clip/scene/palette identities, intended timestamps, camera state,
permitted quality losses, reference SHA256 and CRC32. RGB565 assets are exactly
153,600 bytes. Native INDEX8 assets are 76,800 bytes and use a 512-byte BE565
palette. Generator registration independently expands every index frame and
requires equality with the raw reference. This is exact palette indexing and
has no RGB332 colour loss.

Paths are relative to the manifest. Content-addressed files under `assets/`
deduplicate repeated references across clips. Generation intermediates are
removed; pinned build inputs and receipts remain. Host rendering times are
labelled `render_us_host`, never board timings.

The offline reviewer embeds hash-verified PNG previews, supports clip/frame
selection and playback of selected sample timestamps, and shows registered
lossy RGB332, reduced-resolution and limited-palette comparisons with numerical
error. It makes no network requests. Its sparse preview playback is explicitly
not a full-rate benchmark or optical qualification measurement.

For independent process rendering, each built capture executable additionally
accepts `FRAME_START FRAME_STEP` after `MOTION SECONDS FPS OUTPUT`. Global camera
states/timestamps remain unchanged. `tools/render_parallel.py` verifies exact
single-worker equality before sequence publication.
