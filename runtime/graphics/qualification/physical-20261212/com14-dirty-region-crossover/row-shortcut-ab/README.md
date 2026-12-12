# Same-palette identical-row shortcut: measured COM14 A/B

**Result:** An exact optimization makes compact updates useful again, but is not a blanket replacement for full-frame transfers. On the same board and matched fixture/timing settings, compact 1% row bounds at 80 MHz measured **22.22 completed transfers/s** vs **16.89** before (+31.6%) and **20.60** full-frame (+7.9% vs that control). LCD memory readback was exact. Median planning fell **27.282→12.795 ms**, at the same ~19.77 ms source verification cost. Full-frame controls were unchanged within quantization.

| Clock / footprint | Full-frame control | Best partial before | Best partial with shortcut |
| --- | ---: | ---: | ---: |
| 40 MHz / compact 1% | 15.62 | 16.82 | 22.14 bounds |
| 40 MHz / compact 5% | 15.62 | 16.50 | 20.92 merged |
| 40 MHz / compact 25% | 16.03 | 15.39 | 17.97 merged |
| 80 MHz / compact 1% | 20.60 | 16.89 | 22.22 bounds |
| 80 MHz / compact 5% | 20.67 | 16.72 | 21.40 merged |
| 80 MHz / compact 25% | 21.26 | 16.60 | 19.62 merged |

All six dispersed settings still favour full-frame. The added memcmp is cheap on equal rows and sub-tiles but can add overhead to scattered row bounds. The 80 MHz scattered row-bound mismatches **were not fixed**, reproducing 58/70/55 in both uncapped and instrumented cases. Keep that path on HOLD. Only consider compact partial where the producer or fast prefilter gives good footprint evidence; fall back before expensive scanning on broad changes. No loss of verification, new rule for another display, or optical FPS inference.

60 cases and 2,546 transfers; one final LCD memory witness per case. Scope: same COM14, same 16 rows/two buffers/async/no raw UART logging for uncapped cases, same current palette pointer explicit precondition. Equal bytes shortcut only equal-colour proof; all unequal bytes still compare RGB565, so aliases are not falsely labeled. No change to address windows, cache policy or geometry. `a8f80596a5485f4f3ebf1b652a72d0510dd81c98` is a local tagged artifact, not a Git revision; build SHA256 `969a273e148bf9ebe578a23aa03f7ac4a9c7d4f61a98dc744c566c57d24e5aa5`. The 92,280-byte [evidence archive](evidence.zip), SHA256 `8c2d9f6c1ffcb6e6b902ff40522c01f9681b2ee6f329a7e4726664eb66ae599a`, contains exact sources, paired raw logs and [paired summary](comparison.csv). Baseline is [the preceding matrix](../README.md); alignment is investigated separately.
