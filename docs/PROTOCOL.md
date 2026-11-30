# Protocol and firmware runtime proposal (v0)

Status: candidate design contract; no code or wire compatibility yet. Pin an actual ESP-IDF version at implementation and verify APIs on all selected targets. Preserve transport-neutral jobs, avoid making SPI a required dependency for external CYD applications.

## 1. Roles, discovery and state

Coordinator is single master of global SPI and owns job IDs, membership, timeout/retry and fair dispatch. Pair master and slave roles fixed by slot; no automatic multi-master election in baseline. C3 OLED is I2C management master; coordinator and workers are independently addressed management targets if supported/qualified. If direct I2C target mode is impractical on a board, provide a separately qualified UART/status aggregator or differential management transport. Never allow two unarbitrated masters on management bus. Coordinator has one stable ID; workers have provisioned unique slot/ID, pair ID, boot/session epoch and capabilities. IDs persisted or set over USB; reject duplicates. Physical wiring manifest maps each CS/READY to a node; discovery is safe one-target probing, not global contention.

Boot -> SAFE (no selected outputs, radio off unless gateway) -> SELFTEST -> DISCOVERY -> READY -> RUNNING -> DRAINING -> READY. Error -> QUARANTINED -> controlled reinitialization -> SELFTEST or HOLD. Management exposes state throughout. Version mismatches, capability mismatch, invalid board manifest or identity collision prevent admission. Capability record: target, board revision, build SHA, firmware/protocol versions, clock, flash/PSRAM, usable internal and DMA memory, link modes/rates, pair role, supported job types, limits and sensor availability. Negotiate limits, never infer them from chip name.

## 2. Candidate fixed-size SPI slot

Use SPI mode 0 as initial candidate; both endpoints match mode/bit order; select hardware/driver-compatible DMA mode after validation. Each global/local link begins with one fixed padded slot size (1024 bytes proposed; 64/256/4096 variants are benchmark configurations). Master only clocks when slave has prepared an RX and TX slot. Slave TX content is precomputed before clocks, so a reply to current request normally appears in a subsequent slot. No same-transaction computed response assumption. Idle slots carry valid headers with no payload. Transaction size always multiple of 4 and within configured DMA buffer limit; short/truncated/overlong slots are rejected.

Proposed canonical little-endian v0 header (40 bytes; offsets in bytes):
| Offset | Field | Type | Meaning |
|---:|---|---|---|
| 0 | magic | u32 | 0x4C505345 (wire bytes ESPL) |
| 4 | major | u8 | 0 |
| 5 | minor | u8 | 0 |
| 6 | type | u8 | message kind |
| 7 | flags | u8 | v0 reserved bits zero |
| 8 | src | u16 | logical node ID |
| 10 | dst | u16 | logical node ID |
| 12 | epoch | u32 | sender session generation |
| 16 | seq | u32 | sender per-link sequence |
| 20 | ack | u32 | most recent contiguous accepted seq |
| 24 | credit | u16 | additional receive slots offered |
| 26 | payload_len | u16 | actual payload bytes |
| 28 | job_id | u32 | coordinator-issued, 0 for control |
| 32 | fragment_idx | u16 | zero-based |
| 34 | fragment_count | u16 | 1 for unfragmented |
| 36 | crc32 | u32 | CRC of header bytes 0..35 + actual payload |
| 40 | payload | bytes | followed by zero padding |

CRC-32/ISO-HDLC (reflected polynomial 0xEDB88320, initial/final XOR 0xFFFFFFFF; "123456789" -> 0xCBF43926). Check exact serialization with known-answer fixtures; do not cast native structs to wire bytes. CRC detects accidental errors, not authentication. With 1024-byte slot, maximum payload = 984 bytes. Validate magic, major/minor, type, flags, IDs, epoch, size, CRC, fragment count/index, credit and job state before dispatch. Bounds before allocation or copy. Unknown required features reject cleanly; reserved fields zero. Reserve seq=0 for handshake/reset, then strictly increasing; renegotiate a session before wrap. ACK refers to the remote session and is meaningful only after handshake binds both epochs; old session traffic discarded. Initial reliability uses one outstanding data fragment per direction, replay-safe retries and a control-slot reserve. Credits describe bounded receiver capacity, never authorization for an unbounded send; initial credit max one and no additive repeated advertisements. Pipelined sliding-window extension must define unique sequence accounting before raising window.

Message types proposed: IDLE/POLL, HELLO/CAPS, CONFIG, CREDIT/ACK, JOB_SUBMIT, JOB_ACCEPT, DATA_FRAGMENT, RESULT, JOB_CANCEL, ERROR, HEARTBEAT, STATS, DRAIN. Define explicit typed payload schemas and fixtures before implementation; this header alone is not a completed interoperability spec. Jobs carry input format/size, workload version, deadline class and expected result bounds; fragment reassembly has explicit total size/count limits and timeout. Control slots must be possible even when data credits exhausted. ACK transport acceptance is not job completion. Receiver caches a bounded set of completed job IDs/result status within session; duplicate non-idempotent operations rejected or return same status. After reboot report unknown work and coordinator decides whether reissue is safe. No promise of exactly-once execution across power loss.

## 3. Handshake and flow

