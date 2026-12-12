# Additive resident graphics protocol

## Compatibility and selection

The original ESPL v0 framing,1,024-byte slots,960-byte FR_BLOCK operations,
owner/client/bank epochs, sequence replay, CRC and REQ/READY contracts remain
unchanged. No competing RPC transport was introduced. Empty CM_CAPS retains
version1 and its original eight operations. The existing RC02 selector retains
version2 and fourteen operations. A new explicit `RG01` selector, little-endian
`0x31304752`, negotiates version3 with21 supported operation bits for that
specific client epoch. Rebinding an epoch clears its negotiation.

CM_CAPS, CM_SUBMIT, CM_POLL, CM_CANCEL and CM_RELEASE remain their existing wire
types0x89–0x8d. A submission remains64 bytes. Four outstanding service jobs are
admitted; there is no unbounded queue. Existing operations0–13 preserve their
meanings. Target firmware must report role limitations in addition to generic
memory-service compatibility: the immutable ESP8266 flash role cannot WRITE
merely because the inherited FR_HELLO retains its legacy feature mask.

## Implemented RG01 operations

| Kernel | Operation | Parameters and semantics |
|---:|---|---|
|14|PALETTE_EXPAND|INDEX8 source,512-byte BE565 auxiliary palette, RGB565_BE destination; count is pixels|
|15|BYTE_ORDER|Swap the two bytes of each pixel; source/destination bounds and aliases checked|
|16|FRAME_DELTA reconstruct|Bytewise XOR of source and auxiliary into destination; count is bytes|
|17|FRAME_BLEND|RGB565 source/auxiliary; constant alpha in param0, independently rounded channels|
|18|FRAME_SCALE nearest|Source dimensions packed in param0, destination in param1; explicit extents|
|19|BLOCK_COMPARE|Count differing bytes; compact result avoids returning a whole frame|
|20|FRAME_PUBLISH|Whole object only, offset0 and count equal object size; param0 is expected CRC32; seal only after a successful check|

FILL, COPY and CRC use the inherited operations0–2. Publication and ordinary
graphics jobs execute bounded quanta, at most240 pixels or the applicable
bounded byte block per service step. Nearest scaling caps its source-row extent
at512 pixels. Each request has a deadline no longer than60 seconds; expiry is a
terminal failed job, never a successful partial result.

## Semantic catalogue and honest implementation status

| Proposed semantic operation | Actual implementation |
|---|---|
|FRAME_ALLOC/FREE/WRITE/READ|Existing fabric allocator and bounded block operations; local frame wrapper adds metadata and append-only coverage|
|FRAME_PUBLISH|RG01 operation20 plus stronger local publication wrapper|
|PALETTE_UPLOAD|Allocate/write/publish an ordinary512-byte immutable object|
|PALETTE_EXPAND, FRAME_BLEND, FRAME_SCALE, FRAME_CHECKSUM|Working encoded resident operations|
|FRAME_DELTA|Resident XOR reconstruction; temporal dependency validation in the portable decoder wrapper|
|FRAME_DECODE/ENCODE|Working local codecs; not advertised as new remote kernels|
|DIRTY_REGIONS|Working local planner; not a negotiated remote operation|
|SEQUENCE_CREATE/CANCEL|Working local generation-fenced wrapper; not wire opcodes|
|SEQUENCE_PLAY|CYD local playback application; generic autonomous remote sequence playback deferred|
|CAPABILITIES|Existing CM_CAPS with RG01 negotiation|

The versioned service is a useful working subset. Unsupported catalogue entries
must return unsupported or remain absent; they must not be represented as empty
successful stubs.

## Ownership and immutability

Fabric objects acquire explicit sealed and borrow-count state. Existing
unsealed object behaviour is preserved. Writes, fills and copies into a sealed
or borrowed destination are refused. Free/drop, owner rebind, bank reset and
backend recovery are refused while relevant loans remain active. This closes a
lower-level mutation path that would otherwise invalidate a published frame.

Only trusted single-owner adapters may call local seal/acquire/retire helpers.
Remote clients cannot release another consumer's DMA loan. Initialising a store
or bank over live ownership is prohibited by its lifecycle contract. A `gr_store`
must be zero-initialised before first use; reinit refuses the same current
bank/client identity, outstanding loans/sequences and existing owner objects in
the selected bank. A fresh bank/client epoch can retire old wrappers only after
the bank's own retirement requirements have been met. A clock
timeout does not establish retirement. The frame layer marks uncertain loans
quarantined and requires positive driver retirement before decrementing them.

Local frame handles include bank ID/epoch and owner/client epoch alongside the
fabric object ID/generation. Borrow and sequence tickets capture those frame
identities as well as their own generations. A review reproduced an earlier ABA
defect in which an old retirement ticket released a new borrow after store/bank
reset. The repaired boundary rejects old frame operations and deferred tickets
after epoch change, and also rejects old tickets presented to a different fresh
store on the same bank when frame generations differ. Regression and adverse
evidence are retained under `runtime/graphics/resident/evidence/`.

Creating a local sequence verifies every frame is published, unique and ordered,
with matching scene/palette/cancellation generations, dimensions and format,
and strictly increasing timestamps. All frame pins are admitted transactionally.
Cancellation releases sequence pins while retaining any active display loan.
Generation exhaustion is a refusal, not wraparound to an old live identity.

The distributed scheduler separately fences worker generations, scene identities,
job leases and cancellation epochs. A lost worker invalidates its completed
resident results as well as its active job: a completion handle on a dead bank
must not be published as an available frame.

## Encoded integration and transports

`tools/fabric_client.py` independently encodes and checks real ESPL packets.
`targets/native-worker.c` runs the same C resident service in an isolated host
process. Integration tests exercise whole frames, awkward strips, exact replay
after a lost mutation reply, stale handles, immutable writes, bad publication,
corrupt frames and actual worker-process loss. Unknown outcomes retain the
pending request; clients never invent a fresh sequence for an uncertain write.

The S3 accelerator has a finite, explicitly armed UART0 binary-slot adapter.
Its board-specific connector remains conditional; current115200 baud operation
is for protocol qualification, not fast native playback. S3 memory and ESP8266
roles use a separate text envelope around the same1,024-byte slot for diagnostics.
The Pico2 reference uses a bounded SWD mailbox around the same slot. The
existing electrical SPI/REQ/READY admission remains authoritative. This mission
does not claim that the new graphics worker is already a qualified CYD-to-S3
high-bandwidth SPI appliance.
