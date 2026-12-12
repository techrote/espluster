# COM14 LCD dirty update limits at 40 and 80 MHz

**Outcome:** Keep full frames as the 80 MHz default for this workload. At 40 MHz, compact changes around 1–5% gain a little with row bounds; scattered changes and the tested 25% footprint favour full refresh. The 80 MHz scattered short-row path fails LCD-memory correctness even though the decoded-frame CRC is valid. No release or default firmware change.

## Fixture and controls
- 320×240 RGB565 LCD output. Underlying frozen Crystal Run image, indexed LZ4 storage, same immutable palette and fixed-seed footprints. Three frames per clip; exact 768 / 3,840 / 19,200 changed pixels after the first full transfer. Compact rectangles vs evenly dispersed sets; manifest pins each reference frame CRC. Same physical CYD and USB path. 16-row strips, two DMA buffers, region addressing, per-frame source verification enabled.
- 6 clips × 5 modes × 2 actual driver clock settings = 60 uncapped comparisons, with 36 gated/timed 20 FPS detail runs. Total 96 cases, 3,753 completions and 7,372,800 post-run LCD GRAM pixel samples. GRAM uses a separate 4 MHz read after DMA drain and confirms the last completed image, not all intermediate presents nor optical refresh. The 80 MHz value is from driver readback, not an electrical probe. No fatal transfer or log losses in the counted cases. Uncapped and instrumented timing are intentionally separate.
- App tag `4cc7172da822d165963fb932da46a51a62e503fa` (local experiment tag), app SHA-256 `0cae066b7c74ef27e9c28c3380d4eae57aa72150168cff55df2412e2a7fb552c`, ESP-IDF 5.5.3; archived firmware source, runner, exact fixture hashes and serial logs below. COM13 did not enter the downloader; no two-board replication claim.

## Uncapped results, transfers per second (not optical FPS)

| Footprint | 40 MHz full | 40 MHz best partial | 80 MHz full | 80 MHz best exact partial |
|---|---:|---:|---:|---:|
| Compact 1% | 15.62 | 16.82 bounds | 20.61 | 16.89 bounds |
| Dispersed 1% | 15.56 | 11.70 merged | 20.40 | 13.89 merged |
| Compact 5% | 15.62 | 16.50 bounds | 20.68 | 16.72 bounds |
| Dispersed 5% | 15.38 | 12.55 merged/tile | 20.12 | 15.57 merged/tile |
| Compact 25% | 16.04 | 15.39 merged | 21.26 | 16.60 merged |
| Dispersed 25% | 15.00 | 12.47 merged | 19.50 | 15.43 merged |

For 1% compact at 80 MHz, bounds averaged ~2,259 pixels per completion including the first full frame (vs 76,800 for full) yet planned for 27.28 ms median, versus ~0.029 ms in full. Same case verified in ~19.77 ms either way. For dispersed 1%, merged spent ~20.77 ms planning and transmitted 69,553 pixels/frame, so it paid both CPU and wire cost. This rules out “percent changed” as the lone threshold. Some larger dispersed merged/tile runs fall back to a full transfer after doing the comparison.

## Adverse result: repeated 80 MHz row-bound corruptions
The 1%, 5%, 25% scattered row-bound runs returned **58 / 70 / 55** wrong RGB565 samples out of 76,800 respectively, in both uncapped and paced tests. 40 MHz row-bound controls and 80 MHz scattered merged controls read exact. Additional 80 MHz single-buffer blocking trials reproduced the same counts, including 58 twice in an async/blocking/blocking/async sequence. This is not explained by DMA overlap alone. The remaining likely variables are short/unaligned geometry or panel/host timing; these records do **not** establish which. Keep this path on HOLD at 80 MHz; don't paper over it with source CRC or FPS claims. A useful next controlled test pads row rectangles to even pixel widths and rechecks the same fixtures, then separates clock and transaction effects; this was not changed in the compute-only variant.

## Artifacts
- [All results CSV](results.csv) and [raw reproducibility ZIP](dirty-region-evidence.zip), 126,224 bytes; archive SHA-256 `b82e20f9944dc1201b213a6abc03bd941e47a2e2b78f119a8d13bbfa6fe67d59`.
- [Blocking vs asynchronous follow-up](bounds-overlap-cases.ndjson) and [capture script](capture-bounds-overlap-ab.py).
- [Separate same-palette identical-row shortcut](candidate/dirty_regions.c) built but **not part of these results**. It uses byte equality only as a proof that a row is unchanged and retains canonical RGB comparison for all unequal bytes, including palette aliases; it does not change geometry, region thresholds, clocks or integrity policies. Candidate tag `a8f80596a5485f4f3ebf1b652a72d0510dd81c98`; 933,248-byte image SHA-256 `969a273e148bf9ebe578a23aa03f7ac4a9c7d4f61a98dc744c566c57d24e5aa5`. Separate physical A/B required before claiming a gain.
