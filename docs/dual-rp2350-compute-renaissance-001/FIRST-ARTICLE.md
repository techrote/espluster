# First-article campaign — dual RP2350 compute machine

**Draft/HOLD. Every physical stage starts NOT_RUN.** No board, PSRAM, S3 link, power rail, signal integrity, thermal behavior or hardware performance was tested in the cloud mission. This campaign defines later work; build success and host-model results are not admission to power or clock a fixture.

The useful starting machine is two independent resident-state services. Each RP owns its bank, two provisioned client identities and its compute queue. The peer link is a separately qualified experiment. Establish integrity and fault containment before comparing speed.

## Contents

| Section | Purpose |
|---|---|
| Evidence and images | Freeze the actual binaries, source revision, fixture and epoch authority. |
| P0 — Power, reset, isolation and SWD | Establish actual population, safe voltage domains and deterministic idle levels. |
| P1 — Each RP independently | Prove independent identity, reset and refusal of arm in the safe build. |
| P2 — Each PSRAM independently | Verify a bounded prefix at separately admitted requested clock settings. |
| P3 — Peer link | Check both directions, exact payload clocks, release ACK and timeout quarantine. |
| P4 — One S3 client | Establish one complete worker handshake and resident-CRC transaction chain. |
| P5 — Bounded sustained transport | Run a finite longer integrity exposure with a plan fixed before starting. |
| P6 — Representative resident workload | Exercise persistent FIR history against a separate integer oracle. |
| P7 — Concurrent dual RP operation | Verify both banks and isolate one tile's failure from the other. |
| Capture records and gates | Preserve raw observations and validate hashes, identities and counter deltas. |

## Evidence and images

Use the exact corrected [editable hardware](../../hardware/rp2350/dual-cordwood/kicad/README.md), [population matrix](../../hardware/rp2350/dual-cordwood/population-matrix.csv), [engineering BOM](../../hardware/rp2350/dual-cordwood/bom-engineering.csv) and [fabrication notes](../../hardware/rp2350/dual-cordwood/FABRICATION-NOTES.md). A label saying A-MEM does not establish that inherited switched MT-A0 circuitry has been removed. The native netlist, fitted population and fixture must agree.

Three RP image families serve different tests:

| Image family | Artifact and use | Startup and explicit control |
|---|---|---|
| QMI diagnostic | `espl_qmi.elf`, safe and experimental variants; PSRAM alone | SRAM/SWD, no flash installation; `qmi_mailbox`; safe variant refuses arm/probe/verify. |
| Transport diagnostic | `espl_compute_transport_probe.elf`; one selected worker or peer role | SRAM/SWD; `cm_transport_mailbox`; no transfer before explicit ARM and TRANSFER. |
| Integrated machine | `espl_compute_machine.elf`, safe and experimental variants; bank plus eight static kernels and two worker ports | SRAM/SWD; `cm_machine_mailbox`; default safe build rejects both SRAM and PSRAM arm. |
| S3 counterpart | `espl_compute_s3_client.bin`; logical client, physical SPI2 slave | No fabric drive before matched IDENTC/ARMC; default CRC mode with build-time count 1–512, or a fixed eight-job resident-FIR mode. |

Preserve the ELF, binary, map, resource report, stack-usage files, build options, full application commit, pinned SDK revision and SHA-256 of every loaded/flashed component. Record the actual loader command and selected device. QMI's mailbox has no runtime source string: its provenance is the retained ELF hash and load record. Machine and transport mailboxes expose their compiled source string; S3 reports it in its console identity/result. Neither a source string nor an operator token authenticates a physical device.

The RP targets use pinned Pico SDK `a1438dff1d38bd9c65dbd693f0e5db4b9ae91779`; the S3 counterpart uses ESP-IDF 5.4.2. A conventional Pico 2 with fitted flash on CS0 is not the custom A-MEM fixture. ROM activity before the SRAM ELF runs is outside the application's safe-idle guarantee.

