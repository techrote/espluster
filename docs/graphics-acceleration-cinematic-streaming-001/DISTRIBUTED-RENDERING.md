# Distributed sequence preparation

**Experimental / Draft / HOLD.** This mission provides an actual source-pinned
host parallel-rendering experiment, real encoded-RPC resident workers and a
bounded coordinator state machine. There are no physical multi-S3 speedup
measurements. The analytical scheduler model, host process timings and compiled
S3 firmware are separate evidence classes.

## Three independently testable layers

| Layer | Implementation | Evidence and boundary |
|---|---|---|
| Complete-frame generation | `corpus/capture_corpus.cpp` and `tools/render_parallel.py` | Actual independent scalar renderer processes, frame hashes and out-of-order collection; host only |
| Resident graphics appliance | `targets/native-worker.c`, `tools/fabric_client.py`, S3 accelerator target | Real 1024-byte ESPL framing, bank objects, RG01 jobs, CRC publication; host pipes and compiled finite UART target |
| Job scheduling and publication | `scheduler/include/gfx_scheduler.h`, `src/gfx_scheduler.c` | Allocation-free C scheduler with generation fences, bounded retries and fault tests; caller supplies transport/storage |

These layers deliberately have explicit integration boundaries. The complete
camera renderer is not yet installed as a CM wire kernel in S3 firmware. The
S3 worker currently executes graphics transformations and resident publication.
The host coordinator demonstrates independent frame rendering; its process
launch is not misrepresented as a physical S3 cluster or as transparent remote
memory.

## Scheduler contract

Each task carries a unique job identity, frame index, operation kind, pixel
format/encoding, rectangle, exact expected byte extent, decoded CRC32 and Q16
camera fields. The sequence supplies scene generation, palette generation,
cancellation generation and a 64-bit sequence ID. Completion tickets add a
worker identity, worker epoch and bounded attempt number. The immutable output
reference contains explicit bank/owner identity, bank epoch, handle ID and
handle generation. There is no cache-coherent shared address space.

The admitted task kinds are complete frame, strip, tile, compression and palette
conversion. Initial admission checks unique IDs, current format/codec ranges,
raw byte extents, bounds, non-overlapping rectangles and exact coverage of every
required frame. A failed plan does not partially overwrite the previous state.
For full frames, the expected job checksum must equal the expected sequence
frame checksum. Strip/tile checksum and full-frame checksum are separate.

Dispatch selects higher priority first and earlier frame index for ties. There
are at most eight workers and eight attempts per task, and leases are finite
with a maximum of 60 seconds. Caller time is a monotonic 64-bit microsecond
value; backwards time and deadline overflow are rejected. The default state
capacity is 512 jobs and 512 frames, occupying **80,768 bytes** on the measured
host ABI. `GXS_MAX_JOBS` and `GXS_MAX_FRAMES` can reduce this static footprint;
all participants must compile the same configuration. This coordinator state
is not assumed to fit a classic CYD's stack.

Results can arrive in any order. Acceptance requires a live exact ticket,
current generation/epoch, an unexpired lease, the correct extent and CRC, and a
validated immutable output reference. Duplicate completions do not increase
progress. Stale generations, worker attempts and late replies do not publish.
The transport/adapter must establish the trusted facts represented by
`immutable` and the checksum; the scheduler's struct is not a cryptographic
authentication boundary.

Full-frame results commit automatically after validation. Strip/tile jobs must
all complete before an external assembler verifies the reconstructed full
frame's CRC and supplies its immutable handle through `gxs_commit_frame`.
`gxs_ordered_frame` returns handles only when **every required frame is
committed**. No sequence is exposed as complete merely because its first frame
or a high percentage of work has arrived.

### Failure and retirement

A timeout or corrupt completion quarantines that worker and requeues within the
attempt budget. Exhaustion breaks the sequence. Recovery requires a strictly
newer worker epoch plus external confirmation that the old work has actually
retired. A timeout alone is not proof of DMA retirement.

Explicit worker loss also invalidates already completed resident outputs held
by that worker, including a previously complete sequence. Those jobs are
requeued subject to the same attempt budget. This prevents publication of a
sequence containing handles into a dead bank. Results independently copied to a
surviving bank must be represented by separately verified handles; persistence
is never assumed.

Cancellation fences the sequence and active workers. It does not free memory,
cancel physical DMA or manufacture a safe reuse point. The caller retains any
existing DMA borrow until retirement or quarantines it according to the
resident/display lifecycle. Scene or palette changes require a fresh sequence
generation; old results cannot be relabelled into the new sequence.

The host test now passes **1,028 checks**. Adverse cases include missing frames,
overlapping/holey plans, unsupported formats, incorrect raw extents, duplicate
jobs/results, wrong scene/palette/cancellation generation, old attempts,
backwards clocks, expiry, worker loss, corrupted CRC/extent, bounded exhaustion,
cancellation and loss of already committed resident output. Deliberate faults
are required to be rejected; the suite is not solely a happy-path simulation.

