# RP2350-FABRIC-TRANSPORT-003

Issue [#14](https://github.com/techrote/espluster/issues/14), stacked on TRANSPORT-002 [#13](https://github.com/techrote/espluster/pull/13), base 24ca6db6ea819c44970bcc06f26d4961a2c613f6. **Draft/HOLD — conventional development-board software candidate only.** 002 preserved for comparison. Same ESPL v0 runtime and same RP SPI0/S3 SPI2 DMA ownership contract; no hardware files changed. Version-3 bench console and evidence schema are intentionally distinct; do not mix 002 and 003 firmware. Pinned Pico SDK 2.2.0, picotool 2.2.0, ESP-IDF 5.4.2 as predecessor.

- Continuous one-session workload using fixed 64KiB SRAM backing, configurable 64/256/512/960-byte blocks and 1/2/5/10MHz candidate clocks, up to 1GiB each direction, 65536 cycles, six-hour deadline. Exact CRC and every read byte verified, cycle/block tags, no allocation leak, one optional deliberate reply-loss replay. 64-bin streaming latency histogram, mean and maximum, explicit counter sizes.
- Same actual DMA hardware driver design as 002 with explicit versioned identity challenge, matched arm acknowledgements, one-shot fresh epoch pair, cooperative RP abort, measured service/wait/wire times, S3 idle-counter telemetry. RP CPU utilisation not fabricated; no independent energy/thermal measurement.
- Python 3.11+ Windows-compatible CLI: COM metadata, inert plans, package hash/source verification, durable epoch ledger, explicit safe fixture gate, coordinated one-run arm, two-sided raw logs, independent report/digest checker, scope provenance and summary. No automatic reset, flash, reconnect or unapproved rate.
- See [BENCH.md](BENCH.md), [fixture manifest](fixture.json), [fixture review template](fixture-review.example.json). The prior [physical procedure](../transport/BENCH.md) is mandatory. No switched-domain or DevBase admission.

Host build:
~~~sh
cmake -S runtime/fabric/transport003 -B build003 -DCMAKE_BUILD_TYPE=Release
cmake --build build003 --config Release
ctest --test-dir build003 -C Release --output-on-failure -V
python3 runtime/fabric/transport003/tests/test_report3.py build003/transport003_tests --sustained
~~~
On Windows multi-config binary is build003/Release/transport003_tests.exe. Synthetic host evidence is explicitly not physical. CI builds conventional Pico2/Pico and S3 binaries and controller bundle. Physical test, 100MiB/30min actual soak, real goodput, scope, power and reset/rejoin are HOLD pending owner witness. No production merge.
