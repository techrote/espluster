# Static compute protocol, version 1

**Draft/HOLD. Specification of the implemented software ABI. No hardware qualification.**

The normative implementation is runtime/compute/include/cm_service.h and src/service.c, layered on runtime/fabric. Wire encoding always uses explicit little-endian integers; native C structs, addresses and pointer values never cross the link. The existing1024-byte ESPLv0 frame, CRC, zero padding, identity, stop-and-wait sequence and replay rules remain unchanged.

## Session and authority

A provisioned physical ingress identifies a client. A frame's source must match that ingress and its destination must match the bank. The frame epoch is the client's externally assigned epoch. Every sequenced command begins its payload with the destination bank epoch as a little-endian u32; fr_client_begin adds this prefix.

HELLO discovers the inherited bank features, capacity,960-byte ordinary operation limit, object limit and bank epoch. CM_CAPS then admits this exact compute ABI and static kernel catalogue. The reference client validates the complete known schema rather than silently accepting a different catalogue. This is version/capability admission, not general negotiation of arbitrary kernel formats.

Epochs must be nonzero and increase across reuse/reboot under a persistent external authority. A valid identity tuple includes bank id/epoch, client id/epoch and object handle id/generation. Reinitializing all parties to the same constants after reset can resurrect stale requests and is not an admitted recovery procedure.

A successful or well-formed application-error reply consumes its sequence. An unresolved request is retried with exactly the same bytes, sequence, acknowledgement and job correlator. The bank replays its cached reply without executing the command again. Changed bytes under an old sequence, malformed frames, stale epochs or invalid sequence/ack are rejected without a reply; the integrated target makes these terminal port faults and cancels that owner's active work. It does not silently resynchronize.

The physical worker exchange is pipelined: the returned slot may be the exact previous cached reply while the current request is being processed. The S3 client ignores only that byte-for-byte known previous reply. It never accepts an unrelated stale response or advances the pending request on it.

## Command envelope

All lengths below exclude the4-byte bank-epoch request prefix and exclude the4-byte response status prefix. The response prefix is u16 status followed by reserved u16 zero. Non-OK responses have no body. Frame payload lengths therefore add4 to the listed body lengths.

| Opcode | Name | Request body | Success body |
|---|---|---:|---:|
| 0x89 | CM_CAPS | 0 | 32 |
| 0x8a | CM_SUBMIT | 64 | 8-byte ticket |
| 0x8b | CM_POLL | 8-byte ticket | 64 |
| 0x8c | CM_CANCEL | 8-byte ticket | 64 |
| 0x8d | CM_RELEASE | 8-byte ticket | 0 |

The inherited status codes remain0 OK,1 BAD_REQUEST,2 NO_SPACE,3 BAD_HANDLE,4 BOUNDS,5 DENIED and6 UNSUPPORTED. The backend adds7 IO_ERROR. Malformed transport/sequence/authority is distinct from a returned application status.

CM_SUBMIT requires trusted local arm. There are four static job slots, at most one unreleased job per owner, no dynamic job queue, and no code upload. An accepted job's destination becomes provisional. Ordinary memory commands from that owner are denied while a job is QUEUED/RUNNING; other owners remain serviceable. STATUS and compute control remain available. Release a terminal ticket before submitting the next job for that owner.

## Capabilities body

Offsets start at the first byte after the response status prefix.

| Offset | Type | Meaning |
|---:|---|---|
| 0 | u16 | Compute ABI version1 |
| 2 | u16 | Flags: bit0 armed; bit1 storage healthy |
| 4 | u32 | Kernel bit mask, currently0xff |
| 8 | u16 | Job slots,4 |
| 10 | u16 | Audio samples per quantum,240 |
| 12 | u32 | Maximum units per job,1,048,576 |
| 16 | u32 | Current bank epoch |
| 20 | u16 | Bank id |
| 22 | u16 | Submission body bytes,64 |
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
| 52 | u32 | Parameter0 |
| 56 | u32 | Parameter1 |
| 60 | u32 | Relative deadline in microseconds,1..60,000,000 |

Unused handles, offsets and parameters must be zero. Count is1..1,048,576 and each kernel applies additional limits. Every span is validated against the actual owned object's size before acceptance.

Deadlines are cooperative checks at quantum entry. The clock supplied by the owner must never move backwards. A quantum cannot be preempted through this API, and no hard completion-deadline guarantee follows. The target's measured kernel-time counter, when eventually observed on hardware, includes the staged service quantum rather than only a pure arithmetic inner loop.

## Kernel ids and exact storage contracts

| Id | Kernel | Count | Objects/parameters | Quantum |
|---:|---|---|---|---|
| 0 | FILL | Bytes | Destination; parameter0 byte0..255 | Up to960 bytes |
| 1 | COPY | Bytes | Distinct source/destination | Up to960 bytes |
| 2 | CRC | Bytes | Source only; reflected CRC32 result | Up to960 bytes |
| 3 | FIR_Q15 | Signed16-bit samples | Source/destination; auxiliary newest-first Q15 coefficients; parameter0 taps1..64; optional state | Up to240 samples |
| 4 | DELAY_Q15 | Signed16-bit samples | Source/destination/state; parameter0 ring samples; parameter1 packs feedback/wet | Up to240 samples, split at ring wrap |
| 5 | CA_STEP | Cells | Halo-padded byte source, dense byte output; parameter0 width1..256; parameter1 height; count=width*height | One output row |
| 6 | DIFFUSION | Cells | Same layout using little-endian u16 elements | One output row |
| 7 | FFT | Complex samples | Source/destination binary32 real/imag pairs; power-of-two count2..128; parameter1 inverse0/1 | One whole bounded transform |

