# ESP8266 memory/stream appliance

Experimental / Draft / HOLD. No device was flashed or operated. The profile is an explicitly conditional ESP-12E-compatible board with4MB flash,80MHz CPU and40MHz flash. The firmware makes no ordinary native-PSRAM claim and configures no external SPI memory pins.

## Build-only targets

The project pins PlatformIO `espressif8266@4.2.1`, Arduino ESP8266 core3.1.2 and Xtensa GCC10.3 toolchain package2.100300.220621. Build without an upload target:

```sh
pio run -e esp8266-sram
pio run -e esp8266-flash
```

Set `GFX_SOURCE_SHA` to the exact delivered source commit in the build environment. PlatformIO receipts must preserve the actual package versions, board ID, clocks, linker map, flash/RAM use, source SHA and firmware hash. Firmware with `unverified-local-build` is a local compilation receipt, not an owner-evaluation candidate.

The SRAM role contains an8KiB bank. The immutable flash role serves an explicitly addressed sealed object; it refuses allocation and all writes. Both preserve ESPluster's v0 frame, CRC, owner, generation, epoch, replay and ordering semantics.

## Authentic flash payload

From the repository root, after generating the named corpus:

```sh
python3 runtime/graphics/targets/esp8266-appliance/embed_sequence.py \
  build/corpus-screen/manifest.json --frames 20
```

The generator writes `include/generated_flash_sequence.h`, `flash-sequence.bin` and `flash-sequence.json`. The JSON is the offset catalogue: palette and independently encoded frame assets remain explicit ranges, with their codecs, lengths, timestamps and hashes. There is no new RPC protocol and no invisible compression header. Preserve this catalogue and payload hash beside the binary. The source generator pins actual corpus/frame provenance; generated bulk files are ignored to avoid duplicating reproducible assets.

Without a generated payload, the flash target embeds only a32-byte synthetic smoke fixture (eight16×16 INDEX8 frames encoded as two128-byte runs each). Its identity explicitly says `synthetic-16x16-smoke-only`. It is useful for basic byte-stream/protocol checking and provides no evidence about authentic full-resolution storage.

The initial authentic20-frame Crystal Run fixture occupies773,042 bytes. If that fixture exceeds an actual selected linker's application mapping, preserve the failed build/resource evidence, reduce only the fixture count, and issue a separate source/payload-matched build receipt. Do not quietly turn a native clip into lower resolution or call the fallback authentic.

## Finite admitted console session

The firmware disables persistent Wi-Fi configuration before turning the radio off. It mounts no filesystem, autoformats nothing, and performs no flash writes. Active TX avoids the Arduino core's unbounded FIFO wait: a single-owner direct FIFO adapter has an explicit one-second deadline and sticky failure state. SDK debug output is disabled. Serial receive is nonblocking.

After later owner authorisation and a board lease, the command sequence is:

```text
IDENT 0123456789abcdef
ARMM 0123456789abcdef 1 2 101 201
X <2048 lowercase hex characters encoding a1024-byte ESPL v0 slot>
STOP
```

The token is an evidence identifier. The four ARMM numbers are client ID, bank ID, client epoch and bank epoch. The exact owner-assigned epochs must not be reused after reset. The role record gives capacity, flash object's handle, narrowed capabilities, readonly/write permission and finite session limit. `X` wraps an unchanged fabric request; `Y` wraps its response. The same raw slot can be retried exactly for replay; altering a retried request is refused. Sessions expire after600 seconds; partial slots expire after5 seconds. A session cannot silently rearm during the same boot.

Legacy FR_HELLO remains wire-compatible and reports generic fabric features. Clients must check the explicit role record as well: immutable-flash service denies mutation even though the generic RW feature groups reading and writing together. No stdout/serial counter proves optical presentation; this target has no display.

## Admission decision

This is a real, separately buildable memory appliance path, not a qualified throughput accelerator. The115200-baud hex envelope is a diagnostic transport. It cannot supply native20FPS raw frames. Useful roles could include asynchronous compressed-clip preload and resident flash capacity, subject to measured transport cost. Wi-Fi, SPI slave transport, microSD and explicit external SPI PSRAM remain unimplemented extensions; no bandwidth or economics claim is made for them.
