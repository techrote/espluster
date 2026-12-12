# Dedicated ESP32-S3 graphics accelerator — Draft/HOLD

This compute-only firmware exposes the existing ESPL resident-compute service
with opt-in RG01 graphics kernels, plus a finite local kernel benchmark. It does
not need a display. It performs no automatic job or hardware campaign.

## Conditional board profile

The default is ESP32-S3, CPU 240 MHz, 4 MiB DIO flash at 40 MHz, UART0 at 115200,
64 KiB internal resident bank, no PSRAM allocation and no radio. This is a
conditional compile profile, not identification of every board sold as a
SuperMini. Confirm chip, flash wiring/capacity, UART connector and shared board
lease before any later owner-authorised physical operation. USB Serial/JTAG
console is not the same transport as this target's default UART0 FIFO adapter.

The project never remaps UART pins or installs a UART driver. It uses the
already configured SDK console peripheral through a single-owner finite HAL
adapter. Target ABI/context assumptions are pinned to ESP-IDF **v5.5.1**.
Inherited ESPluster electrical, reset and external durable-epoch authority
requirements remain applicable.

## Build only

From this directory, in a selected ESP-IDF v5.5.1 environment:

```sh
idf.py -B build-portable -DIDF_TARGET=esp32s3 \
  -DSDKCONFIG=build-portable/sdkconfig \
  -DGFX_SOURCE_SHA=<exact-source-commit> build
```

The optional vector candidate must have a separate output/configuration:

```sh
idf.py -B build-pie -DIDF_TARGET=esp32s3 \
  -DSDKCONFIG=build-pie/sdkconfig \
  "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.pie" \
  -DGFX_SOURCE_SHA=<exact-source-commit> build
```

The `<exact-source-commit>` token is a placeholder to replace, not a shell
literal. The root lab build tool records resolved SDK/configuration identities
and hashes. No flashing command is part of this cloud research workflow.

`CONFIG_GFX_BANK_PSRAM` is separately conditional on an identified board's
supported PSRAM configuration. Enabling the PIE profile does not enable PSRAM
or experimental clocks. The default 64 KiB bank fits strip operations rather
than a 153,600-byte full frame plus inputs.

The separate `sdkconfig.quad40` overlay selects 40 MHz quad PSRAM, the pinned
memory lab's allocator reserve settings, and a 1 MiB PSRAM resident bank. It is
conditional on identified FH4R2 Matrix / RH2 GEEK populations with 2 MiB quad
PSRAM and compatible flash, plus an admitted UART0 connection. A full native
INDEX8 input, 512-byte palette and RGB565 output fit this bank; the remaining
nominal PSRAM is not claimed to be entirely free after SDK allocations.
Use a separate build/configuration directory and
`"-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.quad40"`, with
`-DGFX_ACCEL_PROFILE=s3-accelerator-quad40`, for this source-build candidate.
The arm operation still refuses failed allocation. Physical memory integrity
and whole-frame offload performance remain unmeasured.

## Future owner-authorised console workflow

The initial menu accepts only bounded printable command lines. Obtain a fresh
run token and actual identities from the campaign controller:

```text
IDENTG <16-lowercase-hex-token>
BENCHG <token> <repeat-count-1-through-100>
ARMG <token> <owner-id> <bank-id> <fresh-client-epoch> <fresh-bank-epoch> <run-ms>
```

`IDENTG` reports source identity, target/SDK/clock profile, available memory and
whether the isolated PIE candidate was compiled. It does not claim physical
admission. BENCH and ARM execute 1,024 finite canary/alignment/tail/copy/XOR
self-test cases first. These self-tests have been compiled, not physically run
as part of the cloud mission.

`BENCHG` records operation IDs 0 palette expansion, 1 byteswap, 2 XOR, 3 blend,
4 CRC32 and 5 copy. Each sample contains 32 calls and is tagged candidate/control,
size, repeat, elapsed target microseconds, exactness, CRC, minimum heap and stack
high-water. Candidate/control order alternates. Copy's control is normal SDK
`memcpy`. Sample loss aborts the run as inconclusive. Logging outside the timed
region can still affect caches and task scheduling; compare matched runs and
retain raw samples.

`ARMG` requires nonzero distinct owner/bank IDs, fresh nonzero epochs from the
external durable authority and 1,000–600,000 milliseconds duration. Firmware
permits one bank-allocation/arm attempt per boot, preventing volatile handle
generation reuse under the same epoch after ordinary session stop. It does not
generate persistent epochs or reset the board for the caller.

After `GFX_BINARY_READY`, the link carries existing fixed 1,024-byte ESPL slots.
The worker verifies slot CRC, source and destination and uses the unchanged
resident service. No other diagnostic text is emitted while binary service is
active. Replies, partial receives and the arm session have finite deadlines.
At the end, service work is cancelled before its bank is released; this target
uses no DMA references into resident data. The controller must treat a missing
reply as unresolved until exact replay or session retirement, never allocate a
replacement epoch locally to hide uncertainty.

UART115200 is a low-bandwidth qualification/control baseline. It is not a claim
of cinematic bulk throughput. Native USB, SPI and wireless transports require
their own admitted profiles and measured adapters.

## Vector profile qualification

The opt-in assembly handles aligned16-byte copy/XOR blocks only. Scalar code
handles unaligned inputs, tails and overlapping copy. Q0–Q2 are caller-saved and
the pinned SDK CP3 task context handlers preserve preempted task state. The
profile is task-only: never invoke its kernels from an ISR or migrate a
coprocessor-using task manually. See the lab's `ACCELERATION-KERNELS.md` for exact
SDK source references and `kernels/inspect_target.py` for linked disassembly.

Actual S3 numerical correctness, preemption/endurance stability, speedup and
resident-versus-transferred crossover remain physical GFX-P6/GFX-P7 gates.
