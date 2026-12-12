# Interconnect limits and offload crossover

**No new physical link throughput has been measured.** This report separates
arithmetic ceilings from encoded host-process measurements. Its negative result
is significant: the tested remote palette/copy/XOR operations are slower than
matched local execution even when their inputs are already resident. Residency
still removes a large fraction of the cost of repeatedly uploading everything.

## Native payload requirements

Decimal MB/s below means1,000,000 bytes/s. A native frame contains76,800 INDEX8
bytes or153,600 RGB565 bytes, excluding palette and framing.

| Native frame rate | INDEX8 MB/s | RGB565 MB/s |
|---:|---:|---:|
|20|1.536|3.072|
|30|2.304|4.608|
|40|3.072|6.144|
|60|4.608|9.216|

USB full-speed's12 Mbit/s is only1.5 MB/s of signalling before any protocol
overhead, so it cannot carry uncompressed native INDEX8 at20 FPS. A useful USB
appliance must exploit compressed/preloaded data, lower resolution, lower
cadence or compact resident commands. The current USB Serial/JTAG memory
application is a diagnostic transport; its usable bandwidth is unmeasured.

UART115200,8N1 carries at most11,520 bytes/s before application framing. The
existing binary request/reply uses two1,024-byte slots for at most960 useful
bytes. Its analytical payload ceiling is5,400 bytes/s. Uploading an INDEX8
frame and returning RGB565 therefore needs at least42.667 seconds of serial
characters, before allocation, palette upload, compute polling, CRC and other
commands. A faster kernel cannot recover this transfer cost.

The ESP8266 diagnostic envelope is slower: both slots are hexadecimal text,
each2,051 characters including prefix/newline. Useful payload is at most about
2.696 kB/s. Reading the612,762-byte fixture takes639 rounded block requests and
at least227.51 seconds of wire characters. That firmware is a useful integrity
and preload specimen, not a native cinematic stream server at its current baud.

## Existing SPI fabric costs matter

