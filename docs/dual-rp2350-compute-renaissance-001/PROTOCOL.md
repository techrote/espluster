# Static compute protocol, version 1

**Draft/HOLD. Specification of the implemented software ABI. No hardware qualification.**

The normative implementation is runtime/compute/include/cm_service.h and src/service.c, layered on runtime/fabric. Wire encoding always uses explicit little-endian integers; native C structs, addresses and pointer values never cross the link. The existing 1024-byte ESPL v0 frame, CRC, zero padding, identity, stop-and-wait sequence and replay rules remain unchanged.

## Session and authority

A provisioned physical ingress identifies a client. A frame's source must match that ingress and its destination must match the bank. The frame epoch is the client's externally assigned epoch. Every sequenced command begins its payload with the destination bank epoch as a little-endian u32; fr_client_begin adds this prefix.

HELLO discovers the inherited bank features, capacity, 960-byte ordinary operation limit, object limit and bank epoch. CM_CAPS then admits this exact compute ABI and static kernel catalogue. The reference client validates the complete known schema rather than silently accepting a different catalogue. This is version/capability admission, not general negotiation of arbitrary kernel formats.

Epochs must be nonzero and increase across reuse/reboot under a persistent external authority. A valid identity tuple includes bank id/epoch, client id/epoch and object handle id/generation. Reinitializing all parties to the same constants after reset can resurrect stale requests and is not an admitted recovery procedure.

A successful or well-formed application-error reply consumes its sequence. An unresolved request is retried with exactly the same bytes, sequence, acknowledgement and job correlator. The bank replays its cached reply without executing the command again. Changed bytes under an old sequence, malformed frames, stale epochs or invalid sequence/ack are rejected without a reply; the integrated target makes these terminal port faults and cancels that owner's active work. It does not silently resynchronize.

The physical worker exchange is pipelined: the returned slot may be the exact previous cached reply while the current request is being processed. The S3 client ignores only that byte-for-byte known previous reply. It never accepts an unrelated stale response or advances the pending request on it.

## Command envelope

All lengths below exclude the 4-byte bank-epoch request prefix and exclude the 4-byte response status prefix. The response prefix is u16 status followed by reserved u16 zero. Non-OK responses have no body. Frame payload lengths therefore add 4 to the listed body lengths.

| Opcode | Name | Request body | Success body |
|---|---|---:|---:|
| 0x89 | CM_CAPS | 0 | 32 |
| 0x8a | CM_SUBMIT | 64 | 8-byte ticket |
| 0x8b | CM_POLL | 8-byte ticket | 64 |
| 0x8c | CM_CANCEL | 8-byte ticket | 64 |
| 0x8d | CM_RELEASE | 8-byte ticket | 0 |

The inherited status codes remain 0 OK, 1 BAD_REQUEST, 2 NO_SPACE, 3 BAD_HANDLE, 4 BOUNDS, 5 DENIED and 6 UNSUPPORTED. The backend adds 7 IO_ERROR. Malformed transport/sequence/authority is distinct from a returned application status.

CM_SUBMIT requires trusted local arm. There are four static job slots, at most one unreleased job per owner, no dynamic job queue, and no code upload. An accepted job's destination becomes provisional. Ordinary memory commands from that owner are denied while a job is QUEUED/RUNNING; other owners remain serviceable. STATUS and compute control remain available. Release a terminal ticket before submitting the next job for that owner.

## Capabilities body

Offsets start at the first byte after the response status prefix.

| Offset | Type | Meaning |
|---:|---|---|
| 0 | u16 | Compute ABI version 1 |
| 2 | u16 | Flags: bit 0 armed; bit 1 storage healthy |
| 4 | u32 | Kernel bit mask, currently 0xff |
| 8 | u16 | Job slots, 4 |
| 10 | u16 | Audio samples per quantum, 240 |
| 12 | u32 | Maximum units per job, 1,048,576 |
| 16 | u32 | Current bank epoch |
| 20 | u16 | Bank id |
| 22 | u16 | Submission body bytes, 64 |
| 24 | u32 | sizeof(cm_service) for this build; informational resource count |
| 28 | u32 | Reserved zero |

The service-size value is platform dependent. It is neither available PSRAM capacity nor a stack high-water measurement. Bank capacity comes from HELLO/STATUS and reflects only admitted backing storage.

## Submission body

