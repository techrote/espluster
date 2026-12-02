# Resident memory and bounded dual-bank handoff

This directory supplies the PSRAM admission/integrity guard, backend regression
tests and a small manual coordination model. The allocator, objects, epochs and
replay cache remain the existing fabric bank implementation.

## Handoff model

test_dual_bank.c instantiates two banks, two separately authorized client
sessions and the existing bounded fr_router. It uses ordinary READ/WRITE
frames and a single 960-byte staging block. There is no new peer wire command,
remote pointer, shared allocator, DMA driver or cross-bank atomic primitive.

The source owner is held quiescent through the bank admission callback. Attempts
to mutate/free its objects are refused while the source read lease is held.
Trusted local kernels must obey the same owner serialization; the local bridge
deliberately bypasses wire admission. The destination handle is private and
provisional until the coordinator publishes its explicit identity.

The host coordinator performs these steps:

1. Allocate the destination under its own client's ownership.
2. READ a bounded source span and WRITE that span to the destination.
3. Read back the entire destination and compare its streaming CRC with the
   expected source CRC. Corruption is injected before wire-frame encoding, so
   a correct transport CRC alone cannot hide an incorrect transferred dataset.
4. Revalidate source/destination bank epochs, client epochs, object generations
   and extents before publishing the destination reference.
5. Retain the source until a distinct retirement step rechecks those identities.
   A destination reset between publication and retirement preserves the source.

A failed or cancelled transfer drops only the provisional destination at its
captured epoch/generation. It never frees a numerically identical object that
belongs to a newer bank epoch. A late reply after simulated peer timeout is
drained and accepted before cleanup, so the client does not silently reuse an
unresolved sequence number.

This is serialized host coordination, not a distributed atomic-commit claim.
The simulated router has no DMA; a real transport must independently prove its
buffers and bus are drained. A committed destination is volatile. Loss after
source retirement loses that copy unless an application retains another
checkpoint. CRC detects the injected integrity faults; it is not authentication.

## Deterministic scenarios

| Scenario | Required result |
|---|---|
| Ordinary transfer | Publish verified destination, then explicitly retire source |
| Queue full | Reject overwrite of occupied cell; another client completes STATUS; transfer resumes |
| Corrupt application chunk with valid wire CRC | End-to-end readback rejects destination; source preserved |
| Peer stall after destination WRITE executes | Drain late result; discard provisional destination; source preserved |
| Destination reset during copy | Reject old bank epoch; preserve source |
| Destination reset after readback, before publication | Revalidation refuses commit |
| Destination reset after publication, before retirement | Withdraw stale output reference and preserve source |

Reset cases deliberately allocate the same numeric handle/generation in the
new bank epoch and prove the old cleanup descriptor cannot free it.

## Movement cost, not a speed result

The ordinary model transfers a 4,097-byte dataset in five 960-byte-or-smaller
chunks. Source read, destination write and complete destination readback use
15 request/reply pairs. At the existing fixed 1,024-byte slot size this is
30,720 wire bytes, excluding initial source upload, object allocation and any
physical-link handshakes. The queue-pressure scenario adds one independent
STATUS pair for 32,768 bytes. The staging block remains 960 bytes.

No duration or throughput is measured. The numbers expose why repeatedly
moving whole working sets between RPs is unattractive. Persistent local state,
compact halo messages or a reducing pipeline can amortize this one-time
placement cost. A production handoff may select a cheaper integrity protocol
after defining its fault model; this test chooses complete readback explicitly.

## Validation

The standalone model compiled with -Wall -Wextra -Wpedantic -Werror and passed
AddressSanitizer plus UndefinedBehaviorSanitizer with 2,264 assertions.
LeakSanitizer was disabled for the executor's ptrace environment. Integration
CI must rerun the actual committed source.

The CMake target is compute_dual_bank_tests and the CTest name is
compute_dual_bank. No board, PSRAM, PIO, DMA or S3 interoperability evidence is
created by this host result.
