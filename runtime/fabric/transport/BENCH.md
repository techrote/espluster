# Reversible bench witness — BT-P0-S3-RP-FD

**HOLD: written procedure only; requires owner-approved fixture, board manifest and bench scope before energizing or loading firmware.** No custom memory tile. Development-board NOR is ordinary; external PSRAM must not be accessed. Do not infer exact clone pin exposure from chip names.

## 1. Wiring review

| Signal | Pico / Pico 2 GPIO (physical header pin) | ESP32-S3 GPIO | Driver | Receiver-side bias |
|---|---|---|---|---|
| CS_n | GP17 (22) | 10 | RP | 10k local 3.3V |
| SCK | GP18 (24) | 12 | RP | 10k GND |
| MOSI | GP19 (25) | 11 | RP | 10k GND |
| MISO | GP16 (21) | 13 | S3 | 10k GND |
| REQ | GP20 (26) | 4 | RP | 10k GND |
| READY | GP21 (27) | 5 | S3 | 10k GND |
| STOP | GP22 (29) | 6 | RP | 10k GND |
| DONE | GP26 (31) | 7 | S3 | 10k GND |
| GND | GND (e.g. 23/28) | GND | common reference | dedicated short return wires |

No 5V logic. Verify pin numbers against actual board drawings and continuity; GPIO labels are not pad indices. RP pinout [Pico 2 datasheet](https://datasheets.raspberrypi.com/pico/pico-2-datasheet.pdf), S3 [GPIO reference](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/api-reference/peripherals/gpio.html), [SPI slave driver](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/api-reference/peripherals/spi_slave.html). Inspect both boards, actual flash/PSRAM configuration, exposed pins, USB/power paths and straps. Pins GP16/17/18/19 are SPI0 RX/CS/SCK/TX; CS driven as ordinary GPIO. S3 candidate SPI2 native pins 10/11/12/13; no GPIO0/3/45/46 or USB19/20 used. S3 GPIO4–7 must be free on that exact board. Never drive unknown board connections.

Start with short removable point-to-point harness, individual GND returns adjacent to SCK/data, source termination footprints (initial 22–47ohm only after scope assessment). CS pull high, REQ/STOP/READY/DONE low at receiver. Separate verified regulated board supplies, only common ground; never parallel 3V3 regulators, USB VBUS or feed unknown rail. Prove power sequencing, default states, leakage/backfeed and partial power-down isolation before connecting; if supplies can independently drop, use approved Ioff isolation or coordinated fixture, not bare push-pull signals to unpowered pins. No hot plug. With power off, disconnect harness for flashing/reset unless reviewed isolated fixture ensures safety. Do not use shared MISO; point-to-point only. Physical pin/net/voltage/isolator review and scope are mandatory. Stop on abnormal current, heat, out-of-rating voltage or unstable CS. Never intentionally create contention or disconnect live.

## 2. Handshake

Idle REQ=0, READY=0, CS=1, STOP=0, DONE=0. Slave queues a descriptor only after REQ=1 and CS high. READY=1 only from IDF post_setup callback after hardware loads registers. Master sees READY high, asserts CS, clocks exactly 1024 bytes, waits TX and RX DMA and SPI busy clear, CS high, REQ=0. Slave obtains matching returned descriptor, confirms exact actual length, waits REQ=0 and CS high, executes one frame, then READY=0. Master waits READY low before next REQ. READY remains high throughout transfer and return; it is not a momentary pulse, ACK or credit. Replies always next slot. Slave guard extends buffer to 1028 bytes to detect >1024 clocked bytes; short/overlong/non-byte-aligned are rejected. If driver times out, no reuse or forced release, terminal quarantine. RP deasserts CS, REQ low and STOP high; any residual SCK during timeout must occur with CS inactive; no further transactions. Slave DONE high and READY low on terminal. Physical reset safety still requires hardware isolation.

Master STOP is explicit terminal indication after client finish or S3 client DONE; S3 bank stops and verifies stats when STOP high with REQ low. S3 client sets DONE before dropping READY for final slot. Both terminal reports must agree. An endpoint may report failure independently. No success inferred from DONE alone.

## 3. Owner bench steps after approval

1. Verify exact firmware provenance and board support. Use CI artifacts for corresponding board only; standard Pico/Pico2 UF2 loading and S3 flash bundle are **not** custom flashless tile images. No automatic actions. Follow vendor programming tools for that exact devboard; confirm no unintended erase/OTP; independently approve flashing. Use separate serial consoles, preserve raw logs. Keep harness disconnected or safely isolated until both boards are powered and approved; no unapproved live connection.
2. On authorized fixture, verify passive bias/idle states and supply current before arming; confirm safe GPIO direction and clock. Both firmware apps wait for a manual ARM command; no automatic traffic. Use S3 console first, then RP within 30s, with exactly the same fresh pair of nonzero distinct epochs. Example `ARM A 1001 1002 1000000 1 0`. Use new monotonically increasing epochs after every reset/run, not the sample values repeatedly. Mode A RP client, mode B S3 client; hz, blocks, fault flag. Both devices require manual reset (safe power/isolated fixture) and new epochs to rearm. If the S3 console is not native USB Serial/JTAG, stop and make an approved board-specific console build; do not repurpose unknown pins.
3. First run mode A 1 block at 1MHz fault=0; capture REQ/READY/CS/SCK/MOSI/MISO/STOP/DONE, both rail voltages and currents, verify actual edges, length, setup/hold, no overshoot/undershoot against exact part ratings and READY transitions. Repeat mode B. Both logs must say PASS_CANDIDATE and match evaluator. A terminal report is not electrical qualification.
4. Repeat 1,16,64 blocks in both directions, 3 trials per admitted rate; fault=1 only after clean baseline, intentionally discard one valid ALLOC reply in software after DMA, verify exactly one replay and no leaked object. No physical fault injection until separate safe review. Increase rate to 2/5/10MHz only after waveform and data evidence; record actual generated clock, not requested. Record short harness length, actual GPIO profile, ambient, scope/probes/calibration. No stretch beyond 10MHz or shared/long wires. No claim of 40MHz.
5. If timeout or error, stop both, isolate/power down via reviewed fixture, inspect raw log and traces, never force reuse or resume with same epochs. Unresolved DMA stays owned; no deinit/rearm. Coordinated fresh reset. No warm-reset, unpowered target, or contention tests on a bare harness. Report FAIL/HOLD, not a waived retry.
6. For qualification progression require >=100MiB verified each direction and 30min simultaneous representative soak from later repeated-run harness (this first one-shot max 64 blocks = 61,440 bytes each direction), reset/rejoin and independent management and multi-client tests after approved isolated hardware. This small smoke workload is not full physical admission.

## 4. Evidence

Save full raw logs (one terminal report each), exact firmware source SHA and firmware SHA256, actual board revisions, fixture/wiring photos, scope native trace/hash, operator and measured rail/temperature/power. Metadata JSON:
~~~json
{"evidence_kind":"physical_operator_report","operator":"owner","rp_revision":"actual","s3_revision":"actual","fixture_revision":"actual","source_commit":"40 hex","rp_binary_sha256":"64 hex","s3_binary_sha256":"64 hex","scope_trace_sha256":"64 hex"}
~~~
Replace placeholders with actual values. Run `python3 runtime/fabric/transport/tools/check_logs.py rp.log s3.log metadata.json --out comparison.json`. The checker compares provenance fields, independent digest, epoch/role/clock, exact operations/slots, read/write/CRC counts, retries/replays, no leaks or rejected/short slots, latency and elapsed. It hashes raw logs; metadata hashes are operator supplied and must be checked against originals independently. No source from fake serial, no physical admission from checker. Record failure even if only one log exists. Raw scope and physical safety review always mandatory. Firmware model tests use synthetic timing, not measurements.

## 5. Open physical risks

S3 DMA slave transaction may require chip-specific setup/hold/CS handling at the guard length; exact 1024-byte witness necessary. Post_setup ISR GPIO function and USB console configuration depend on pinned IDF and board revision. RP SPI actual clock and DMA transfer completion must be checked by scope. 1ms RTOS scheduling and polling are conservative and may dominate goodput. No hard-real-time guarantee. No long soak, simultaneous multiple links, independent management/physical reset supervisor, QMI adapter, flashless boot or custom PCB authority. If physical board cannot satisfy exact pin map, revise profile rather than assume. Keep #4/#10, #5 HOLD.

The final RP build package must contain a nonempty UF2 with ELF/BIN and SHA256SUMS; this is a conventional development-board image, not evidence of compatibility with a custom tile. The native test emits real report-format JSON into the independent checker, but uses synthetic timestamps and no hardware. Never use its output as physical evidence.
