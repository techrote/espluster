# COM18: 40/80/120 MHz quad-PSRAM characterisation

**Outcome:** This DevRig ESP32-S3 with 2 MiB quad PSRAM passed a matched memory-clock experiment. Register readback showed 40 MHz flash in all three PSRAM configurations and the requested 40/80/120 MHz via the MSPI setup. No external clock measurement. No production clock change or universal board qualification.

| 1,920 KiB rotating pattern at each clock, 90 seconds | Passes | GB verified | Writes MB/s | Read + verify MB/s | Data errors |
| --- | ---: | ---: | ---: | ---: | ---: |
| 40 MHz | 230 | 0.452 | 7.84 | 14.14 | 0 |
| 80 MHz | 406 | 0.798 | 14.59 | 22.92 | 0 |
| 120 MHz | 527 | 1.036 | 21.37 | 25.19 | 0 |

At 120 MHz the subsequent soak covered 3 × 200.087 seconds of active writes, cache invalidation and exact reads (3,510 × 1,920 KiB, 6,900,940,800 bytes checked, zero observed mismatches or resets). Host verification gaps between segments were 4.424 and 4.203 seconds, so this was not a continuous single-run soak. 24 ESP32-S3 die temperature samples: 37.5°C start, mostly 41.5°C under load, 42.5°C maximum. No PSRAM package or optical measurement. COM18 was left idle on the 120 MHz test firmware.

Matched 256 KiB matrix, 40→80→120 MHz: copy 5.214→9.691→14.113 MB/s; memset 8.258→15.327→22.531; random byte read 0.529→0.978→1.411; sequential byte read 13.767→17.692→19.004. Gains depend on access pattern; not an FPS or equivalent throughput claim. Checked original donor matrix expectations independently across 5,070 records. Internal-only control was not a flash-clock match and must be labeled separately. Runs on local ESP-IDF 5.5.3, original donor configuration came from 5.5.1. Exact monitor/benchmark sources, clock registers, temperature timestamps, negative evidence and host recheck included in the archive.

[Exact checked evidence ZIP](ESPluster-S3-COM18-quad-psram-evidence.zip), 262,721 bytes, Git blob `2e1b2ab1c6a1bd2a8aca043578917daa557811ec`, SHA-256 `35ce696cc5b62bb79e2fbbad3f2e5180fbdc8aa760e08d4a89f5c7269bf2e5d1`. Ambient sweep, cold power-cycle qualification, octal memory, and other boards remain untested by this campaign. Treat 120 MHz as an experimental setting for this board.
