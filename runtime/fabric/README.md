# ESPluster shared fabric runtime / RP2350-FABRIC-RUNTIME-001

Issue [#9](https://github.com/techrote/espluster/issues/9), programme [#3](https://github.com/techrote/espluster/issues/3). **Draft/HOLD — software candidate only.** No physical or production admission. This branch is independent of hardware PRs #1, #2, #10; no hardware edits or switching-domain acceptance.

Implemented first increment: portable ESPL v0 codec (same 40-byte framing, fixed 1024B), capability discovery, per-bank ownership, lazy-zero page allocator, bounds-safe ALLOC/FREE/READ/WRITE/FILL/COPY/CRC/STATUS, explicit supervisor-bound epochs, one outstanding operation per client/bank and exact last-request replay, bounded round-robin optional router, separate health snapshot, FD slot ownership adapter and deterministic 4-profile evaluator. See [PROTOCOL.md](PROTOCOL.md) for wire contract and limitations and [targets](targets/README.md) for build-only hardware profiles. 8MiB maximum ordinary-RAM backing per bank, 32 objects, 8 clients, 960B blocks, one queue cell per client. The library uses no heap allocation. Host model allocates backing separately. No remote pointers, coherent cache, cross-bank atomic copy, persistence, automatic flash or hardware DMA promises.

~~~sh
cmake -S runtime/fabric -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure -V
python3 runtime/fabric/tools/evaluate.py build/fabric_eval --out evidence
~~~
Windows multi-config binary build/Debug/fabric_eval.exe. Linux sanitizer build -DFR_SANITIZE=ON. Evaluator runs twice and records raw deterministic results, independent digest, host process timing (not device throughput), source/tree, hashes and explicit null physical metrics. No tests are claimed until actual CI evidence. No hardware access permitted.

Second pass: complementary FD master-side ownership/retry pump, nine-slot bounded attempt and UNKNOWN with pending request preserved, real two-sided in-memory FD exchange test, 3000-step randomized independent byte-array oracle, explicit cross-bank streaming/replay regression and host execution of the same target smoke code. Cross-bank migration remains non-atomic and application-managed; actual DMA drivers not enabled.