## Actual parallel rendering experiment

The renderer adapter accepts `FRAME_START FRAME_STEP` after its ordinary
arguments. Worker `i` of `N` renders global frame indices `i, i+N, i+2N, ...`.
Camera state and timestamp use the global frame count, so partitioning does not
alter the trajectory. Each worker has its own renderer state and output folder.
The coordinator collects completion out of order, validates per-frame size,
76,800 native samples, palette identity, body-clear pose, timestamp, camera,
scene identity and exact reference SHA256, and publishes only a complete set.

`tools/render_parallel.py` was run for Crystal Run curved movement, one second,
20 frames, 1/2/4/8 processes, three runs per worker count, alternating count
order. The actual host results in `build/parallel-render/results.json` and
`raw-runs.csv` were:

| Host renderer processes | Median complete preparation | Speedup over one process | Parallel efficiency |
|---:|---:|---:|---:|
| 1 | 402.518 ms | 1.000× | 100.0% |
| 2 | 203.499 ms | 1.978× | 98.9% |
| 4 | 111.520 ms | 3.609× | 90.2% |
| 8 | 73.115 ms | 5.505× | 68.8% |

Every completed result matched the single-process reference. The real assembler
also detected deliberately injected duplicate, missing and corrupt completion
sets. All slow runs remain in the raw evidence. Process setup, collection,
validation and local file output are included; these are not pure renderer
kernel timings. The container's CPU scheduling, caches and filesystem differ
from ESP32-S3, and no target speedup is inferred. Falling efficiency at eight
processes already illustrates why processor count alone is not a useful scaling
claim.

Reproduce after generating the corpus build:

```sh
python runtime/graphics/tools/render_parallel.py \
  --capture build/corpus-staged/build/capture-crystal-run \
  --scene crystal-run --motion curve --seconds 1 --fps 20 \
  --workers 1 2 4 8 --runs 3 --output build/parallel-render
```

The scheduler's separate deterministic model assigns synthetic costs
`1000 + (frame_index*137)%1200` microseconds to 64 jobs. Its model makespans are
101,392 / 51,090 / 25,771 / 13,379 microseconds for 1/2/4/8 workers. These values
are only state-machine/model outputs. They are neither the host measurements
above nor physical estimates.

## Encoded resident worker and offload path

`graphics_native_worker` is built by `runtime/graphics/CMakeLists.txt`. Each
process owns a distinct memory bank and the unchanged encoded service framing.
stdin/stdout carry exactly one 1024-byte slot per transaction; diagnostics go to
stderr. Windows explicitly selects binary mode and refuses failure, preserving
CR/LF and 0x1a payload bytes. Invalid or truncated slots fail closed.

The CLI accepts `--bank-id`, `--owner-id`, `--client-epoch`, `--bank-epoch` and
`--capacity`. Defaults are for isolated host process models only. Four bounded
service quanta run between transactions; completion remains asynchronous and
must be polled. The internal logical clock is for deterministic service
progress, not performance measurement. Controllers measure elapsed wall time
independently and apply finite process/request deadlines.

The independent Python client validates each reply's CRC, identity, bank epoch,
sequence, acknowledgment, declared length and operation result. Exact replay
uses the original request sequence. An unresolved mutation is not followed by
speculative frees. `expand_frame` uploads an exact palette, publishes it,
uploads indices, submits palette expansion, polls, verifies the output CRC,
publishes the result and reads back exact reference bytes. It supports whole
frames or selected strips; strips allow the small 64 KiB S3 baseline bank to
participate without pretending it can hold a native raw frame plus inputs.

The S3 UART worker accepts the same slots after explicit finite arming. Its
115200 baseline is useful for validation and resident control, not an admitted
native full-frame video link. SPI remains the inherited electrically gated
fabric path; no shared-MISO, REQ/READY or reset qualification is bypassed.

## Research conclusions and next gates

Complete-frame parallelism is the strongest initial scheduling unit because
camera poses are independent and workers do not exchange intermediate raster
state. Strip/tile decomposition is useful for small banks and latency control,
but adds transfer/addressing overhead, assembly state and a full-frame integrity
gate. It is implemented as a scheduling/assembly contract and independently
tested; a physical multi-board renderer is still a subsequent programme task.

The most promising offload sequence keeps a scene, palette, compressed data or
working frame resident and returns a compact handle/checksum or a final display
stream. Sending an entire frame out for a cheap copy/swap and returning the
entire frame pays two bulk transfers and may be slower than local execution.
The physical crossover must include command submission, both data directions,
kernel execution, synchronisation and coordinator cost.

Priority fields, immutable sequence identity and cancellation generations are
groundwork for likely-destination rendering and speculative caches. The lab
does not implement a full navigation planner, cache replacement policy,
persistent scene distribution or eight-board optical playback. Follow-up work
should first qualify one S3 worker, then two, with matched resident/nonresident
inputs, exact outputs, finite loss/cancellation tests and raw preparation times.
