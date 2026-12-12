# Selected evaluator and delivery validation

**Experimental / Draft / HOLD. No physical operation or promotion is authorized.**

## Immutable implementation identity

| Item | Selected identity |
|---|---|
| Firmware/runtime source | `61a714ed597226d3be3168f315a396ae38f89e7b` |
| Source tree | `61d5893784bd41600562214ed6b52b3017e09bf4` |
| Resident-compute base | `a10f71d661c7e0d7a5c7518700438345ec3dd106` |
| Research PR | [#30](https://github.com/techrote/espluster/pull/30), retained as Draft |
| Selected CI | [48998974980](https://github.com/techrote/espluster/actions/runs/48998974980), all 20 jobs successful |
| Inherited fabric CI | [48998974962](https://github.com/techrote/espluster/actions/runs/48998974962), successful; physical gates unchanged |
| Inherited MEMTILE CI | [48998974960](https://github.com/techrote/espluster/actions/runs/48998974960), successful; electrical HOLD unchanged |

The final delivery commit changes reports, retained evidence and package tools.
It does not silently replace the firmware source above. The evaluator's
`SOURCE-MAP.json` separately names its runtime source, report source and producer
revision. Every firmware receipt and binary remains pinned to the selected
implementation. The qualified runtime snapshot includes its original package
helper for provenance; reproduce the final package using the later producer
revision named by SOURCE-MAP.json in a clean Git checkout.

## Build and functional results

| Qualification | Observed result |
|---|---|
| Linux GCC | 38/38 CTest entries passed |
| Linux Clang, address/undefined-behaviour sanitizers | 38/38 CTest entries passed |
| Windows MSVC, static runtime | 37/37 CTest entries passed |
| ESP-IDF 5.5.1 target matrix | 15/15 profile jobs built successfully |
| ESP8266 Arduino 3.1.2 | SRAM and immutable-flash roles both built and matched their ELF-derived BINs |
| Pico SDK 2.2.0 | Stock Pico 2, ARM secure, no-flash SRAM reference built |
| New board/display measurements | NOT_RUN |

The Linux-only extra entry extracts and tests actual display fault-drain
branches using GCC/Clang compiler behavior. It is deliberately absent from the
Windows count. The 37 Windows entries therefore do not conceal a failed test.
Earlier Windows compile and uninitialized-test failures remain under
`evidence/final-ci/adverse/`; the selected-source pass does not erase them.

The 18 independently identified target profiles are four classic CYD images
(40/80 MHz diagnostic and 40/80 MHz authentic20), three S3 accelerator images
(portable, optional PIE, quad40 resident bank), eight S3 memory/stream profiles
(internal control, quad40/80/120, octal40/80/120, stream-quad40), two ESP8266 roles
and one RP2350 SRAM reference. Expanded configurations, compiler identities,
requested clocks, memory modes and application hashes are in
[EVALUATION-CANDIDATE.json](EVALUATION-CANDIDATE.json).

## Independent artifact checks

`runtime/graphics/tools/verify_delivery_inputs.py` verified all twenty original
GitHub ZIP digests against the API's SHA-256 values, ZIP CRCs, and byte equality
between each extracted file and its original archive. It then checked every
build-receipt file digest/size, source/tree identity, configuration verification,
application source marker, ESP8266 resource/reconstruction result, RP2350
supplied hashes and complete host test population. The resulting manifest lists
**321 files totaling 154,981,805 bytes** before adding source, reports and corpus.
Its own verifier hash is included for reproducibility.

An independent specialist audit checked all 32 Windows receipt files and all
eleven required executables. Their PE imports contain only `KERNEL32.dll`;
separately installed MSVC debug-runtime DLLs are not required. These executables
were executed in hosted Windows CI. They were not executed on the Linux
packaging host or on the owner's PC.

Both authentic20 firmware headers were independently parsed and decoded. Each
contains twenty exact reference frames, totaling 3,072,000 native RGB565 display
bytes. The palette, camera poses, intended timestamps and ordered frame hashes
match the packaged screen-corpus subset. Their header hashes differ because
their original manifests contain different host-generation evidence; their
encoded payload and palette bytes match. The audit preserves that distinction
instead of incorrectly requiring equal host-evidence manifests.

The selected S3 ELFs were independently disassembled with the chip-specific
`xtensa-esp32s3-elf-objdump`. The portable image has no PIE helpers. The optional
image contains `EE.VLD.128.IP`, `EE.XORQ` and `EE.VST.128.IP`, and its public
copy/XOR wrappers call those helpers. An initial generic frontend decoded the
extension bytes as `excw`; that inspection and its correction are both retained.
No firmware bytes were changed to resolve a disassembler-selection issue.

## Windows offline evaluator

Extract the complete ZIP directly into a short directory such as `C:/GFX001`,
then use the launchers below. The longest retained relative path is184
characters; using a short extraction root avoids depending on Windows long-path
configuration. Test/hash launchers preserve the Python exit code after pausing.

- `00-START-HERE.cmd` to open the guide.
- `03-VERIFY-PACKAGE.cmd` to verify the package's SHA256SUMS.
- `01-OFFLINE-CHECKS.cmd` to run supplied Windows executables and Python checks.
- `02-VISUAL-REVIEW.cmd` to open the self-contained reviewer in Firefox or another
  browser. Its animation speed is not an embedded performance measurement.

Python 3.10+ is required for the offline checks and hash verifier. No compiler,
SDK, serial driver, network service or board is needed for those checks. The
source corpus generator separately needs a C++17 compiler and pinned donor
checkout; packaging reproduction uses Python 3.12+ and Git.

The offline runner exercises nine graphics test executables, six finite console
model scenarios, the encoded-process protocol suite, 28 capture/analysis tests
and 11 memory-appliance probe tests. It creates local output records and child
processes only. It does not enumerate/open serial ports or install firmware.

The package contains a 20-frame exact native corpus and its original full
manifest, the standalone reviewer, all selected target build artifacts, Windows
and Linux host artifacts, complete runtime source and the report/evidence tree.
The delivery-subset manifest recomputes its own totals and validates indexed
expansion and every frame against both cinematic firmware receipts.

## Explicit delivery limits

The RP2350 upload omitted two auxiliary outputs, disassembly and Intel HEX,
listed in its original SHA256SUMS. The BIN, ELF, map, source and size records are
present and verified; the missing outputs are explicitly listed in the
candidate. No UF2 or implicit flash procedure is supplied for that RAM-only
reference.

The reviewer passed JavaScript syntax and embedded asset/reference checks, and
registered PNG comparisons were visually inspected. Interactive browser
execution remains unverified because the available local browser executable was
missing. The package does not convert that limitation into a browser PASS.

No new display rate, PSRAM bandwidth, memory integrity, thermal endurance,
optical presentation, S3 kernel speedup or multi-board rendering result is
claimed. Conditional stock-board profiles still require actual article
identification. Experimental clock profiles are labelled separately and cannot
become defaults through successful compilation. Physical campaign authority,
leases and existing electrical HOLDs remain with issue #29.