- Hold all CS high, establish power, enable selected output buffer only for active target. Slave queues DMA descriptors and asserts READY only after hardware can accept a transaction. Master waits for target-specific READY with timeout, asserts one CS, clocks exactly slot bytes, deasserts CS, and waits for completion/re-arm handshake before next transaction. Use a verified low/high transition or monotonic event handshake; avoid reading stale READY. READY is not an ACK or credit.
- Queue TX/RX persistently; slave returns earlier response/IDLE while master sends request. Process completion, validate frame, update ack/credit, requeue next buffers, assert new readiness. If a READY signal is missing, timeout and isolate target; do not clock arbitrary unarmed buffers.
- Global and private links have independent queues, locks and DMA pools. Single task owns each SPI driver; cross-link transfer occurs via bounded message queue or explicit buffer ownership. No driver call from arbitrary application tasks, no blocking while holding locks needed by other link. ISR callbacks minimal and IRAM-safe where required.
- Prioritize heartbeat/control then fair data dispatch; bounded transaction batch per target. Private pair transfer never monopolizes global control. Backpressure rejects or delays work rather than allocating indefinitely. Reserve management bandwidth and fault telemetry.
- Use initial timeout budgets informed by measured p99 and worst legitimate workload, not fixed production assumptions. Retry with bounded attempts; on exhaustion quarantine, drain, verify peer epoch and rejoin. If private link fails, report via global; if global fails, report via independent management. Reinitialize only after both endpoints are in safe state. No uncontrolled reset loop.

## 4. Memory and CPU scheduling

Use ESP-IDF SPI master/slave queued DMA APIs and aligned, DMA-capable internal allocations initially. Start with 2 RX + 2 TX 1 KiB slots per link = 4 KiB payload buffers/link, 8 KiB for two links, before descriptors, queues, reassembly, stacks and app buffers. Larger 4 KiB slots multiply this by four. Establish allocation limits and measure free/largest DMA-capable block; no unbounded queue. PSRAM only after exact target/IDF supports DMA path/alignment and measured cache/throughput behaviour; staging buffer if necessary. Memory is not shared between nodes. Build explicit buffer states FREE -> QUEUED_DMA -> COMPLETE -> APPLICATION -> FREE. No reuse until DMA result/ownership returns; validate descriptor lifetime, cache coherency where applicable, data copies and synchronization across cores.

S3 proposed core split: I/O tasks/ISR affinity on one core, compute task on other, measure scheduler interference. Two independent SPI controllers may operate concurrently but share DMA resources, memory bandwidth and CPU, and may encounter allocation or interrupt affinity constraints. Do not infer simultaneous throughput from peripheral count. Permit both cores for compute only if link service/deadlines remain satisfied. C3 single core services link and compute; yield appropriately and benchmark. No busy polling in default idle management; polling vs interrupt DMA is a benchmark arm. Watchdogs remain enabled and meaningful; avoid masking hangs by blanket watchdog disabling.

## 5. Supervisor, CYD and inter-brick API

C3 OLED management endpoint should show concise rotating pages: online/expected workers, health/fault code, hottest measured temperature, global utilisation, private link status, error/retry counters, supply status if sensor fitted, session uptime. Tiny screen dimensions and pin assignments are board-specific. If a sensor is absent display N/A, not a fabricated value. Independent management I2C starts at 100 kHz; one master and bounded polls; optional bus segmentation/recovery if stuck-low. A faulted compute link must not stop OLED health display; independent supply supervision/watchdog if desired. Reset via open-drain transistor/buffer to verified EN circuit with safe defaults; never directly short EN or drive a powered-off board. Rate-limit, log cause, require explicit command or qualified recovery policy. Power-cycle only with verified isolation preventing backfeed. C3 can also expose serial diagnostics, with timeouts and no mandatory radio.

CYD/PC gateway API: versioned capabilities, enumerate bricks/nodes, submit/cancel bounded jobs, read results, subscribe to rate-limited telemetry and set approved parameters. Start serial framing or local authenticated Wi-Fi on gateway, reuse payload semantics but implement transport-specific framing; management commands require authorization outside isolated bench. No remote raw-memory execution or arbitrary flashing in v0. Keep local manual control responsive during cluster failure, reconnect and re-query session, degrade cleanly to standalone. For audio carry sample index, format, channels, rate, block ID and deadline; underflow outputs controlled silence/ramp, not stale samples. I2S sample clock domain is separate from job-level scheduling; hardware SYNC or measured timestamp offset if needed. Don't claim hard real-time until deadline/jitter evidence. Inter-brick gateway assigns logical brick/node IDs and routes explicitly; no automatic transparent remote pointers.

## 6. Proposed implementation layout and tests

```text
firmware/        ESP-IDF applications: coordinator, worker, supervisor
components/      protocol, transport adapters, scheduler, telemetry, board profiles
host/            reference framing, benchmark driver, result parser, CYD adapter
tests/           golden vectors, malformed inputs, deterministic replay, fault simulation
hardware/        validated pin manifests, schematics, assembly notes (future)
evidence/        small immutable manifests and summary results (future)
```

Start with host-buildable protocol codec and deterministic mock link: golden bytes, CRC vector, bounds/overflow tests, duplicate and stale epochs, credit exhaustion, reassembly, dropped/truncated frames, delayed readiness, restart, cancel and reset. Native firmware compile for selected targets, no mock labelled physical evidence. Physical tests and immutable provenance per [qualification](QUALIFICATION.md).
