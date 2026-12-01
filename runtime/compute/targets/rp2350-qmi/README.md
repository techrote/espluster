# Rev-A CS0 PSRAM diagnostic

**Draft/HOLD. SRAM/SWD candidate, no physical evidence.** This target is for the
frozen static A-MEM electrical topology: native QMI CS0 directly connected to
APS6404L, with continuously valid shared 1.8 V QSPI_IOVDD/PSRAM supply. It never
toggles a power rail or an MT-A0 GPIO2/3 bus-switch/ARM control.

**Admission contract:** the renaissance tile-source correction removes the
inherited PR #16 switch/NAND circuit and native netlist checks verify the direct
QMI topology. Use that corrected, reviewed source and actual static A-MEM
population. The inherited PR #16/MT-A0 circuit is a different fixture. Source
validation does not establish power-up pad behaviour, rail integrity or a
physically assembled population; those remain first-article admission gates.

## Builds

Use Pico SDK a1438dff1d38bd9c65dbd693f0e5db4b9ae91779; CMake enforces the hash.

    cmake -S runtime/compute/targets/rp2350-qmi -B build/qmi-safe -G Ninja \
      -DPICO_SDK_PATH=/path/to/pinned/pico-sdk -DPICO_NO_PICOTOOL=1 \
      -DCM_QMI_EXPERIMENTAL=OFF
    cmake --build build/qmi-safe
    cmake -S runtime/compute/targets/rp2350-qmi -B build/qmi-experimental -G Ninja \
      -DPICO_SDK_PATH=/path/to/pinned/pico-sdk -DPICO_NO_PICOTOOL=1 \
      -DCM_QMI_EXPERIMENTAL=ON
    cmake --build build/qmi-experimental
    arm-none-eabi-size build/qmi-experimental/espl_qmi.elf
    arm-none-eabi-objdump -h build/qmi-experimental/espl_qmi.elf

Both are no-flash ELF images. An ordinary Pico 2 is **not this fixture**: its
fitted flash occupies CS0. The pico2 reference header supplies startup/clock
configuration only. No OTP, flash programming, USB/UART output, PSRAM
auto-detection, core1 launch, DMA channel or PIO state machine is enabled.

## First-article command sequence

Complete independent power/reset/SWD gates, exact part/population review and
scope verification of continuous 1.8 V before experimental access. Firmware
cannot undo ROM activity preceding SRAM execution. Verify actual pad levels;
register settings alone are not electrical evidence.

1. Load/run the safe ELF through the independently qualified SWD fixture.
   The qmi_mailbox symbol reports experimental=0, state=0. Only STATUS/STOP
   commands are accepted. Observe that QMI and Bank0 signals remain idle.
2. Begin a fresh controlled A-MEM session with the experimental ELF.
3. Set requested_hz=5000000, test_bytes=4096 and a recorded seed. Write
   arm_key=0x41524d31, population_key=0x414d454d, command=2, then
   command_seq=1 LAST. Resume freely if halted. Expect result0/state1 (ARMED).
4. Write command3, then sequence2. Probe resets the PSRAM and retains all eight
   EID bytes. Byte1 must be0x5d and byte2 bits7:5 must be2, matching the donor's
   KGD/density checks; these checks do not authenticate exact part/lot.
   Successful software state is2 (IDENTIFIED).
5. Write command4, then sequence3. Two address-dependent patterns destroy and
   verify the requested prefix, followed by512 scattered rechecks. Success is
   state3 (READY), verified_bytes=4096. Failure records address/expected/observed.
6. Record mailbox and independent rail/clock/CS evidence. Write command5,
   sequence4 to stop. Stop/fault is terminal for the initialized guard.
7. After small-prefix/scope acceptance, repeat with larger prefixes and finally
   test_bytes=8388608. Never expose8MiB based on a4KiB integrity test.

Command ids: STATUS1, ARM2, PROBE3, VERIFY4, STOP5. Sequence numbers strictly
increase and never wrap. Result0 means software command completion, result1
refusal/failure, result2 stopped/invalid sequence. State ids are in psram_guard.h.

The asynchronous abort_requested field is checked between mapped byte accesses;
it is not a hardware emergency inhibit. Never halt or single-step during
direct-mode reset/ID: software controls CS and a debugger halt can exceed the
maximum select interval. Observe freely running operations, then inspect state.

For a coherent snapshot read snapshot_begin, fields, snapshot_end and require
equal even values. Read both32-bit halves of byte counters in one accepted
snapshot. id[0] stores bytes0..3 little-endian; id[1] stores bytes4..7.

## Frequency sweep and containment

Candidate mapped requests are5,10,15,20,25MHz in separate controlled sessions.
The divisor is rounded up from configured system clock. nominal_hz is arithmetic,
never measured frequency. There is no automatic escalation.

Direct reset/ID keeps a separate at-most25MHz nominal divisor, including for a
5MHz mapped test. Arbitrarily slowing a long serial ID transaction can violate
PSRAM maximum CE assertion. Direct loops have a6us software deadline and mask
interrupts, but that does not establish real CS timing.

Mapped setup retains SPI command mode, uses0xeb quad-read/0x38 quad-write,
COOLDOWN=0, nonzero MAX_SELECT/minimum deselect, and the secure uncached,
untranslated window. The byte-oriented backend is an integrity diagnostic with
substantial command overhead, **not** the final fast PSRAM implementation.
Callbacks accept at most960 bytes and check a10ms software deadline. A hardware
fault preventing an access retiring cannot be preempted by a software timeout;
independent fixture reset/inhibit remains necessary.

A failure invalidates the entire verified prefix and isolates QMI pads. The
bank layer separately quarantines its local bank. Re-admit corrected hardware,
supply a higher bank epoch, and discard old handles before recovery.

## Integration boundary

cm_qmi_io supplies cm_psram callbacks. After explicit arm/probe/verification,
cm_psram_storage returns fr_storage and only the verified capacity.
fr_bank_init_backend reuses ESPL allocation/ownership/replay without casting
MMIO into ordinary-RAM fr_bank_init. One owner serializes access; core1, DMA
and other XIP aliases must not concurrently use this diagnostic setup.

This target does not automatically expose PSRAM to an S3. Integrated portable
service qualification uses ordinary host/SRAM backing until real electrical
admission and transport/PSRAM integration are complete.
