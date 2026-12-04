# Transport-neutral CYD/S3 bridge candidate
Carries the inherited 1024-byte FR slot byte-for-byte, with one queued/active/reply slot, identity/epoch/CRC checks via the donor fr_decode, monotonic deadline, explicit completed-and-drained requirement and terminal quarantine. No new wire ABI, no interpretation of delayed replies in the relay. The logical resident client checks application sequence, job, CRC and completion. A real S3 transport must stage internal DMA buffers, never DMA directly into relay memory, and preserve physical REQ/READY/STOP/DONE ownership; deadline/fault requires independent drain and external new-session authority. No authentication or framing for UART/WiFi implemented. Never expose this candidate on an untrusted network.
```
cmake -S research/multi-host-memory-fabric-001/bridge -B build-cyd-bridge
cmake --build build-cyd-bridge --config Debug
ctest --test-dir build-cyd-bridge -C Debug --output-on-failure
```
Native test candidate passes a full inherited resident-world workload through the relay against the inherited service, plus negative stale/CRC/timeout/DMA/clock cases, when compiled and run. Build/test results must be read from actual CI; this source is not yet compiled as of its creation. No physical admission.
