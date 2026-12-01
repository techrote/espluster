# RP2350 target resource evidence

These values come from successful Actions run
[46550328502](https://github.com/techrote/espluster/actions/runs/46550328502)
at source commit
[f6a86ba6070b74a13deaf4f1ce83435d98ea34f7](https://github.com/techrote/espluster/commit/f6a86ba6070b74a13deaf4f1ce83435d98ea34f7).
This snapshot precedes later cancellation changes; final-head CI must rebuild
before these figures are presented as current. The machine-readable
[target resource record](target-resources-run46550328502.json) includes exact
job IDs, artifact SHA-256 digests and allocated-section addresses.

All five builds used pinned Pico SDK
a1438dff1d38bd9c65dbd693f0e5db4b9ae91779 and GNU arm-none-eabi C compiler
13.2.1 for rp2350-arm-s. They are no-flash SRAM/SWD images. These are linker
results, not measurements from a board.

| Variant | GNU size text | Data | BSS | All static allocated sections | Aggregate unclaimed after additional 16KiB budget |
|---|---:|---:|---:|---:|---:|
| QMI safe | 10,060 | 216 | 644 | 10,920 | 505,176 |
| QMI experimental | 12,480 | 216 | 644 | 13,340 | 502,756 |
| Transport diagnostic | 18,432 | 2,252 | 4,908 | 25,592 | 490,504 |
| Machine safe | 21,912 | 328 | 18,324 | 40,564 | 475,532 |
| Machine experimental | 41,672 | 328 | 75,476 | 117,476 | 398,620 |

All table values are bytes. The total SRAM accounting base is 532,480 bytes
(520KiB). The resource checker verified every nonempty ALLOC section lies
within the RP2350 SRAM address range. It then subtracts an additional 16,384
bytes as planning headroom.

## Interpretation

Each image already contains a 2,048-byte .heap section and a 2,048-byte
.stack_dummy section. They are included in the static totals. In these ELFs,
GNU size classifies those linker sections within its text total: that column
is therefore neither pure instruction bytes nor a flash-consumption number.

The extra 16KiB is an arithmetic budget check. It does not configure a 16KiB
runtime stack, reserve a new linker section, establish one contiguous free
block or prove stack safety. The section report does not establish actual
stack/heap high-water. The JSON records those measurements as null.

The experimental machine links more code and static storage because the arm
path retains memory/service/transport state and its 32KiB SRAM-bank candidate.
The safe variant's linker removes unreachable experimental code/state. The
difference is code-generation evidence only.

The source uses fixed arrays, bounded queues, declared spans and foreground
serialization. Later first-article work must still inspect stack headroom
under actual interrupt/call paths and validate all DMA/PIO/pin allocations.
No electrical, PSRAM, throughput, latency or sustained-workload pass follows
from these numbers.
