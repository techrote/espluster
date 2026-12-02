# Dual-RP compute transport candidate

**Draft/HOLD. Source, host-model and target-build evidence only.** No physical
electrical, DMA, S3 interoperability, timing, PSRAM or throughput qualification
is implied. The predecessor ESPL v0 1024-byte slot, 960-byte memory-operation
payload, RP clock-master/S3 slave orientation and external epoch authority are
retained. Transport never presents remote memory as a shared pointer.

## Why PIO fits these pins

Rev-A assigns W0 SCK/MOSI/MISO to GP4/6/7 and W1 to GP12/14/15. The hardware SPI
functions instead assign GP4/12 RX, GP6/14 SCK and GP7/15 TX. Reusing the
predecessor hardware-SPI driver on the existing map would be incorrect.
Fixed-count PIO preserves the present topology and removes CPU edge timing.
Reassigning those net functions before layout is an alternative if hardware
SPI is preferred; this candidate does not require it.

Primary references: [RP2350 datasheet](https://pip-assets.raspberrypi.com/categories/1214-rp2350/documents/RP-008373-DS-4-rp2350-datasheet.pdf),
[Pico SDK2.2.0 PIO API](https://github.com/raspberrypi/pico-sdk/blob/2.2.0/src/rp2_common/hardware_pio/include/hardware/pio.h)
and [official PIO SPI example](https://github.com/raspberrypi/pico-examples/blob/master/pio/spi/spi.pio).
This implementation adds its own exact-bit-count and relative completion IRQ.

## Pin ownership and resources

| Port | RP outputs after arm | RP inputs |
|---|---|---|
| Worker0 | GP4 SCK, GP5 CS, GP6 MOSI, GP8 REQ, GP10 STOP | GP7 MISO, GP9 READY, GP11 DONE |
| Worker1 | GP12 SCK, GP13 CS, GP14 MOSI, GP16 REQ, GP18 STOP | GP15 MISO, GP17 READY, GP19 DONE |
| T0 peer | GP20 TX, GP22 CLK | GP21 RX, GP23 READY |
| T1 peer | GP20 TX, GP23 READY | GP21 RX, GP22 CLK |

REQ is an RP output. The earlier input labels conflict with the retained
handshake. Peer clock and READY ownership are fixed, not dynamically negotiated.
Management GP24/25 use UART1 TX/RX. Constructing a portable link never drives a
pin; hardware open requires explicit arm, fresh nonzero epochs and independently
admitted fixture/isolation/reference/idle bias.

Two worker ports use PIO0, one SM and two DMA channels each. The separate peer
candidate uses one PIO1 SM and two DMA channels. Maximum per RP: six DMA
channels, three SMs and 12,288 bytes of aligned staging. Worker program copies
use16 PIO0 words; T0 peer8 PIO1 words or T1 peer13. Actual linker usage is recorded
by target builds. Integrated machine currently enables the two worker ports;
peer remains a separate structural/diagnostic prototype.

## Descriptor pipeline and faults

Two TX/RX pairs per link follow FREE -> CPU -> QUEUED -> DMA -> RELEASE ->
COMPLETE -> FREE. Only one pair may be in DMA/RELEASE. The other may be prepared
by the single owning CPU between bounded compute slices. There is no unbounded
queue or claimed multi-frame wire window.

Both DMA counts, no AHB error, empty FIFOs and the final PIO IRQ are required.
TX DMA completion alone does not establish that the final wire bit has left.
The service cannot read RX until release returns ownership. The driver operates
directly on aligned SRAM descriptor buffers; no internal copying or direct PSRAM
DMA is used. Local memory movement remains owned by the admitted bank backend.

Queued cancellation has no remote effect. In-flight cancellation reports
cancel_uncertain and cannot undo a remotely accepted operation. DMA, length,
timeout or release ambiguity quarantines that link, parks its state machine,
retains the active descriptor and never aborts/frees/recycles unresolved DMA.
No whole PIO/DMA reset disrupts another local port. Local queues have separate
epochs, generation tickets and bounded fair selection. Generation/order
exhaustion never wraps. Counters cover bytes, transactions, queue occupancy,
queue/DMA/release wait, cancellation, expiry and faults; increments saturate.

The API is single-owner. A future second core must receive explicit ownership
through bounded queues/barriers rather than concurrently call the service.

## Worker transfer

RP raises REQ with CS inactive. S3 loads one descriptor and raises READY from
post_setup_cb. RP clocks exactly8192 bits, raises CS and lowers REQ. S3 validates
the independent exact8192-bit trans_len, observes release, processes the slot
and lowers READY. An extra S3 guard word prevents overlong descriptor saturation
from masquerading as an exact frame. DONE is set before final READY-low; the
integrated server inspects DONE after returned ownership and does not send a
new request.

PIO uses five SM clocks per bit, three low and two high. Divider rounding never
exceeds the requested ceiling. Software accepts100kHz–10MHz worker settings;
start later physical work at100kHz. These are unadmitted requested profiles.

## Four-wire peer

T1 arms RX/TX DMA and PIO, drives the first bit and waits for rising CLK before
raising READY. T0 clocks8192 payload bits. T1 verifies completion then lowers
READY. T0 observes that low phase and emits one additional ACK clock outside the
payload. T1's PIO explicitly waits for the ACK before rearming READY.

This closes the missing-READY-low edge race when CPU poll intervals differ.
The master tolerates READY-low after its complete-wire witness because T1 can
process completion before T0 polls. Before that witness READY-low is a fault.
No speculative resynchronization clocks follow an error. The peer request
ceiling is1MHz, not an admitted rate. GPIO input synchronization, setup/hold,
duty cycle and ACK still require scope evidence.

The peer carries complete frames; CRC, source/destination, epochs and object
ownership remain service concerns. Its driver is not an implemented
cross-bank migration or automatic halo scheduler.

## Protocol cost

A memory operation normally needs a request slot and a reply slot:2048
byte-times for at most960 useful bytes, at most46.875% ideal useful/raw-clock
efficiency before READY, CPU and polling overhead. Four64-byte halo payloads
are not256 byte-times on this protocol. Explicit READ and WRITE across banks
can need four slots per row. Small streamed kernels can lose to local S3 work
even if their arithmetic is fast. Resident state and coarse jobs must amortize
submission, polling, completion and optional peer traffic.

The S3 resident-CRC demo is an integrity witness, not an acceleration claim:
4096 bytes uploaded once, eight resident CRC jobs, readback/free/status.
Complete-slot accounting matters more than its32KiB of resident CRC reads.

## Software checks and later first article

The native ownership harness covers750 fair completions, stale tickets, queue
bounds, cancellation, wrong lengths, late completion, clock reversal, retained
buffers, generation exhaustion and per-port isolation. The PIO-source test
interprets the checked-in programs with idealized DMA and two-cycle input
delay. Five scenarios include a full1024-byte exchange, slow independent CPU
polling and exactly8193 rising edges including the ACK. It is not an emulator,
setup/hold proof or measured speed.

The same portable S3 client is compiled for IDF and native tests against the
actual compute service. Tests cover clear-on-idle predecessor behavior,
persistent cached replies, exact replay, one lost SUBMIT reply, capability
admission, malformed frames and stale epochs. Only exact bytes of the previous
accepted response may be ignored while a new request is pending.

Later record source/binary hashes, identities/epochs, population, common
reference, isolation and idle levels before any arm. Scope worker CS/SCK,
MOSI/MISO, REQ/READY; verify8192 clocks and both independent completion logs.
For peer, scope8192 payload clocks, READY-low, one ACK, then delayed polling and
stopped-endpoint faults. Require local worker continuity while peer is
quarantined. Advance clocks only after integrity and recovery evidence.