Choose fresh nonzero epochs through a durable external authority. Tile 0 is bank 101 with clients 1/2; tile 1 is bank 102 with clients 3/4. A reset or terminal quarantine requires a new epoch session and discarding old handles. Record each identity's increase separately; different identities need not use numerically different values.

All `actual_hz`, `port_actual_hz` and `nominal_hz` software fields are **arithmetic divider estimates**. Record scope- or analyzer-derived clocks separately with instrument/timebase provenance. They are not measured clocks merely because a variable contains “actual”.

## P0 — Power, reset, isolation and SWD

Before connecting compute traffic, record tile serials, PCB/source revision, exact part markings, population option, rail policy and fixture wiring. Obtain acceptance limits from the approved component/rail policy and retain their source. This document supplies no substitute electrical limits.

Measure every required rail at the intended observation points, including the continuous native QSPI_IOVDD/PSRAM 1.8 V domain of the admitted direct A-MEM population and the Bank0 worker/peer I/O domain. Record expected minimum/maximum, measured value, instrument, current limit, reset state and power sequence. Verify reset/isolation and independent SWD access with the other tile held in its admitted reset state. Include observations during reset release, before application startup and after safe-idle startup.

**Worker connector pin 9 is directly board V3V3. For a self-powered USB S3, leave its regulator-output/power wire disconnected from pin 9.** Use pin 9 only as the board reference/measurement connection in that fixture, use a common ground, and admit both I/O domains before arm. Do not join two regulator outputs. The passive idle bias does not provide power-off isolation or prove absence of backfeeding.

The intended idle bias is four 47 kΩ worker CS pullups to the admitted worker 3V3 reference, sixteen 47 kΩ pulldowns for worker REQ/READY/STOP/DONE, and two peer CLK/READY pulldowns: 22 resistors. Verify the exact source revision and actual population. These values and their electrical margins remain physical qualification items.

| Signal group | Required idle observation | Reason |
|---|---|---|
| Worker CS | High | No selected slave during arm. |
| Worker REQ, READY, DONE | Low | No pending request, DMA-ready assertion or previous terminal result. |
| Worker STOP | Low | Normal pre-arm state; explicit software arm is still required. |
| Peer CLK, READY | Low | T1 starts with a low clock; T0 waits for a prepared T1. |

A STOP pullup would make the S3's deliberate-arm idle check refuse before the RP drives STOP. The pulldown supports the S3-first sequence. Neither polarity is an emergency power inhibit.

**Pass evidence:** approved population/rail record, measured values within recorded limits, reset/SWD identity and scope traces of startup/idle. Any ambiguous power-domain connection, unintended bus drive or unavailable independent reset leaves P0 HOLD. Do not infer safe rails from firmware register values.

## P1 — Each RP independently

Run each tile's safe integrated-machine ELF through the qualified SWD fixture. Confirm `cm_machine_mailbox.magic=0x434d4d31`, version 1, experimental 0 and idle state 0. Capture its full source string and image/load record. Keep the other tile in its admitted reset state, then reverse the roles.

Try an explicit SRAM arm command in the safe build after recording its arguments. It must remain unarmed: result indicates refusal, bank capacity remains zero and transport counters do not advance. Observe worker and QMI pads independently; the refusal is not a pad-voltage measurement.

The machine commands are STATUS 1, ARM_SRAM 2, ARM_PSRAM 3 and STOP 4. Write parameters and command before the next `command_sequence`; sequence starts at 1 and advances by exactly one. Its arm key is `0x434d4131`. The experimental build also starts idle and requires this deliberate operation.

Read machine and QMI snapshots by reading begin, fields and end and requiring equal **even** sequence values. Retry a torn snapshot. Never combine counter halves from different accepted snapshots. The transport diagnostic has no equivalent snapshot seqlock: inspect it after an acknowledged, completed, quiescent transfer and take two identical reads.

