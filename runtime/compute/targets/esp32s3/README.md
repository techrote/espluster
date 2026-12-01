# S3 resident-compute client

Draft/HOLD: real ESP-IDF5.4.2 SPI2 slave candidate; physical interoperation
untested. Uses only internal S3 RAM and no fabric drive before matched explicit
IDENTC/ARMC. It retains TRANSPORT-003 one-descriptor ownership, READY callback,
extra guard word, exact length, bounded waits and terminal quarantine.

Workload: ALLOC4096, WRITE deterministic data once, eight CM_CRC jobs on the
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
