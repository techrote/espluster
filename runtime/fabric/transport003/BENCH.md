# TRANSPORT-003 — sustained bench evaluator handover

**Draft/HOLD. No physical admission.** Read the complete [002 fixture and electrical procedure](../transport/BENCH.md) before any wiring, programming or power. Same eight-signal, 3.3 V point-to-point candidate pin map; no shared 3.3 V rails, no hot-plug or unpowered push-pull connection. No custom MT-A0/MT-B0, QMI/PSRAM, OTP, DevBase integration, radio or automatic flashing. Conventional Pico2/Pico boot NOR and ordinary ESP32-S3 flash only. SRAM workload, not flashless boot. Verify actual board revisions, S3 native USB Serial/JTAG, pinout, board power paths, external bias, signal isolation and independent physical inhibit before arming. Start at 1 MHz, both logical roles; no rate is admitted merely because it appears in a plan.

## Windows setup

Use Python 3.11+ on Windows 11, one common persistent epoch ledger for this bench, and extracted exact-head firmware packages. Do not run these images on custom boards. Manually program only after explicit owner authorization; follow vendor-approved programming for actual devboards, with the harness disconnected or safely isolated. No controller command flashes or resets a device.

From this directory in PowerShell:
~~~powershell
py -3 -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r tools\requirements.txt
.\.venv\Scripts\python.exe tools\benchctl.py ports
.\.venv\Scripts\python.exe tools\benchctl.py plan smoke --modes AB --rates 1000000 --max-seconds 60 --out smoke.json
~~~
`ports` reads USB/COM metadata without opening devices. Match physical boards and select explicit ports. Opening serial can itself affect DTR/RTS on some drivers/boards despite the controller requesting both inactive; verify this first. No probing every port. The firmware must be in WAIT_ARM, not a prior terminal state. After reviewing the physical fixture, make a local copy of `fixture-review.example.json` and fill actual revisions, operator, approved rate(s), and truthful review fields. Template intentionally refuses arming.

One example **after fixture approval and manual programming**, replace paths/COM ports and epoch floor with actual values (the floor must exceed all previously used epochs, including 002):
~~~powershell
.\.venv\Scripts\python.exe tools\benchctl.py run --plan smoke.json --case smoke-A-1000000-960-0 --rp COM7 --s3 COM8 --rp-board pico2 --rp-package C:\espluster\rp003 --s3-package C:\espluster\s3003 --fixture fixture-reviewed.json --ledger C:\espluster\epochs.json --epoch-floor 1002 --out runs\smoke-a-1 --arm
~~~
The epoch pair is reserved atomically before opening either port. Never delete/reset the ledger to rerun. A failure consumes its reservation. A stale lock requires manual investigation; do not break a live lock. Both endpoints are challenged with fresh token, exact firmware source/board checked, S3 arms first and acknowledges exact case, then RP arms. USB IDs alone do not prove binary identity; package hashes do not prove loaded flash contents. Review actual loading provenance separately. Console challenges are accidental mixup protection, not authentication. A new source identity/token is required for each run. Firmware accepts a single armed session per boot; manually isolate and reset both boards with an approved procedure before the next case. A new COM number requires deliberate selection; no automatic reconnect.

## Plans and sustained runs

~~~powershell
.\.venv\Scripts\python.exe tools\benchctl.py plan sweep --modes AB --rates 1000000 2000000 5000000 10000000 --out sweep.json
.\.venv\Scripts\python.exe tools\benchctl.py plan sustained --modes B --rates 1000000 --max-seconds 7200 --out sustained.json
.\.venv\Scripts\python.exe tools\benchctl.py plan soak --modes B --rates 10000000 --max-seconds 7200 --out soak.json
~~~
Plans are inert; each case requires fresh epochs, explicit arm, and approved rate. No automatic reset/flash or unattended multi-case sweep. Sweep across 64/256/512/960-byte operations; fixed 1024-byte physical slot unchanged, so small operations expose efficiency cost. Smoke includes clean and deliberate post-DMA loss of one ALLOC reply; execute fault case only after clean baseline. Sustained uses 64 x 960 bytes per cycle, 1707 cycles for >=100 MiB written and >=100 MiB read in one session, 450650 slots clean, 450653 with one software replay. No external memory. Every cycle allocates/fills by write, independently verifies read and first block CRC, frees, checks zero live objects and repeats. Each block tagged with 32-bit cycle and block index. No accumulation of backing allocations or latency samples. Soak plan selects enough cycles to guarantee >=1800s **ideal raw wire lower bound** at requested clock plus 100MiB each direction, up to 1GiB each direction; actual runtime is longer and deadlines may refuse/fail. Choose a generous bounded timeout after measuring a short case; max six hours, no infinite run. 1MHz clean sustained ideal wire time ~3692 seconds excluding all waits and processing. This is not a runtime estimate or physical result. Scope and supply/current/thermal measurements across the run required. No unattended operation on unqualified fixture.

## Capture and verify

Both raw byte logs, timestamped events, commands, identity records, exact package fingerprints, firmware SHA/tree, reserved epochs, case, terminal results and raw SHA256 are stored in a new exclusive run directory. Terminal state CAPTURED_NEEDS_SCOPE_REVIEW is not PASS. Use original scope capture with separately recorded probes, calibration, rails/currents, temperature, and actual board/fixture details:
~~~powershell
.\.venv\Scripts\python.exe tools\benchctl.py verify runs\smoke-a-1 --scope captures\smoke-a-1.sal
.\.venv\Scripts\python.exe tools\benchctl.py summary runs\smoke-a-1 runs\smoke-b-1 --out summary.json
~~~
Verify rechecks package content and raw log hashes; independently reconstructs every block digest using Python CRC32; checks case, source/role/token/epochs, exact counts, elapsed/wire bounds, leaks/rejections, replay, latency histogram, and CPU metric validity. Scope file hash is evidence linkage, not automatic analysis of electrical traces. Comparison verdict REPORTS_MATCH_NOT_PHYSICAL_ADMISSION only. Summary rechecks raw records and original scope hash; no duplicate run or reused epochs. Candidate goodput is unique write+read bytes divided by client-reported elapsed; no physical goodput asserted until bench validation. Service/wait/wire elapsed categories not processor utilisation. ESP32-S3 single-core FreeRTOS 64-bit idle-runtime counter with ESP timer produces non-idle permille over its reporting window (includes scheduler/ISR effects, not exact instruction utilisation); RP busy-poll CPU utilisation deliberately null. RP service and handshake elapsed separately reported. Histogram quantiles are bucket upper bounds clipped to max, not exact percentiles. Thermal and energy remain null in software; record independent physical measurements. Scope, reset safety, sustained reliability, and acceptance are separate gates.

## Abort and recovery

Ctrl-C, disconnect, mismatched identity/ack, deadline, malformed report or device failure retains raw evidence and marks failure. If RP arm was attempted, controller sends one best-effort ABORT3 token; RP checks at slot boundaries, deasserts CS/REQ and asserts STOP. No guarantee if CPU/driver wedges or serial disappears. **Independent electrical inhibit/isolation is mandatory.** S3-only arm waits bounded 30s for first REQ. No rearm/reuse of unresolved DMA, no auto power cycle, no live disconnect. Record failure, isolate via reviewed fixture, inspect traces, reset together safely and use new epochs. Do not induce shorts, backfeed or contention. 003 does not add persistent device-side supervisor, hardware fault injection, concurrent links, HD/quad, QMI or custom PCB admission. The controller is a qualification instrument, not an autonomous hardware operator.