CRC uses polynomial0xedb88320 with initial/final complement, matching fr_crc32. CRC is an integrity check, not an authentication primitive.

FIR state is136 bytes: magic0x31524946 at0, u16 taps at4, u16 cursor at6, and64 little-endian signed16-bit history values at8. An all-zero state object initializes fresh history. If state is absent, each job begins fresh. A retained state must match the requested tap count. Fixed-point rounding is nearest, ties away from zero, followed by saturation; the portable kernel documentation defines the coefficient convention.

Delay state is16 header bytes plus two bytes per ring sample. Header fields are magic0x314c4445, ring length, cursor and reserved zero. Ring length is at least2 and is bounded by bank capacity and the object span. Parameter1's upper16 bits are signed Q15 feedback; lower16 bits are unsigned wet0..32768. An initially all-zero allocated object gives a silent ring through the bank's lazy-zero semantics. Ring wrap is handled with bounded staged segments.

CA/diffusion source size is(width+2)*(height+2) elements. Output is width*height elements, with no output halo. The caller owns the boundary policy. For repeated toroidal steps, explicitly copy output rows into a padded source and refresh side/top/bottom halos. There is no implemented repeated-world opcode. The cost model accounts for these control operations separately from a proposed future local-loop wrapper.

FFT pairs are IEEE754 binary32 little-endian. Inverse normalizes by N. Nonfinite/invalid kernel output fails the job; a partially written destination is never published as valid. The larger portable FFT catalogue is not the wire limit.

## Tickets, progress and retirement

CM_SUBMIT returns u32 ticket id followed by u32 ticket generation. Ticket ids are1..4. Tickets are additionally bound to owner, client epoch and bank epoch. Generations never silently wrap; exhausted slots are not reused under an ambiguous generation.

POLL/CANCEL use that same8-byte ticket. Successful response body:

| Offset | Type | Meaning |
|---:|---|---|
| 0 | u32 | Ticket id |
| 4 | u32 | Ticket generation |
| 8 | u16 | QUEUED1, RUNNING2, DONE3, CANCELLED4, FAILED5 |
| 10 | u16 | Failure reason |
| 12 | u32 | Completed units |
| 16 | u32 | Requested units |
| 20 | u32 | Result: CRC when DONE, otherwise kernel-defined/zero |
| 24 | u32 | Flags: bit0 output valid; bit1 output dropped; bit2 state dropped |
| 28 | u32 | Reserved zero |
| 32 | u64 | Checked bank bytes read |
| 40 | u64 | Checked bank bytes written |
| 48 | u64 | Algorithmic MAC count |
| 56 | u64 | Algorithmic scalar-operation count |

Failure enums are0 none,1 cancellation,2 deadline,3 bank reset,4 client reset,5 storage and6 kernel. A reset can retire the ticket entirely, so callers must not assume they can poll an old ticket to receive a reset reason.

CANCEL is idempotent for a surviving terminal ticket. Cancelling an active job invalidates its destination. Mutable state is invalidated if a quantum may have changed it; immutable source/coefficients are preserved unless bank quarantine prevents access. This deliberately avoids presenting partial output or half-updated history as complete. Cancellation before any state mutation leaves untouched state intact.

RELEASE refuses active jobs. For a terminal job it retires the ticket while preserving its generation history. Freeing objects and releasing tickets are distinct operations. Successful output stays owned by the same client until explicitly freed or its authority is reset.

## Backend quarantine and target recovery

A storage callback reports full success or failure for a bounded access. On failure the local bank quarantines; read errors do not return partial data as valid. Checked metadata-only drop remains available so provisional handles can be invalidated without touching failed memory. CAPS/POLL/CANCEL/RELEASE permit observing or retiring surviving compute tickets; ordinary storage commands fail.

The library exposes a drained, externally readmitted recovery operation with a strictly newer bank epoch. The current one-shot integrated target has no live rearm command: controlled reset/reload, fresh epochs and independent storage admission are required. A raw QMI mapped access that never retires cannot be interrupted by a software timeout check between accesses.

## Reference execution and limits

The shared S3 client exercises HELLO, CAPS, ALLOC, one resident4096-byte upload,1..512 CRC jobs with POLL/RELEASE, readback, FREE and STATUS. Default repetition count is8. It checks CRC and exact session identities; source, epochs, selected count, slots and result are reported. The existing stock S3 application does not submit FIR jobs.

The offline first-article tool supplies a deterministic eight-job,64-tap FIR stimulus and independent expected outputs/final history. A fixed FIR client adapter is an explicit prerequisite for physical P6. Host service tests already exercise retained FIR and delay state, all eight wire kernels, duplicate submission replay, fair scheduling, cancellation, deadline handling and bank/client reset.

The peer diagnostic, host router and explicit handoff model are separate evidence. There is no implicit cross-bank COPY, remote-pointer mapping, peer work stealing or universal distributed scheduler.
