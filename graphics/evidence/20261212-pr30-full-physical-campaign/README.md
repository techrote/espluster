# ESPluster PR #30 owner-authorized physical follow-up index

These are physical app-only lab variants based on PR #30, not a requalification of its original image or an update to the PR head. Design-selected changes, hashes and the newest exact [strip/pre-roll report](../20261212-dot-strip-and-preroll/README.md) are retained separately.

- [Classic baseline and alternate sweeps](prior-cyd-cases.csv): 196 historical rows including capacity refusals, clock controls, 10-minute tests and unsustained timings. Treat rows with `LOG_LOSS_INVALID`, mismatches, misses or merely startup verification as adverse/limited, not qualifications. Aliases COM9/13 here predate the subsequent COM13/14 lab assignment.
- [V1 strip-checksum A/B](prior-strip-v1.csv), 32 rows. [V2 strip-size/palette tuning](prior-margin-v2.csv), 43 rows. [V3 code and dual-board 30 FPS qualification](../20261212-dot-strip-and-preroll/README.md). Full-output strip verification has different rollback semantics from whole-frame prevalidation.
- [S3 internal buffer, ROM CRC and flash placement sweep](prior-s3-placement.csv), 76 verified rows. The separate pre-roll follow-up is CPU only, not display throughput.

## No-flash dense camera-motion dirty policy control

Current COM13 and COM14 V3 apps, 320×240 20-frame exact cave clip, fast palette, whole-frame decoded and wire checks on all policies, 16-row/three-buffer asynchronously submitted **region-addressed** comparison. Both strip-CRC switches are off for fairness because the existing firmware refuses them with partial updates. This cross-over is not the separate peak path (frame-stream and split checks). Reversed test order on the second board. 30 cases: 80 MHz uncapped, 80 MHz 20 FPS instrumented, 40 MHz uncapped; five policies per clock/pace per board. Film and code are the same; no new flash.

| Mode | 80 MHz uncapped | 40 MHz uncapped |
|---|---:|---:|
| Full | 20.61 | 15.65 |
| Merged tiles | 16.00 | 12.87 |
| Tiles | 15.16 | 12.61 |
| Scanlines | 13.28 | 11.05 |
| Bounds | 12.84 | 10.80 |

Full alone cleared all 60 paced 20 FPS slots on both boards. At the detailed COM13 80 MHz comparison, representative frame deltas are ~37.7k/76.8k pixels (49%) but spatially dispersed: median transferred 76,800 for full/scanlines/bounds/tiles and 76,544 for merged. Planning p95 about 0.031 ms for full versus 14.7–28.4 ms for dirty. The measured dense-motion conclusion is to keep direct full-window DMA. It does **not** locate the sparse-content crossover. Use variable compact and dispersed masks with the same exact changed-pixel count, and time both hint-derived and scanned region planning before selecting a hybrid; keeping a producer-supplied dirty map may matter more than changing DMA policy. No source changes to the running firmware, no optical measurement. Twenty 80 MHz endpoint GRAM comparisons checked 1,536,000 pixels total, zero incorrect. 40 MHz now has transport timing only.

[Matched CSV](cyd-dirty-crossover.csv) · [physical capture](capture_dirty_crossover_first.py). The capture builds on the already qualified bench, including the source-matched UART runner and authenticated cave manifest. 
