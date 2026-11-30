# Qualification and evidence plan

All gates are **proposed**. No physical results exist at initialization. Use PASS/FAIL/HOLD (HOLD when equipment or hardware unavailable), with evidence and exact board/firmware identities. Never infer physical pass from compile, simulation or a theoretical bandwidth calculation.

## 1. Staged gates

| Gate | Work | Exit condition |
|---|---|---|
| Q0 inventory | Board photos/revision, pins/straps, flash/PSRAM, power and thermal path, tools | Verified manifests and reviewed wiring; no unresolved short/backfeed |
| Q1 single board | Current-limited power, boot/flash/USB, idle/stress temperatures, DMA heap | Stable within exact rated limits, known regulator/thermal baseline |
| Q2 removable pair | Private SPI FD, dedicated READY, PRBS/CRC, modes/clock sweep | Stable bidirectional link, no errors in admitted configuration |
| Q3 shared bus | Master + two then four targets, per-target CS/READY, MISO isolation, reset injection | No contention, no unintended selection, recoverable fault/timeout |
| Q4 concurrent pairs | Four S3 workers + external coordinator, all local links and global traffic simultaneously | Independent valid data, bounded CPU/heap, no deadlocks, sustained correctness |
| Q5 management | OLED + independent bus, crash/stall and reset | Status remains live under SPI failure, accurate counters, safe recovery |
| Q6 thermal/RF | removable copper comb, supply comparisons, ambient/airflow, radio checks | sustained safe temperature, no electrical shorts, acceptable gateway performance |
| Q7 eight-worker brick | 4 pairs, coordinator, supervisor, long stress and real work | every prior gate repeated at intended configuration and practical benefit shown |
| Q8 scale-out | two bricks + CYD/PC over chosen transport | independent fault domains, repeatable job protocol and UI responsiveness |

Use two-board private test without separate master first, then separate coordinator for global+private. For four worker proof of simultaneous operation use five S3s total. Don't claim a four-worker result if four boards include the coordinator. At each gate inspect changed hardware; no extrapolation from 2 nodes to 8. Permanent epoxy and permanent cordwood rail assembly after Q6 for chosen geometry and owner decision; repeat Q3–Q7 after assembly.

## 2. Experimental matrix

Factor sweeps: choose safe baseline first, vary one factor at a time and repeat; then worst simultaneous combinations. Record exact realized clock (driver may quantize it).

- SPI global/local independent 5/10/20/40 MHz; 60 MHz only if exact hardware/driver allows and scope margins justify. Compare FD first; HD single/dual/quad later on supported controller. 64 B, 256 B, 1/4/16 KiB where supported; queue depths 1/2/4, DMA vs small FIFO, polling vs interrupt, simultaneous one-way and two-way payload.
- Shared vs private vs P1 leaders vs chain; 2/4/8 workers, external coordinator accounted. Nearest and farthest targets, both directions; alternate different TX data to expose contention. Inactive nodes reset and unpowered tests only with safe isolation. Scope clock/MISO/MOSI/CS/OE and READY.
- UART 1/2/3/5 Mbaud where supported; I2C 100/400 kHz, bus capacitance/rise; I2S 48/96/192 kHz and valid TDM slots subject to hardware; optional CAN/RS485/USB/wireless against same application payload.
- CPU underclocked vs stock max, compute-only vs communication-only vs concurrent workload; radio off vs gateway Wi-Fi/BLE/ESP-NOW active; memory internal vs supported PSRAM; cold/warm boot; different ambient/fan states.
- Thermal A/B: stock USB/verified 5 V, removable rear via pad+spine at 5 V, stock verified external 3V3, combined external 3V3+spine; then fan/remote sink. Hold workload/clock/ambient comparable. Record package, regulator, top/mid/bottom board and spine. Compare RF baseline before and after with orientation and channel controlled. Use an externally located gateway if stacked antenna performance poor.
- Real jobs: integer checksum/vector, FP DSP/FFT or filter, tiled cellular boundary exchange, sample-block pipeline, CYD offload. Verify identical output against scalar/single-node reference (defined numeric tolerances for FP). Do not use aggregate MHz as speedup.

## 3. Measurement and provisional acceptance targets

These are initial engineering goals, adjustable only via recorded evidence; lower measured maximums are acceptable as explicitly downgraded configurations, not renamed PASS for original target. Suggested baseline for private link 20 MHz and global 10 MHz, stretch 40/20 MHz. At 4 KiB slots aim for >=70% of raw one-way ceiling in sustained bulk direction after protocol overhead (not mandatory at small blocks); report actual goodput both ways and worst-node fairness. Report payload bytes accepted once, excluding retries, idle, headers, padding. Report median, p95, p99 and max request/response latency and service jitter, not just means. For CPU target initially <=15% of one core equivalent per active link at bulk throughput, measured net against idle; if missed, quantify bottleneck and effect on useful computation. This is a design goal, not an asserted ESP32 result. For DSP set an explicit sample-block deadline (e.g. 128 samples / 48 kHz = 2.667 ms) and measure end-to-end buffering, underruns and worst case; no guaranteed hard-real-time claim.

