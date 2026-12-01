# ESPLUSTER dual-RP2350 compute-machine RENAISSANCE-001

**Draft/HOLD. Cloud implementation, native source checks, target builds and deterministic models. No physical board was available.**

The recommended first machine is **two independent stateful compute tiles**, each keeping its dataset and complete processing chain beside its own PSRAM. The inherited memory service is the base. Bounded resident kernels make it a candidate coprocessor for S3 clients; cooperative peer processing remains an explicitly measured extension.

This mission continues the existing board family. It also corrected substantive discrepancies between the frozen A-MEM design and the editable schematic before any PCB release.

## Engineering deliverables

| Document | Purpose |
|---|---|
| [ARCHITECTURE.md](ARCHITECTURE.md) | Roles, four candidates, ownership, transport, faults and recommendation |
| [PROTOCOL.md](PROTOCOL.md) | Exact compute ABI, handles/tickets, formats and recovery |
| [WORKLOADS.md](WORKLOADS.md) | Ten portable workload experiments, oracles, counts and support boundaries |
| [PERFORMANCE-MODEL.md](PERFORMANCE-MODEL.md) | Fixed-slot costs, locality, queues and break-even thresholds |
| [MEMORY.md](MEMORY.md) | Bank backend, PSRAM admission, QMI and ownership |
| [HARDWARE-SOURCE-CONVERGENCE.md](HARDWARE-SOURCE-CONVERGENCE.md) | Why the actual schematic needed correction |
| [TARGET-RESOURCES.md](TARGET-RESOURCES.md) | Linked ELF allocations and exact CI provenance |
| [FIRST-ARTICLE.md](FIRST-ARTICLE.md) | P0–P7 campaign, image/mailbox contracts and offline capture |

Implementation lives in [runtime/compute](../../runtime/compute) and [hardware/rp2350/dual-cordwood](../../hardware/rp2350/dual-cordwood). The first-article tool creates NOT_RUN records; generated references never count as a physical pass.

## Preserved substrate

| Intake | Source commit |
|---|---|
| PR #16: dual cordwood | 501ce8f34a75a1dc9f31a027c6c105bd82f009db |
| PR #15: transport 003 | 568cbfd6b7a846ecfc3af6753286febcc7b19071 |
| PR #13: transport 002 | 24ca6db6ea819c44970bcc06f26d4961a2c613f6 |
| PR #11: runtime | 2b88d825095cfbdbdaac2a88e7adea54d5a7ccda |
| PR #10: MEMTILE | 264a008dc308c287818c234c201d6fa48e53c76d |

Integration commit 49c5ef43bcd84fc71c62e340072b62f4207b7caa retains the PR #16/#15/#10 parent ancestry. Runtime and transport history is inherited through PR #15. Issue #7, board-family documents, BOM/populations, rail policy and editable KiCad source informed the decisions. The branch is research/dual-rp2350-compute-renaissance-001, delivered as [draft PR #17](https://github.com/techrote/espluster/pull/17). No predecessor PR was merged or replaced.

## Implemented machine

Callback-backed storage preserves inherited ownership, lazy zero, generations, sequence/replay and bounded allocation. Eight wire kernels use bounded foreground quanta and ticketed submit/poll/cancel/release; FIR/delay state and datasets persist across jobs. Two-bank/four-client tests and verified handoff scenarios cover queues, corruption, lost replies, epochs and resets.

Real RP2350 SRAM/SWD QMI, PIO/DMA transport and integrated server targets compile with a pinned SDK. Default QMI/machine builds refuse arm. An ESP-IDF S3 counterpart provides CRC and FIR build modes. The default performs resident upload, 1..512 CRC jobs, readback, release/free and counters. The FIR mode uploads one 3,840-sample input and 64 coefficients once, retains history across eight jobs, verifies every output and the final serialized state, and retires all tickets and objects. Portable DSP, graphics, cellular, delay/synthesis and SDR chains have independent correctness references.

The corrected nine-sheet schematic has direct static A-MEM topology, four numbered worker headers, independent SWD/RUN, 19 source-series paths and 22 candidate idle biases. Native XML checks all 123 engineering BOM references.

## Verified checkpoint

Source **71ea4bb59b57eedf6effe23ed8d9f66e9507e9ef** passed all nine jobs in [compute run 46554837027](https://github.com/techrote/espluster/actions/runs/46554837027): GCC, Clang with sanitizers, MSVC, five RP target variants and ESP32-S3. Its host suite contained 15 tests. [Hardware run 46554837022](https://github.com/techrote/espluster/actions/runs/46554837022) passed both jobs with zero native ERC violations, no exclusions and both XML checks.

Later model/capture/doc changes require their own committed-head check. Historical evidence is not silently relabeled. TARGET-RESOURCES identifies each size table's source; build outputs/hashes are Actions artifacts.

## Reproduce

From the repository root:

~~~sh
cmake -S runtime/compute -B build-compute -DCMAKE_BUILD_TYPE=Debug -DCM_SANITIZE=ON
cmake --build build-compute --parallel
ctest --test-dir build-compute --output-on-failure
python runtime/compute/workloads/cost_model.py --self-test
python runtime/compute/tests/test_qualification_capture.py
~~~

Use ASAN_OPTIONS=detect_leaks=0 only where tracing prevents LeakSanitizer from operating; address/undefined-behaviour checks remain enabled.

~~~sh
python hardware/rp2350/dual-cordwood/tools/check_structure.py --self-test
kicad-cli sch erc --exit-code-violations --output dual-erc.rpt \
  hardware/rp2350/dual-cordwood/kicad/dual-cordwood.kicad_sch
kicad-cli sch export netlist --format kicadxml --output dual.xml \
  hardware/rp2350/dual-cordwood/kicad/dual-cordwood.kicad_sch
python hardware/rp2350/dual-cordwood/tools/check_amem_netlist.py dual.xml
python hardware/rp2350/dual-cordwood/tools/check_fabric_netlist.py dual.xml
~~~

Targets pin Pico SDK a1438dff1d38bd9c65dbd693f0e5db4b9ae91779 and ESP-IDF v5.4.2 / f5c3654a1c2d2a01f7f67def7a0dc48e691f63c0. Follow target READMEs and FIRST-ARTICLE for image identity/admission. RP images are not conventional Pico 2 flash images.

## Remaining gates

There is no PCB layout, routed copper, DRC, Gerber/drill/CPL package or fabrication release. Connector footprints, final passive sourcing and PCB test-pad access remain open. A-PG is unimplemented and rejected by release policy. Physical rails, ROM startup, QMI integrity, S3/peer interoperability, timing, current, thermal and sustained throughput remain unqualified.

The peer diagnostic is separate from the worker server; automatic cross-bank execution is absent. The S3 application defaults to CRC; `CM_CLIENT_WORKLOAD=FIR` selects the executable P6 resident-FIR campaign. Both branches are built separately in CI. Current field kernels produce dense output, so repeated worlds need explicit repadding/halo commands. Core 1 remains parked.

The next valuable software experiment is a bounded resident-world repeat-step wrapper with explicit boundary policy and cancellation points. The next hardware work is the physical electrical article and P0–P7. Select cooperative partitioning only after end-to-end savings exceed movement/synchronization. If an S3 or one RP already meets capacity and latency needs, retain the simpler system.