**Pass evidence:** both identities and load records, independent reset behavior, coherent safe snapshots and the observed arm refusal. A build of the safe variant alone is insufficient.

## P2 — Each PSRAM independently

Use the [QMI target instructions](../../runtime/compute/targets/rp2350-qmi/README.md) and its actual `mailbox.h`. Admit the exact direct A-MEM topology and part voltage variant first. The EID density/KGD check does not establish part voltage, authenticity or lot quality.

For each tile, begin with the safe QMI ELF and observe idle. Then use a separately authorized experimental session:

1. Request 5,000,000 Hz, a 4,096-byte destructive prefix and a recorded seed.
2. Set arm key `0x41524d31`, population key `0x414d454d`, command 2, then sequence 1 last. Expect successful software ARMED state 1.
3. Set command 3 and next sequence. Probe/reset/ID should reach IDENTIFIED state 2. Retain all eight EID bytes; byte 1 is checked against 0x5d and byte 2 bits 7:5 against density code 2.
4. Set command 4 and next sequence. Verify should reach READY state 3, result 0 and the exact requested verified prefix. Retain the two-pattern read/write exposure, scattered rechecks, first bad address, expected/observed values, errors, timeouts and abort counts.
5. Capture independent rail, CLK and CS evidence. STOP is command 5; stop/fault is terminal for that guard session.

Use separate explicit operator admissions for requested mapped-clock steps **5, 10, 15, 20 and 25 MHz**, in that order. There is no automatic frequency ramp. Start each new clock profile with a fresh controlled session. A failed integrity/timing observation stops progression; record it and investigate before a new admission. Passing 5 MHz is sufficient to begin a capacity-limited later experiment; higher steps remain NOT_RUN until actually performed.

A 4 KiB pass admits only that prefix to software. Increase the destructive prefix deliberately—4 KiB, 64 KiB, 1 MiB and finally 8 MiB are useful checkpoints—before exposing corresponding capacity. A later 16 KiB prefix is sufficient for the specific FIR fixture below; an 8 MiB claim requires the 8 MiB test.

The mapped request does not set every transaction's clock. Direct reset/ID uses its separately bounded nominal divisor, up to 25 MHz. Capture both transaction types. Do not halt or single-step during direct-mode reset/ID: software controls CS assertion. A software timeout cannot preempt a mapped access that never retires. Preserve an independent fixture reset/inhibit path.

For deliberate containment tests, record asynchronous abort/stop and loss of the verified prefix, then reset and acquire new epochs before any bank service. Do not manipulate live power or signals casually to manufacture a failure.

**Pass evidence:** both tiles independently have a clean initial profile and verified prefix, explicit per-step arm records, scope evidence and observed stop/quarantine. The tool checks counter exposure and prefix consistency; it does not judge analog waveforms. Keep untested frequency/capacity combinations HOLD.

## P3 — Peer link

The raw transport diagnostic exercises this primitive independently of the bank service. Its mailbox magic is `0x434d5431`, version 1. Commands are ARM 1, one TRANSFER 2 and permanent terminal quarantine 3; write the next command sequence last.

| Tile | Diagnostic role | Drives | Receives |
|---|---:|---|---|
| T0 | 2 | GP20 TX, GP22 CLK | GP21 RX, GP23 READY |
| T1 | 3 | GP20 TX, GP23 READY | GP21 RX, GP22 CLK |

Start at requested 100 kHz. Stage distinct deterministic 1,024-byte TX buffers and retain them as files. Arm T1 and queue its slot first, then arm/queue T0. T1 raises READY only after its first output bit and receive path are prepared.

Require **8,192 payload rising edges**, T1 READY low after payload completion, and **one additional T0 release-ACK clock outside the payload**. T1 must not rearm READY before observing that ACK. No speculative resynchronization clocks follow a fault. The peer's one-extra-clock protocol is not worker SPI CS framing.