Correctness gates:
- For each candidate admitted clock/geometry, transfer at least 100 MiB verified payload per direction and run a 30-minute simultaneous soak at representative load; no unexplained CRC mismatch, sequence corruption, contention, crash, deadlock, watchdog or brownout. Then longer 2 h+ thermal/workload soak for standard brick, only within rated temperature limits. Report bytes/time/errors and environmental variation; zero observed errors is not a zero BER guarantee. At zero errors in N observed bits a rough 95% upper bound is 3/N assuming independent error events; correlated errors violate that model.
- Bound all queues; DMA pool returns to baseline after drain and reset; no monotonic heap loss. Record min free heap and largest free DMA-capable block, per-core task stats and task stack high-water marks. No silent discarded data.
- 100 cold/warm boot/rejoin cycles proposed; record reset cause and time to READY. Inject dropped frames, CRC errors, stale session, delayed READY, credit zero, malformed lengths, stuck target, coordinator restart, private worker failure and management stall. Deliberately induced errors should be detected and counted, not conflated with unexplained faults. Never force conflicting push-pull outputs or unsafe electrical states to prove recovery. Test isolated unpowered target only with verified partial-power isolation.
- Scope electrical limits per actual board component ratings. Use conservative rate if no scope; mark signal-margin gate HOLD, not PASS. Verify no VBUS backfeed, rail sag, reverse feed or short through thermal assembly; voltage/current/temperature remain within rated limits with documented margin. Stop on abnormal heating or smoke. Do not rely on underclocking as substitute for power protection.
- Thermal steady state: target stable slope (e.g. <1 °C change over final 5 min after adequate soak) and temperatures below device/regulator limits with chosen margin; record ambient and hottest node. RF gateway compare fixed distance, orientations, channel and tx settings; proposed target <3 dB median RSSI degradation and <10% goodput reduction relative to bare reference, plus packet-loss/tail results. Treat as provisional, not official RF clearance rule.
- Management remains responsive during compute plane fault (initial target status refresh <=2 s and fault detection <=3 heartbeat periods); manual reset must not trigger repeated brownout/reset storm. Management bus stuck-low is a separate failure; define safe fallback and report it.
- Useful computation: compare 1/2/4/8-worker elapsed times, throughput, energy/job, p99 and coordinator usage for exactly matched input/output. Prefer meaningful workload speedup and lower energy or deadline satisfaction over maximum raw bandwidth. Explicitly report regressions and crossovers.

## 4. Instrumentation and report schema

Use monotonically timed host and device clocks; timestamp round-trip on same clock, do not subtract unsynchronized remote clocks. If reporting one-way latency, document clock sync calibration/error. Prefer cycle counters or RTOS per-task run stats for CPU, with measurement overhead test. Capture analyzer traces at minimum representative and limiting configurations. If tools absent, mark unavailable and preserve firmware counters. Independent host checks PRBS pattern/CRC/sequence; compare sender and receiver bytes. Power measured at supply and optionally each branch, integrating V*I over test interval. Report temperature sensor method/calibration and ambient. Repeat at least three trials for key performance claims, retain raw observations including failures.

Each run record (JSON/CSV schema to implement):
```text
run_id, utc_start, operator, git_commit, build_hash, idf_version
board_manifest_ids, topology_id, coordinator_id, worker_count, pair_count
pin_map_rev, power_supply, rail_voltage, protection, isolation_rev
spacing_mm, wiring_lengths_mm, thermal_rev, ambient_c, fan_state, radio_mode
transport, clock_requested_hz, clock_actual_hz, mode, dma, slot_bytes, queue_depth
workload_id, seed, duration_s, offered_payload_bytes, accepted_unique_bytes_tx/rx
transactions, retries, crc_errors, timeouts, sequence_errors, resets, drops
throughput_tx/rx, latency_quantiles, cpu_per_core, min_heap, max_dma_block
current_avg/peak, energy_j, temperatures, rf_metrics, output_hash
fault_injection, expected_outcome, actual_outcome, verdict, notes, artifact_paths
```
Use null/not measured where absent. Store raw logs, wiring photos, build/config manifests and script versions; include failure records. A reproducible report must identify source tree and firmware binary hash, exact configuration, test procedure, and physical witness. Do not commit personal network credentials or unnecessarily large raw traces; archive separately with hashes/links. Publish summary tables with measured vs derived vs target clearly labelled.

## 5. Owner acceptance checklist

- [ ] Confirm exact S3 variant, pins, antenna and regulator; approve power/isolation diagram before energizing.
- [ ] Two-board private FD link tested with reversible wiring.
- [ ] Two-target protected global bus and reset test completed.
- [ ] Four-worker global+private concurrent DMA and useful job test completed.
- [ ] Supervisor remains useful when SPI fails.
- [ ] Copper and RF A/B pass; temperature and rail limits documented.
- [ ] Eight-worker brick tested, failure domains and repair access demonstrated.
- [ ] CYD/PC interaction evaluated separately; wireless baseline preserved.
- [ ] Final evidence and remaining HOLDs reviewed; owner approves permanent build.

See [roadmap](ROADMAP.md).