A handle is two consecutive u32 values: id then generation. An absent handle is all zero. Any used handle needs both values nonzero. All used handles must be distinct; the compute catalogue deliberately rejects source/destination aliasing even where a portable kernel permits it.

| Offset | Type | Field |
|---:|---|---|
| 0 | u16 | Kernel id |
| 2 | u16 | Flags, currently zero |
| 4 | handle | Source |
| 12 | handle | Destination |
| 20 | handle | Mutable persistent state |
| 28 | handle | Auxiliary coefficients/data |
| 36 | u32 | Source byte offset |
| 40 | u32 | Destination byte offset |
| 44 | u32 | State offset, reserved zero |
| 48 | u32 | Count in kernel-specific units |
| 52 | u32 | Parameter 0 |
| 56 | u32 | Parameter 1 |
| 60 | u32 | Relative deadline in microseconds, 1..60,000,000 |

Unused handles, offsets and parameters must be zero. Count is 1..1,048,576 and each kernel applies additional limits. Every span is validated against the actual owned object's size before acceptance.

Deadlines are cooperative checks at quantum entry. The clock supplied by the owner must never move backwards. A quantum cannot be preempted through this API, and no hard completion-deadline guarantee follows. The target's measured kernel-time counter, when eventually observed on hardware, includes the staged service quantum rather than only a pure arithmetic inner loop.

## Kernel ids and exact storage contracts

| Id | Kernel | Count | Objects/parameters | Quantum |
|---:|---|---|---|---|
| 0 | FILL | Bytes | Destination; parameter 0 byte 0..255 | Up to 960 bytes |
| 1 | COPY | Bytes | Distinct source/destination | Up to 960 bytes |
| 2 | CRC | Bytes | Source only; reflected CRC32 result | Up to 960 bytes |
| 3 | FIR_Q15 | Signed 16-bit samples | Source/destination; auxiliary newest-first Q15 coefficients; parameter 0 taps 1..64; optional state | Up to 240 samples |
| 4 | DELAY_Q15 | Signed 16-bit samples | Source/destination/state; parameter 0 ring samples; parameter 1 packs feedback/wet | Up to 240 samples, split at ring wrap |
| 5 | CA_STEP | Cells | Halo-padded byte source, dense byte output; parameter 0 width 1..256; parameter 1 height; count=width*height | One output row |
| 6 | DIFFUSION | Cells | Same layout using little-endian u16 elements | One output row |
| 7 | FFT | Complex samples | Source/destination binary32 real/imag pairs; power-of-two count 2..128; parameter 1 inverse 0/1 | One whole bounded transform |

CRC uses polynomial 0xedb88320 with initial/final complement, matching fr_crc32. CRC is an integrity check, not an authentication primitive.

FIR state is 136 bytes: magic 0x31524946 at 0, u16 taps at 4, u16 cursor at 6, and 64 little-endian signed 16-bit history values at 8. An all-zero state object initializes fresh history. If state is absent, each job begins fresh. A retained state must match the requested tap count. Fixed-point rounding is nearest, ties away from zero, followed by saturation; the portable kernel documentation defines the coefficient convention.

Delay state is 16 header bytes plus two bytes per ring sample. Header fields are magic 0x314c4445, ring length, cursor and reserved zero. Ring length is at least 2 and is bounded by bank capacity and the object span. Parameter 1's upper 16 bits are signed Q15 feedback; lower 16 bits are unsigned wet 0..32768. An initially all-zero allocated object gives a silent ring through the bank's lazy-zero semantics. Ring wrap is handled with bounded staged segments.

CA/diffusion source size is(width+2)*(height+2) elements. Output is width*height elements, with no output halo. The caller owns the boundary policy. For repeated toroidal steps, explicitly copy output rows into a padded source and refresh side/top/bottom halos. There is no implemented repeated-world opcode. The cost model accounts for these control operations separately from a proposed future local-loop wrapper.

FFT pairs are IEEE 754 binary32 little-endian. Inverse normalizes by N. Nonfinite/invalid kernel output fails the job; a partially written destination is never published as valid. The larger portable FFT catalogue is not the wire limit.

## Tickets, progress and retirement

CM_SUBMIT returns u32 ticket id followed by u32 ticket generation. Ticket ids are 1..4. Tickets are additionally bound to owner, client epoch and bank epoch. Generations never silently wrap; exhausted slots are not reused under an ambiguous generation.