Wait for response OK, idle phase 1 and both byte counters advancing by exactly 1,024 before consuming RX. A command acknowledgement alone only means the request was accepted. Compare T0 RX against T1's retained TX and T1 RX against T0 TX. Retain source, descriptor generation, fresh crossed epochs and both physical captures.

Repeat with unequal poll intervals, then deliberately stall one endpoint using an admitted fixture/debug procedure. The other endpoint must reach phase 7 quarantine, retain unresolved DMA buffers and stop driving the transaction. Recover only through a fresh controlled reset/epoch session.

The current raw probe selects one link. It does **not** demonstrate simultaneous peer-plus-worker operation on one RP. That requires a combined diagnostic/service image before such a physical claim. The portable ownership tests establish software isolation; P7 below tests the implemented independent dual-tile machine. The recommended independent service mode does not depend on an active peer.

**Pass evidence:** both directions, matching captured bytes, exact payload/ACK counts, delayed polling and terminal timeout. Requested peer rates up to 1 MHz remain candidate settings until individually admitted.

## P4 — One S3 client

Start with one worker, one SRAM-backed RP machine and the default eight-CRC S3 image. The logical client is the physical SPI slave; the RP service is the clock master.

| Port | RP outputs | RP inputs |
|---|---|---|
| Worker 0 | GP4 SCK, GP5 CS, GP6 MOSI, GP8 REQ, GP10 STOP | GP7 MISO, GP9 READY, GP11 DONE |
| Worker 1 | GP12 SCK, GP13 CS, GP14 MOSI, GP16 REQ, GP18 STOP | GP15 MISO, GP17 READY, GP19 DONE |

The candidate S3 silicon GPIOs are CS 10, MOSI 11, SCK 12, MISO 13, REQ 4, READY 5, STOP 6 and DONE 7. Verify actual module exposure and routing; printed pin numbers are not proof. PIO preserves the current RP pinmap because its SCK/MOSI assignment does not match native SPI peripheral functions.

After fixture admission, arm S3 first through the retained console grammar:

~~~
IDENTC <fresh-16-lowercase-hex-token>
ARMC <same-token> CLIENT_ID BANK_ID CLIENT_EPOCH BANK_EPOCH
~~~

Then explicitly arm the experimental RP machine with tile 0 or 1, bank/client epochs, worker mask 1 or 2, requested 100,000 Hz and the machine arm key. Use ARM_SRAM first; its bank capacity is 32,768 bytes. No second core or automatic peer scheduler is enabled.

Scope REQ high, S3 READY after descriptor loading, CS low, exactly 8,192 clocks, CS high/REQ low and finally READY low. S3's independent `trans_len` must equal 8,192. Its descriptor has an extra guard word so an overlong frame cannot silently saturate at the expected length. DONE precedes final READY low; the RP must not issue another request after returned ownership.

The client performs HELLO, capability admission, ALLOC 4 KiB, one upload, eight resident CRC jobs with bounded POLL/RELEASE, 256-byte readback, FREE and STATUS. Expected CRC is `0x7a55dd55`. Match compiled source, token, bank/client identities, epochs, configured/completed repetitions and machine/S3 slot counters.

For PSRAM-backed repetition, separately arm ARM_PSRAM with the A-MEM population key and verified-prefix parameters. Do not silently substitute an untested backend. Port-local failure cancels that owner's active jobs at the next foreground boundary; other clients remain admitted. Cancellation discards provisional output/touched state instead of presenting partial results as valid.

**Pass evidence:** one complete protocol chain and cleanup, exact wire count, matching counters, no integrity errors and terminal behavior after stop/disappearance. This is an integrity witness, not a CRC acceleration claim.

## P5 — Bounded sustained transport

Build a finite longer S3 image with `-DCM_CLIENT_CRC_REPEATS=128`; values 1–512 are permitted. Preserve that configuration with the binary hash. Both COMPUTE_ID and COMPUTE_RESULT expose the requested count; the result also exposes completed jobs. Do not infer the setting from a filename.