The inherited admitted stop-and-wait fabric requires at least two serialized
full-duplex1,024-byte transfers per960-byte operation: one request slot and one
reply retrieval slot. RX and TX happen together within a slot, but dependent
request/reply phases still serialize. Payload efficiency is at most
`960 / (2 × 1024) = 46.875%` before REQ/READY gaps, driver work or checksums.
This follows the retained [fabric investigation](https://github.com/techrote/espluster/issues/9),
not a new measurement or permission to increase the bus clock.

| Requested single-bit SPI clock | Raw wire MB/s | Existing stop/wait payload MB/s ceiling |
|---:|---:|---:|
|1 MHz|0.125|0.05859|
|10 MHz|1.250|0.58594|
|20 MHz|2.500|1.17188|
|40 MHz|5.000|2.34375|
|80 MHz|10.000|4.68750|

At40 MHz the current protocol cannot return fresh native RGB565 at20 FPS,
even ideally. INDEX8 at30 FPS leaves only about1.7% for every remaining cost.
At80 MHz RGB565 at30 FPS has the same narrow margin. Neither40 nor80 MHz is
physically admitted for the stock multi-board fabric by this mission; the
existing stock-fixture campaign begins at its authorized conservative clock.

Keeping the sequence compressed across the link and expanding beside the LCD
can halve or further reduce transport volume. On the240-frame authentic corpus,
INDEX8/LZ4 averages31,415.50 bytes/frame including sequence palettes: about
0.628 MB/s at20 FPS. That is a storage/transport model, not evidence that a
particular MCU can decode and present it at that cadence.

## Actual host crossover measurements

The experiment uses the same GCC14.2 `-O2` compilation level for the local C
kernel helper and the independent native C resident worker. Python independently
encodes real ESPL slots. Process startup and initial residency are recorded
separately. Inputs remain immutable; a reused destination stays mutable until
final publication. Exact byte readback occurs outside a checksum-only interval,
and all results are checked. The local integrity control uses the same bitwise
CRC algorithm as the service, avoiding a favourable unmatched CRC comparison.

The initial cohort contains225 measured samples and45 warm-ups across three
operations, five extents and five execution modes. Modes alternate over three
repeats. The confirmation cohort has the same counts. All are host observations;
no sample is relabelled as an MCU acceleration result.

Initial cohort median for native76,800-pixel work, milliseconds:

| Operation | Local kernel | Local + comparable CRC | Fresh upload, compute, publish, readback | Resident, checksum result | Resident + full readback |
|---|---:|---:|---:|---:|---:|
|Palette expansion|0.0384|1.4767|22.7449|3.7104|11.2243|
|RGB565-sized copy|0.00267|1.4991|26.4528|3.7287|11.0997|
|RGB565-sized XOR|0.0161|1.4684|44.6835|4.2163|13.1237|

Residency makes the checksum-result path about6.13×,7.09× and10.60× faster
than each corresponding fresh-transfer path in this cohort. It remains slower
than local+CRC, and much slower than the local transform alone. The confirmation
cohort also finds no crossover: resident palette/copy/XOR medians are
3.761/3.813/3.966 ms, versus1.873/1.453/1.450 ms for local+CRC. These separately
reported cohorts retain variability rather than selecting only faster samples.

The native worker advances four bounded compute quanta after each request.
Its checksum-only native jobs consequently use82/84/77 round trips, or about
168/172/158 kB of two-way slot bytes. Those counts describe this host adapter.
The S3 firmware steps work independently between arrivals, so its poll count
must be measured separately. A naive conversion of these host times or poll
counts into an S3 prediction would be invalid.

Source/input/binary hashes, compiler commands, setup costs, every raw timing,
wire-byte counts, verification and retained script snapshots accompany the
cohorts. See `runtime/graphics/tools/crossover_bench.py` and the published
evidence index. Local helper timing is separately reproducible with
`graphics_kernel_benchmark`; no peripheral or serial device is opened.

## Decision rule

For cold inputs, compare

`Tlocal` against
`Tcommand + Tin + Tremote + Tout + Tsynchronization`.

For already resident inputs, compare the same local work against
`Tcommand + Tremote + Tcompact-observation + Tsynchronization`, while reporting
the one-time upload and eventual readback/publication costs separately. Moving
work to a remote bank is useful only if the total relevant interval improves or
it frees a specifically valuable local resource. A lower isolated instruction
count is insufficient evidence.

The most promising resident operations are long-lived scene rendering,
compression near stored frames, repeated transforms of preloaded data, dirty
comparison and compact checksums/observations. Pure copies and a single palette
expansion with immediate full readback are poor offload candidates unless a
future measured link/processor combination changes the equation.

For overlapped playback, the steady interval cannot be less than the slowest
storage, decode/expand or LCD stage. Shared caches, memory buses, SPI controllers,
CPU ownership and queue gaps can make it greater. At80 MHz the ideal LCD payload
alone takes15.36 ms;60 FPS leaves1.307 ms for non-overlapped overhead. At40 MHz
the payload takes30.72 ms;30 FPS leaves2.613 ms. These margins motivate measured
overlap and prepared wire order, not a promise of either rate.

## Transport implementation matrix

| Path | This mission | What remains |
|---|---|---|
|Host pipes / real C workers|Implemented and measured|Not target emulation or a physical-link result|
|S3 UART0 binary ESPL|Compiled; finite exact-identity probe supplied|Connector identity, board lease, throughput and physical execution|
|S3 USB Serial/JTAG memory blocks|Compiled; bounded SDK driver use audited|Measured useful payload, USB context and board execution|
|ESP8266 UART hex ESPL|Compiled SRAM predecessor; final16-frame build gate|Current transport is too slow for cinematic streaming|
|Existing SPI REQ/READY fabric|Preserved and source-reviewed|Graphics consumer binding and all existing electrical admission|
|RP2350 SWD mailbox reference|Compiled stock Pico2 RAM-load target|Authorized SWD run and measured kernel resource use|
|Wider SPI / I²S / parallel / RP PIO bulk|Analytical research interfaces|Explicit pin/peripheral design, implementation and physical qualification|
|Wi-Fi UDP / ESP-NOW|Deferred|Framed jobs, loss recovery, radio authorization and actual contention measurements|

No new interface bypasses shared-MISO isolation, reset ownership, reserved
flash/PSRAM pins or the permanent issue #29 register. Remote banks retain
explicit addresses, handles, transfers, generations and ownership; they are not
cache-coherent shared memory.