POLL/CANCEL use that same 8-byte ticket. Successful response body:

| Offset | Type | Meaning |
|---:|---|---|
| 0 | u32 | Ticket id |
| 4 | u32 | Ticket generation |
| 8 | u16 | QUEUED = 1, RUNNING = 2, DONE = 3, CANCELLED = 4, FAILED = 5 |
| 10 | u16 | Failure reason |
| 12 | u32 | Completed units |
| 16 | u32 | Requested units |
| 20 | u32 | Final CRC for CRC jobs; zero for other catalogue jobs; valid only at DONE with output-valid |
| 24 | u32 | Flags: bit 0 output valid; bit 1 output dropped; bit 2 state dropped |
| 28 | u32 | Reserved zero |
| 32 | u64 | Checked bank bytes read |
| 40 | u64 | Checked bank bytes written |
| 48 | u64 | Algorithmic MAC count |
| 56 | u64 | Algorithmic scalar-operation count |

Treat the result at offset 20 as final only when the state is DONE and the output-valid flag (`CM_OUTPUT_VALID`) is set. Before that, or after failure/cancellation, the field may contain an initial value or partial CRC; it is not a completed checksum or successful result.

Failure enums are 0 none, 1 cancellation, 2 deadline, 3 bank reset, 4 client reset, 5 storage and 6 kernel. A reset can retire the ticket entirely, so callers must not assume they can poll an old ticket to receive a reset reason.

CANCEL is idempotent for a surviving terminal ticket. Cancelling an active job invalidates its destination. Mutable state is invalidated if a quantum may have changed it; immutable source/coefficients are preserved unless bank quarantine prevents access. This deliberately avoids presenting partial output or half-updated history as complete. Cancellation before any state mutation leaves untouched state intact.

RELEASE refuses active jobs. For a terminal job it retires the ticket while preserving its generation history. Freeing objects and releasing tickets are distinct operations. Successful output stays owned by the same client until explicitly freed or its authority is reset.

## Backend quarantine and target recovery

A storage callback reports full success or failure for a bounded access. On failure the local bank quarantines; read errors do not return partial data as valid. Checked metadata-only drop remains available so provisional handles can be invalidated without touching failed memory. CAPS/POLL/CANCEL/RELEASE permit observing or retiring surviving compute tickets; ordinary storage commands fail.

The library exposes a drained, externally readmitted recovery operation with a strictly newer bank epoch. The current one-shot integrated target has no live rearm command: controlled reset/reload, fresh epochs and independent storage admission are required. A raw QMI mapped access that never retires cannot be interrupted by a software timeout check between accesses.

## Reference execution and limits

The default shared S3 client exercises HELLO, CAPS, ALLOC, one resident 4096-byte upload, 1..512 CRC jobs with POLL/RELEASE, readback, FREE and STATUS. Default repetition count is 8. It checks CRC and exact session identities; source, epochs, selected count, slots and result are reported.

The optional `CM_CLIENT_WORKLOAD=FIR` build selects the fixed P6 client. It allocates input (7,680 bytes), output (7,680 bytes), state (136 bytes) and coefficients (128 bytes), uploads the immutable data and initializes history once, then submits eight 3,840-sample, 64-tap jobs using the same state handle. Each complete output is read back and CRC-checked; the final serialized state is checked byte-for-byte. It releases all eight tickets and frees all four objects. The page-rounded footprint is 15,872 bytes, so a PSRAM run requires a verified prefix of at least 16 KiB. The client retains the same pending request on an ambiguous reply and stops without speculative cleanup after terminal failure.

The expected output CRC is `51e766e9` for job 1 and `e134fe8a` for jobs 2–8; final state CRC is `5f23ec37`. Resetting history between jobs incorrectly repeats the cold output while still producing the correct final state; per-job output verification is therefore required. The offline first-article tool binds each clean S3 result to exactly one supporting experimental machine capture with the same tile and epoch session, matching port slots and sufficient submission/completion/step counters. P6 rejects CRC-only or orphan FIR results.

Host service tests exercise retained FIR and delay state, all eight wire kernels, duplicate submission replay, fair scheduling, cancellation, deadline handling and bank/client reset. These software checks do not establish physical transport or PSRAM qualification.

The peer diagnostic, host router and explicit handoff model are separate evidence. There is no implicit cross-bank COPY, remote-pointer mapping, peer work stealing or universal distributed scheduler.