A concrete initial plan is one uninterrupted 128-job run at requested 100 kHz, at least 768 completed slots and at least 60 seconds of recorded exposure. Freeze the duration/transaction plan and its approval record **before** running. If observed exposure misses either minimum, keep that claim HOLD; do not lower the threshold afterward. A 512-job variant can extend the finite witness after the earlier run is admitted.

The client still has a ten-minute run bound, a five-second descriptor bound, bounded per-operation retries and no autonomous rearm. A chosen count does not guarantee completion at an unqualified clock. A timeout is a fault, not a throughput sample. Native scheduling examples do not predict physical slot counts.

Capture before/after machine counters plus `links[port].counters` where needed for queue peak, queue/DMA/release wait, cancellation and deadline counts. Retain S3 slots, operations, retries, CRC and timers. Use the exact ELF symbols and coherent snapshots; keep timing estimates separate from independent measurements.

Run separate deliberate lost-response/replay, stale-epoch, absent-peer and DMA/READY timeout cases under an approved fixture procedure. Expect no duplicate kernel submission, bounded queues, terminal ambiguous DMA ownership and local recovery after fresh epochs. Do not free or recycle an unresolved descriptor to make a test continue.

The capture tool distinguishes a single continuous run from an aggregate of separate runs. Aggregate exposure needs nonoverlapping intervals from an independent common timebase. Repeated resets are not continuous operation.

**Pass evidence:** the frozen exposure plan is met, integrity is clean, replay does not duplicate work, counters remain bounded/consistent, and deliberate faults retain ownership and quarantine. Keep every requested clock profile separately qualified.

## P6 — Representative resident workload

Build the actual fixed FIR client from runtime/compute/targets/esp32s3 with the pinned ESP-IDF environment:

~~~
idf.py -B build-fir set-target esp32s3
idf.py -B build-fir -DCM_CLIENT_WORKLOAD=FIR -DCM_SOURCE_SHA=FULL_COMMIT_SHA build
~~~

Preserve this binary/configuration separately from the default CRC image. Its identity, arm record and result must identify workload FIR_Q15. The same explicit IDENTC/ARMC grammar, safe startup, one-descriptor ownership and finite deadlines apply.

Use the offline fixture generator to prepare the independent stateful DSP reference:

~~~
python3 runtime/compute/tools/qualification_capture.py fir-fixture --source-sha FULL_COMMIT_SHA --output-dir records/fir
~~~

It generates synthetic input, coefficients, zero initial state, eight expected outputs, the expected final state and a manifest with SHA-256/CRC values. These are stimulus and software reference data, explicitly not physical evidence.

The workload is eight CM_FIR_Q15 jobs, each processing 3,840 signed little-endian Q15 samples through 64 taps. Input is deterministic; every coefficient is 512, totaling a Q15 unity gain. The independent list-based integer oracle uses round-half-away-from-zero and saturation. Eight jobs perform **1,966,080 mathematical MACs**, not a measured target rate.

Allocate four explicit objects: source 7,680 bytes, destination 7,680 bytes, state 136 bytes and coefficients 128 bytes. With 256-byte pages they occupy 15,872 bytes, so the fixture fits the SRAM bank. Upload the source and coefficients once and write the zero state once. Keep the same state handle across all eight jobs.

Each submission uses kernel 3, flags 0, count 3,840, param0 64, param1 0, zero offsets and a recorded cooperative deadline; the generated manifest supplies the descriptor fields. Bind the owner/epoch handles returned by ALLOC. Release each completed job ticket before the next submission, while retaining the four objects. The executable client reads all 7,680 output bytes after every job and computes their CRC locally against the independent reference. It checks the final 136-byte state byte-for-byte and by CRC before FREE. It does not substitute a remote CRC result for the full output read.

