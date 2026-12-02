# S3 resident-compute client

Draft/HOLD: real ESP-IDF5.4.2 SPI2 slave candidate; physical interoperation
untested. Uses only internal S3 RAM and no fabric drive before matched explicit
IDENTC/ARMC. It retains TRANSPORT-003 one-descriptor ownership, READY callback,
extra guard word, exact length, bounded waits and terminal quarantine.

Default CRC workload: ALLOC4096, WRITE deterministic data once, eight CM_CRC jobs on the
resident object, bounded POLL and RELEASE, READ256 verification, FREE and
STATUS. Capability/version/bank/epoch/healthy-armed/kernel checks precede work.
STATUS is global, so other clients may own objects. The isolated host harness
also checks zero allocations after drain. CRC oracle is7a55dd55 from Python
zlib. This proves protocol/integrity behavior, not remote-CRC acceleration.

Build using pinned ESP-IDF5.4.2 and CM_SOURCE_SHA set to exact source. Preserve
binary hashes and idf.py size. Do not mix with predecessor ARM3 firmware.

Later console grammar:
~~~
IDENTC <fresh16lowercasehex>
ARMC <same-token> CLIENT_ID BANK_ID CLIENT_EPOCH BANK_EPOCH
~~~
IDs/epochs are nonzero decimal; IDs16-bit, epochs32-bit. Match the RP binding:
T0 bank101 clients1/2; T1 bank102 clients3/4. Fresh epochs come from external
durable authority, not this firmware. Arm S3 first after actual fixture approval.

Candidate silicon GPIO numbers: CS10 MOSI11 SCK12 MISO13 REQ4 READY5 STOP6 DONE7.
Actual SuperMini exposure/electrical suitability remains an owner gate. RP
drives REQ; S3 raises READY only after descriptor setup. First request may wait
five minutes for deliberate SWD setup; run bound ten minutes, descriptor bound
five seconds, reply retries and job polling bounded. The client ignores only
byte-exact duplicates of its previous accepted reply while a new request is
pending. Lost requests use exact sequence replay.

COMPUTE_RESULT reports source, epochs, slots, operations, retries, CRC and
target timers, always physical_admission=false. Scope/electrical evidence is
separate. No automatic reset, rearm, reconnect or DMA ownership recycling.

## Bounded transport-duration variant

The default remains eight CRC jobs. Configure an explicit finite count with
`idf.py -DCM_CLIENT_CRC_REPEATS=128 build`; values 1 through 512 are accepted.
The source and image manifest must record this setting. COMPUTE_ID and
COMPUTE_RESULT expose crc_repeats_requested, and the final result also reports
the completed crc_repeats. The ten-minute run limit, five-second descriptor
limit, per-operation retry bounds and no-rearm policy remain unchanged.

128 or 512 resident CRC jobs provide a longer continuous integrity witness
without repeated uploads or automatic reset. A chosen count does not guarantee
a chosen duration or completion at an unqualified clock. Record actual slots,
elapsed time, independent clock evidence and counter deltas. A timeout remains
a fault; it must never be converted to a throughput result. This variant is
still a CRC workload, so P6 requires a separate representative domain workload.

The portable harness exercises both 128 and 512 jobs, cached replies and a
lost submission response, and rejects zero or more than 512 repetitions.

## Executable persistent-FIR mode

Build the fixed P6 workload with `idf.py -DCM_CLIENT_WORKLOAD=FIR build`.
The default is `CM_CLIENT_WORKLOAD=CRC`; use distinct build directories/artifact
names and retain the selected setting with the binary hash. The same explicit
IDENTC/ARMC grammar, GPIO roles, DMA ownership, guard word, timeouts and terminal
stop behavior apply to both modes.

FIR mode allocates source 7,680 bytes, destination 7,680, history 136 and
coefficients 128. The four objects occupy 15,872 bytes after page rounding.
The 32 KiB SRAM bank fits; a PSRAM bank must expose a verified prefix of at
least 16 KiB. Input and coefficients are uploaded once and history zeroed once.
Eight 3,840-sample, 64-tap CM_FIR_Q15 jobs reuse that history. Each job is polled
to DONE, all 7,680 output bytes are read and checked locally against an
independent CRC, and the terminal ticket is released before the next job.
The final 136-byte history is checked byte-for-byte and by CRC. All four
objects are freed only after successful verification, followed by global STATUS.

Independent references: input CRC a899490d; coefficients 61e47496; first output
51e766e9; warmed outputs 2–8 e134fe8a; final history 5f23ec37. Resetting history
between jobs makes the second output fail even though the eventual final
history can look correct. The eight jobs account for 1,966,080 mathematical
MACs, 63,552 checked bank-read bytes and 78,848 checked bank-write bytes.
These counts are not physical PSRAM bus transactions or measured acceleration.

COMPUTE_ID, COMPUTE_ARMED and COMPUTE_RESULT identify workload FIR_Q15. Results
include requested/completed/released jobs, every output CRC, verified history,
allocation/free counts and kernel counters. The same records identify CRC
mode explicitly. The portable FIR client retains only bounded frame/staging
buffers; it generates the input chunk by chunk and streams verification reads.

On any unexpected status, unknown result, timeout or integrity failure, the
client stops. It does not issue speculative FREE/retry under a new sequence.
The RP's terminal owner-cancellation path handles active work; explicit reset
and fresh authority epochs reclaim remaining owner state. A failed run must
never be labelled clean because another client remains operational.

The actual-service host harness covers both cached-reply behaviors, lost
submission replies, exact input/coefficients-once accounting, successful
four-object retirement, and deliberate history reset before job two.

### RESIDENT candidate (Draft/HOLD)
Select `-DCM_CLIENT_WORKLOAD=RESIDENT` to build the shared two-job CA_WORLD client. It retains a 64×64 toroidal world between jobs, observes CRCs 7c92d0f5 and a045b652, reads back the final world and retires allocations/tickets. Existing ARMC, pins and physical defaults are unchanged. This is build-only and not accepted by the prior FIR-specific P6 validator. Physical execution requires separate owner admission.
