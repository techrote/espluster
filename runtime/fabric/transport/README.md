# RP2350-FABRIC-TRANSPORT-002 / BT-P0

Issue [#12](https://github.com/techrote/espluster/issues/12), software predecessor [PR #11](https://github.com/techrote/espluster/pull/11) at 2b88d825095cfbdbdaac2a88e7adea54d5a7ccda. **Draft/HOLD, no physical witness or authorization to flash, connect, power or manufacture.** Conventional Pico 2/Pico + S3 development boards only, data in internal SRAM. Not the unqualified custom MT-A0/MT-B0, no QMI/PSRAM/OTP, no DevBase schematic import. Branch is stacked on #11, not main. No automatic flashing.

## Implementation

- `src/bench.c`: same shared ESPL v0 bank/client library and master/slave slot state machines, independent logical roles; 64KiB internal arena, HELLO/CAPS, ALLOC, 1–64 writes/reads of 960B, independent byte pattern and CRC, FREE/STATUS, one optional deliberate post-receive reply loss to prove exact ALLOC replay.
- `pico/main.c`: real hardware SPI0 master mode0/8-bit/MSB-first, two DREQ-paced DMA channels, manual CS, check ownership, transfer counts and error/busy state, realized clock, bounded deadlines. Pico SDK 2.2.0 commit a1438dff1d38bd9c65dbd693f0e5db4b9ae91779.
- `esp32s3/main/main.c`: actual IDF SPI2 slave with internal DMA_ATTR buffers, one queued descriptor, post_setup callback signals READY only once armed, returned descriptor and exact 8192-bit transfer-length validation. Descriptor 1028 bytes with guard to detect excess clocks (driver may clamp lengths at configured maximum); only 1024 bytes of protocol. IDF v5.4.2 exact commit f5c3654a1c2d2a01f7f67def7a0dc48e691f63c0; single core, USB Serial/JTAG console; no SPI until manual ARM. S3 native USB connection must be verified.
- `tests/test_bench.c`: both role directions, full-slot exchanges, one loss/replay, short-frame quarantine and timeout; host simulation not physical. `tools/check_logs.py`: paired log/digest/slot/count/latency evaluator with metadata and raw hashes; synthetic negative fixtures; reports never imply admission.
- `fixture.json`: exact proposed GPIO map, limits and explicit HOLD. See [BENCH.md](BENCH.md) before any physical work.

Mode A = RP client, S3 bank (transport diagnostic). Mode B = S3 client, RP bank (intended memory-tile logical direction). RP is physical clock master in both. The client side request/poll pump and bank-side next-slot reply behavior do not depend on physical SPI role. No physical multislave bus, HD quad, PIO, dual-link, AUX switch, independent management or persistent epoch authority implemented.

## Build/test

~~~sh
cmake -S runtime/fabric/transport -B build-transport -DCMAKE_BUILD_TYPE=Debug
cmake --build build-transport --config Debug
ctest --test-dir build-transport -C Debug --output-on-failure -V
python3 runtime/fabric/transport/tests/test_logs.py -v
~~~

CI compiles Pico2/RP2040 and S3 targets, produces conventional development-board firmware artifacts and hashes; no target execution claimed. Pico uses onboard boot NOR, workload in internal SRAM (not a flashless MT image). IDF S3 application uses internal RAM, standard bootloader and flash partition. Do not flash a clone without verifying exact flash/USB/pin variant and obtaining owner authorization. Manual ARM required each endpoint; strict parser refuses unknown mode/epochs/rate/count/fault. New nonrepeating epoch pair required after every reset; owner keeps epoch ledger, no persistent supervisor yet. Every failure quarantines; no automatic reconnect or retry after unresolved physical descriptor ownership.

## Limits

REQ/READY four-phase and STOP/DONE are bench-specific electrical contract. Timing targets (1/2/5/10MHz) are candidates, start 1MHz after physical review. One full slot at a time, one link and one client, all software and DMA state serialized. Fixed slot payload efficiency upper bound 960/2048=46.875% for a two-slot successful bulk request, excludes every extra handshake, descriptor latency, retransmission, guard, software and contention. Report actual unique read+write / client elapsed, actual SPI clock and master wire time separately. Timing from device reports is unverified until independent capture. No performance or physical safety claims based on compile or simulation. No unsafe reset/hotplug demonstrations. Physical gates remain HOLD including #4/#10, #5.

The packaged conventional RP board images use picotool 2.2.0 pinned at a7eb3988f0645239185fadb4e25d8279478c2dbb for UF2 conversion; require actual generated UF2, ELF and BIN with hashes. The native report serializer is independently checked end-to-end on both roles and fault settings. Fixture GPIO mapping is checked against both actual firmware source files. No electrical or physical PASS implied.