The first output CRC is 0x51e766e9; outputs 2–8 have CRC 0xe134fe8a, and final history CRC is 0x5f23ec37. Reinitializing history between jobs changes the first 63 samples of each warmed output: job two begins at -256 instead of -10824. Final history alone would still match after a full block, so the output checks are essential. The actual-service host test deliberately injects this state-reset failure and refuses completion. Repeat first on SRAM, then on an independently verified PSRAM prefix of at least 16 KiB. Record all command slots, uploads, returns, resident iterations, service memory traffic, kernel counters and wall intervals.

**Executable client:** the FIR mode uses the shared fir_client state machine and the existing fr_client/cm_client_accept exchange path. It reports eight completed and released jobs, eight verified output CRCs, verified final history, four allocations/frees, 1,966,080 MACs, 63,552 checked bank-read bytes and 78,848 checked bank-write bytes. These are logical service counts, not PSRAM bus transactions or target speed. The normal client requires all checks before reporting success. The default CRC image remains available and cannot satisfy the P6 FIR gate. No physical FIR run has occurred in this cloud mission.

Test cancellation during a bounded quantum, then reject old output/touched-state handles as specified by the service. A cooperative deadline is checked between bounded steps; it is not a hard guarantee that arbitrary storage accesses can be interrupted.

**Pass evidence:** the non-CRC domain output/state matches the independent oracle over multiple resident calls, ownership and cleanup are correct, and movement/time accounting is complete. P6 remains HOLD if only the CRC witness has run. Performance comparisons must include wire, queue, memory movement, compute and return, and use an equally scoped S3 or host reference.

## P7 — Concurrent dual RP operation

Run the integrated service on both tiles with separate admitted banks and authority epochs. Begin with client 1 on bank 101 and client 3 on bank 102; add clients 2/4 only after the corresponding single-worker evidence exists. Keep peer traffic disabled for this baseline.

Use a common analyzer/timebase to prove overlap. Preserve both source/image identities, per-client job/replay records, per-port slot counts and bank/object/capacity state. Capture rails during the actual concurrent workload; quiet-board measurements do not describe loaded behavior.

Deliberately reset or quarantine one tile through the admitted control path. The other tile must continue its own bounded workload without source/epoch confusion or data changes. Rejoin the affected tile only after fresh bank/client epochs, backend admission and new handles. A common-rail disturbance that affects both is a recorded failure of the tested fixture, not evidence of software independence.

Do not interpret this as proof of a shared-memory fabric or a partitioned dual-RP speedup. The implemented baseline is independent resident services. A cooperative peer pipeline needs its own integrated firmware, routing/timing evidence and complete-slot performance model.

**Pass evidence:** overlapping correct work, observed one-tile fault containment, deliberate recovery and load-time electrical evidence. Fabrication/manufacturing release remains a separate owner decision even after the record is internally complete.

## Capture records and gates

The [offline capture tool](../../runtime/compute/tools/qualification_capture.py) has no device, serial, SWD, flash, GPIO or network control. It cannot arm a board or advance a frequency.

~~~
python3 runtime/compute/tools/qualification_capture.py template --source-sha FULL_COMMIT_SHA --output record.json
python3 runtime/compute/tools/qualification_capture.py artifact path/to/espl_compute_machine.elf --kind machine --experimental 0 --source-sha FULL_COMMIT_SHA --output machine-safe.json
python3 runtime/compute/tools/qualification_capture.py artifact path/to/espl_compute_s3_client.bin --kind s3 --workload CRC --crc-repeats 128 --source-sha FULL_COMMIT_SHA --output s3-128.json
python3 runtime/compute/tools/qualification_capture.py artifact path/to/build-fir/espl_compute_s3_client.bin --kind s3 --workload FIR_Q15 --source-sha FULL_COMMIT_SHA --output s3-fir.json
python3 runtime/compute/tools/qualification_capture.py evidence path/to/scope.csv --output scope-reference.json
python3 runtime/compute/tools/qualification_capture.py capture-template --kind machine --tile 0 --image-id machine-safe --id p1-t0 --output p1-t0.json
python3 runtime/compute/tools/qualification_capture.py import-s3 path/to/raw-s3.log --tile 0 --image-id s3-128 --id p5-client1 --epoch-session p5-run1 --output p5-client1.json
python3 runtime/compute/tools/qualification_capture.py import-s3 path/to/raw-fir.log --tile 0 --image-id s3-fir --id p6-client1 --epoch-session p6-run1 --output p6-client1.json
python3 runtime/compute/tools/qualification_capture.py validate record.json --require-stage P5 --output validation.json
~~~

