# ESPluster Cinematic and Graphics Acceleration Laboratory 001

**Experimental / Draft / HOLD. No mainline merge or physical operation is
authorized by this research delivery.** The implementation is stacked on the
selected resident-compute foundation, PR #18 at
`a10f71d661c7e0d7a5c7518700438345ec3dd106`. Other memory and carrier proposals
remain separately held. See [SOURCE-PINS.json](SOURCE-PINS.json).

## Selected delivery

The selected firmware and runtime source is
`61a714ed597226d3be3168f315a396ae38f89e7b`, tree
`61d5893784bd41600562214ed6b52b3017e09bf4`.
[CI run 48998974980](https://github.com/techrote/espluster/actions/runs/48998974980)
passed all 20 jobs: 18 firmware profiles and three host qualification jobs.
GCC and Clang with sanitizers each passed 38 CTest entries; Windows MSVC passed
37, excluding the explicitly GCC/Clang-only extracted display-branch harness.
The inherited fabric and MEMTILE workflows also passed at this source; their
existing physical and electrical HOLDs remain in force.

[EVALUATION-CANDIDATE.json](EVALUATION-CANDIDATE.json) identifies all 321 delivered
artifact files, exact SHA-256 values, expanded profile receipts and source pins.
The supplied Windows evaluator uses static-runtime executables and local-only
launchers. It includes a 20-frame authentic corpus, an offline visual reviewer,
source snapshots and retained raw evidence. No device is opened by its offline
checks. See [DELIVERY-VALIDATION.md](DELIVERY-VALIDATION.md) for verification and
the explicitly separated later report/package-producer source.

## What is executable

The laboratory provides native 320×240 RGB565 display references; independently
generated Crystal Run, Roofed Atlas and Longwood camera sequences; six portable
lossless codec modes; a bounded LCD transport and dirty-region planner; explicit
resident frame publication and DMA loans; additive RG01 graphics kernels on the
existing ESPL fabric; an adversarial multi-worker scheduler; and real independent
host worker processes using the encoded resident protocol.

Dedicated firmware sources cover classic CYD playback, S3 kernel acceleration,
S3 memory characterisation and a memory appliance, ESP8266 SRAM/immutable-flash
appliances, and a stock Pico 2 SRAM/SWD graphics reference. Source-pinned build
receipts distinguish successful compilation from physical qualification.
All new physical performance measurements remain **NOT RUN**.

## Begin with offline evaluation

From the repository root, with CMake, a C11 compiler and Python 3:

```text
cmake -S runtime/graphics -B build/graphics -DCMAKE_BUILD_TYPE=Debug
cmake --build build/graphics --config Debug --parallel 4
ctest --test-dir build/graphics -C Debug --output-on-failure
```

Windows uses the same commands in a Visual Studio developer terminal. The
Windows CI job builds with MSVC and static CRT. The standalone encoded-protocol
check can also be run against its `graphics_native_worker.exe`:

```text
python runtime/graphics/tools/test_fabric_client.py --worker build/graphics/Debug/graphics_native_worker.exe --receipt build/protocol.json
```

These commands operate on local files and child processes. They do not enumerate
or open serial devices. The worker is real compiled C code, not MCU emulation.

## Generate and review authentic clips

Keep the CYD-WANDERER clone separate and read-only. A C++17 GCC/Clang compiler is
required for the inherited capture adapter; MinGW-w64 is an option on Windows.
The generator extracts exact pinned donor sources and hashes its actual inputs.

```text
git clone https://github.com/techrote/CYD-WANDERER.git build/donor
python runtime/graphics/corpus/generate.py --donor build/donor --out build/corpus-screen --synthetic
python runtime/graphics/corpus/generate.py --donor build/donor --out build/corpus-staged --motions curve --staged
python runtime/graphics/corpus/generate.py --donor build/donor --out build/corpus-two-second --motions curve --durations 2 --fps 20 30 60
python runtime/graphics/tools/add_photography.py --output build/corpus-photography
python runtime/graphics/codecs/codec_lab.py compare build/corpus-screen/manifest.json --output build/codec-comparison --repeats 3 --lossy
```

The photographic generator requires Pillow. The principal corpus generator and
encoded worker client use Python's standard library. The native report adapter
is necessary because the earlier scalar checkpoint intentionally reduced sample
resolution for some scenes; a stretched image would not satisfy this lab.

The screen corpus includes 360 frames, of which 240 are authentic rendered
frames. The additional staged corpus covers 3 s at30 FPS, 5 s at20 FPS and1 s
at60 FPS for each authentic scene. A separate two-second supplement has660
frame positions in9 clips at20/30/60 FPS, sharing360 unique reference assets.
The generator supports the full1/2/3/5 s,
20/30/60 FPS cross-product without storing duplicated assets. The photographic
supplement contributes20 real photographic pan frames. See the corpus manifests
and [FRAME-FORMAT.md](FRAME-FORMAT.md), rather than assuming every fixture has
the same colour representation.

## Read the evidence by question

| Question | Report |
|---|---|
| What did the experiments establish? | [RESEARCH-RESULTS.md](RESEARCH-RESULTS.md) |
| Which hardware is identified, conditional or held? | [HARDWARE-TARGET-MATRIX.md](HARDWARE-TARGET-MATRIX.md) |
| What exactly is measured? | [BENCHMARK-CONTRACT.md](BENCHMARK-CONTRACT.md) |
| What are the byte and sequence contracts? | [FRAME-FORMAT.md](FRAME-FORMAT.md) |
| How are existing resident operations extended? | [RESIDENT-GRAPHICS-PROTOCOL.md](RESIDENT-GRAPHICS-PROTOCOL.md) |
| Which codecs preserve the display reference? | [CODEC-COMPARISON.md](CODEC-COMPARISON.md) |
| What did QOI, Heatshrink and JPEG add? | [ADDITIONAL-CODEC-STUDY.md](ADDITIONAL-CODEC-STUDY.md) |
| Which PSRAM clocks are supported and built? | [PSRAM-CHARACTERISATION.md](PSRAM-CHARACTERISATION.md) |
| What limits display transfer and dirty updates? | [DISPLAY-TRANSPORT.md](DISPLAY-TRANSPORT.md) |
| What runs on an S3 accelerator? | [ACCELERATION-KERNELS.md](ACCELERATION-KERNELS.md) |
| How do parallel jobs publish a complete sequence? | [DISTRIBUTED-RENDERING.md](DISTRIBUTED-RENDERING.md) |
| When does data transfer outweigh offload? | [INTERCONNECT-CROSSOVER.md](INTERCONNECT-CROSSOVER.md) |
| What can a later DevRig session execute? | [PHYSICAL-QUALIFICATION.md](PHYSICAL-QUALIFICATION.md) |
| What failed or remains incomplete? | [FAILURE-AND-LIMITATION-LEDGER.md](FAILURE-AND-LIMITATION-LEDGER.md) |
| What should happen next? | [PROGRAMME-ROADMAP.md](PROGRAMME-ROADMAP.md) |

## Build-only target evaluation

The reproducible IDF helper refuses an unexpected SDK revision, records expanded
configuration and hashes the binary, ELF, map, bootloader and partition table.
It never flashes a board. Use its `--help` and the profile documentation before
selecting a target. A final build requires a clean checkout and a full source
commit. `--preflight` explicitly marks an uncommitted engineering build.

```text
python runtime/graphics/tools/build_idf.py --profile cyd40 --source <exact-commit> --build-root build/idf --package-root build/packages
```

The current SDK is ESP-IDF5.5.1, commit
`fcae32885b0296b32044cb99ecbdc50d98dddb83`. Do not substitute a newer SDK and
assume its DMA or PSRAM capabilities apply to these images. The80 MHz LCD and
120 MHz PSRAM candidates are separately labelled experimental profiles.

`cyd40-cinematic20` and `cyd80-cinematic20` additionally require
`--corpus-manifest build/corpus-screen/manifest.json`. They embed twenty exact,
independently rendered frames rather than the small default diagnostic loops.
Every generated frame is checked by the firmware C decoder before compilation.
The end-to-start traversal loop has an intentional camera discontinuity; it is
not advertised as a seamlessly looping animation.

## Capture and analysis tools

The physical helpers are inactive until an actual owner-issued lease, identified
article/connector, exact installed image and admitted command plan are supplied.
Their `--validate-only` modes use no serial port. After separate authorization,
`capture_serial.py` captures display, memory or kernel experiments;
`probe_accelerator.py` exercises encoded S3 transformations; and
`probe_memory_appliance.py` verifies the ESP8266/S3 resident storage roles.
All preserve raw records and require explicit terminal evidence. Serial helpers
need `pyserial==3.5`; offline tests and aggregation need only Python3.10+.

```text
py -3 runtime/graphics/tools/aggregate_results.py results/p1-run1/records.jsonl --capture-receipt results/p1-run1/capture-receipt.json --output results/p1-run1/analysis.json
```

An instrumentation-off run has aggregate-only evidence, with no invented raw
latency distribution. Source counters establish neither panel optical refresh
nor absence of visible tearing.

## Physical handoff

The permanent authority is [issue #29](https://github.com/techrote/espluster/issues/29).
Campaign descriptions do not grant permission to flash, reset, wire, change
eFuses/OTP, write storage or use a board. Identify the exact stock article,
confirm owner authorization, acquire the shared DevRig/board lease and select a
finite campaign. Preserve raw samples and adverse outcomes. No remote-memory
bank is represented as transparent cache-coherent shared RAM.
