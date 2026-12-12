# S3 memory characteriser and resident appliance

Experimental / Draft / HOLD. Build-only instructions below do not authorise flashing, reset, wiring or physical execution. A run token labels evidence; it does not replace owner authorisation, actual board identification or the DevRig lease.

## Build identity

Pinned ESP-IDF: v5.5.1, `fcae32885b0296b32044cb99ecbdc50d98dddb83`. The application has no display requirement. Default configuration disables PSRAM. Select an overlay from `profiles.json` only after matching actual board identity. The GEEK profile has quad PSRAM, even though its flash capacity differs from the 4 MB generic build default; final board-specific builds must record that flash-capacity choice independently.

Project CMake options:

| Option | Values |
|---|---|
| `GFX_SOURCE_SHA` | Exact 40-character source commit for delivered binaries |
| `GFX_MEMORY_PROFILE` | Unambiguous conditional board/mode/clock label |
| `GFX_MEMORY_ROLE` | `characterise` or `appliance` |

Use a separate build directory **and separate SDKCONFIG file** for each overlay. Otherwise a previously generated config can silently override defaults. A build-only example, run in this directory with the selected IDF environment activated:

```sh
idf.py -B build-quad40 -D SDKCONFIG=build-quad40/sdkconfig \
  -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.quad40' \
  -D GFX_SOURCE_SHA=YOUR_EXACT_SOURCE_COMMIT \
  -D GFX_MEMORY_PROFILE=identified-fh4r2-quad40 \
  -D GFX_MEMORY_ROLE=characterise build
python3 verify_profile.py s3-quad40 build-quad40/sdkconfig
```

On Windows use one command line and double quotes around the semicolon-separated defaults. `py -3` can replace `python3`. Build commands contain no `flash`, `monitor`, serial-port argument, reset, eFuse or storage operation. The final mission build receipts are authoritative about what actually compiled and the complete expanded configuration.

## Console protocol

The application explicitly installs native USB Serial/JTAG with bounded nonblocking-driver calls, and disables ordinary SDK console/logging. Its active application never uses blocking stdio I/O. It refuses to install if another USB Serial/JTAG driver already owns the peripheral. There is one foreground console owner.

```text
IDENT 0123456789abcdef
BENCH 0123456789abcdef 3 1048576
```

`IDENT` returns `GFX_MEMORY_ID` with source, SDK, profile, requested clock, actual detected/allocatable/free/largest memory observations and token. `BENCH` is characteriser-only: repetitions 1–5, block cap 4096–4194304 bytes. It runs the finite screened matrix and emits every raw sample plus `GFX_MEMORY_END`. Clock requests are not measured clocks; a temperature field is null when instrumentation is unavailable. A valid run requires the matching complete end record and no telemetry failure, corruption, unexpected skips or unresolved worker ownership.

For the appliance build:

```text
IDENT 0123456789abcdef
ARMM 0123456789abcdef 1 2 101 201 1048576
X <2048 lowercase hexadecimal characters encoding one unchanged ESPL v0 slot>
STOP
```

The five values after the token are client ID, bank ID, client epoch, bank epoch and capacity bytes. Capacity must be a positive multiple of 256 and at most 8 MiB. `ARMM` returns `GFX_APPLIANCE_ARMED`; replies to packets begin `Y `. The server preserves all inherited fabric replay/CRC/generation rules. 600 seconds bounds a session and 5 seconds bounds a partial input slot. It cannot rearm after session termination during the same boot. No SPI/GPIO bus is enabled.

The USB write wrapper has one 250 ms absolute deadline and a sticky failure latch. Missing/corrupt output fails capture. USB writes copy to driver-owned buffers; the application does not reuse hardware-DMA-borrowed memory. Dual CPU workers have finite start/join waits; uncertain completion quarantines buffers/resources until a separate recovery procedure.

## Limitations

No physical board observation exists yet. Cache-cold access, concurrent LCD DMA, full networking/engine reservations, microSD, flash-write contention, extended fragmentation and endurance are not implemented/measured here. The ring probe measures this standalone program's actual allocation capacity with a 64 KiB free-memory floor and a cap of 64 frame allocations. It reports whether that cap was reached, and does not predict final-game clip capacity. The PSRAM overlays also reserve 65,536 internal bytes for explicitly internal allocations and select a 16,384-byte malloc preference threshold; these are separate from the ring probe's free-memory floor. Temperature tuning may already occupy the sensor on the experimental octal 120 profile; that does not permit replacing missing measured temperatures with estimates.

The octal 120 firmware is isolated experimental software and may fail during PSRAM boot calibration before command admission. Never distribute it as the ordinary default. The quad 120 SDK-supported pairing also remains physically unqualified until its own campaign passes.