Place each artifact object under a named key in record.artifacts; captures refer to that image_id. Insert raw captures and hashed evidence under their actual stage. Capture templates contain null/unknown values, never generated observations. Keep raw unprefixed S3 ID/ARMED/RESULT lines; the importer refuses multiple sessions in one log instead of choosing the last successful result.

Use record.session.epoch_sessions for each fresh boot/arm scope:

~~~json
{
  "p5-run1": {
    "order": 1,
    "authority_ref": "retained-authority-assignment-record",
    "epochs": {"101": 1001, "1": 2001}
  }
}
~~~

Those numbers are a **format example, not assigned epochs**. Each armed capture names its epoch_session. Record later reset scopes with increasing order and greater epochs for every reused identity. The validator checks internal monotonicity; the external durable authority remains responsible for global freshness.

Additional capture fields are deliberate:

- Machine: parameters.bank_mode is SRAM or PSRAM. For P4/P5/P6/P7, parameters.client_capture_ids links its counter interval to the corresponding S3 captures.
- QMI: retain both coherent snapshots, requested/test sizes, EID words and all low/high counter halves. Verification must show at least two patterns' read/write exposure. Only the actually verified prefix is admitted.
- Transport: retain 1,024-byte before.tx and after.rx arrays, completed_slots, observed payload/ACK counts and a shared exchange_id for the two peer captures. Epochs must cross correctly.
- S3: identity comes from COMPUTE_ARMED, while after is the unmodified COMPUTE_RESULT object. The artifact, identity, arm record and result must agree on CRC or FIR_Q15. CRC validates the configured repetition count; FIR validates all eight output CRCs, final history, exact counters and four-object retirement.
- Expected fault: set expected_fault only for a separately planned fault witness. Clean captures cannot quietly absorb errors, counter decreases or an invalid output.
- P5 plan: record minimum_elapsed_us, minimum_slots, approved_before_run_ref and scope. Aggregate runs additionally need a common timebase_ref and nonoverlapping per-capture interval_start_us/interval_end_us.
- P6 workload: record domain DSP, kernel CM_FIR_Q15, independent_oracle_ref, result_matches_oracle, resident_bytes 15,872, resident_iterations 8 and complete wire_bytes. Here wire_bytes means full-duplex clock byte-times: 1,024 times the S3 slot count, counted once per simultaneous exchange. Summed TX+RX buffer bytes are twice that and must be recorded separately. The gate requires an actual imported FIR result; a CRC-only log cannot pass it.
- P7: concurrency_scope_ref points to independent evidence of overlap.

Validation checks prior-stage order, named operator checks, actual file hashes/sizes, source/build identities, snapshot coherence, epochs, counter monotonicity, cross-peer payloads, exact slot accounting, verified PSRAM limits and the known resident CRC result. It refuses a safe image claiming an armed bank and distinguishes requested profiles from measured clocks.

An empty template is a valid **NOT_RUN** record, never a pass. Exit 1 means malformed/inconsistent evidence; exit 2 means the required stage was not completed. Even a consistent P7 record retains disposition DRAFT_HOLD and release_authorized false. The tool checks consistency of supplied evidence; it does not authenticate measurements, evaluate analog traces, establish fabrication readiness or grant electrical admission.
