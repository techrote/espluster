# Memory integration review

Scope: fr_bank, compute service, PSRAM guard, native QMI target and combined
machine entry point. This is code/source review and host evidence. Target
builds and physical admission remain separate evidence classes.

## Ownership and cancellation

Bank reset requires a strictly increasing epoch and invalidates all objects.
Client epoch advancement invalidates that owner's objects and replay cache.
The compute service notices either change and retires stale jobs while
preserving job-slot generations. A stale job cannot use a new owner's objects.

Kernel submission validates every declared span and rejects aliasing object
handles. One accepted job per owner locks ordinary wire operations for that
owner while active. The trusted local kernel bridge is deliberately serialized
by the foreground service; it is not a multicore synchronization primitive.

Accepted destinations are provisional. Cancellation, deadline expiry and
kernel/backend failure drop the destination. Mutable state is dropped if a
quantum may already have changed it; untouched state and immutable inputs are
preserved. Storage failures quarantine the bank, while management calls remain
available for fault inspection/cancellation/retirement. Local drop does not
touch failed storage.

The dual-bank host model adds independent evidence for explicit copy/handoff,
including old-epoch cleanup after numeric handle reuse. See the
[memory test notes](../../runtime/compute/memory/README.md).

## QMI and cache boundaries

The target is an SRAM-loaded no-flash image. PSRAM loads/stores use the secure
uncached, untranslated, no-allocation alias. No PSRAM pointer is passed to a
kernel, and no DMA/core1/cacheable alias participates in this candidate. Code,
protocol metadata and staging remain in SRAM.

Safe idle clears direct CS assertions and writable mapping, isolates and
output-disables all six QSPI pads, and the stopped/failed guard refuses further
backend access. This is a software state and register policy; it does not
establish actual voltage, reset ramp or ROM-era pad behaviour.

The direct-mode transition waits for QMI BUSY before asserting CS. Serial
reset/ID has bounded polling and interrupts masked over the short transaction.
Mapped callbacks check abort/deadline between volatile byte accesses. A memory
access that never retires cannot be interrupted by that software timeout.
Debugger halts can also invalidate elapsed-time assumptions. These limitations
are explicit in the QMI target README; independent physical supervision remains
necessary for first-article qualification.

MAX_SELECT allows an in-progress access to finish after the limit. COOLDOWN=0
and the uncached diagnostic path avoid intentional burst merging, but neither
a register plan nor the test prefix proves device timing at any frequency.

## Scheduler boundaries reported to the principal

The reviewed service checks deadlines at the start of each bounded quantum.
A quantum that begins before its deadline can finish after it. Without a
fresh clock observation after execution, this is a cooperative scheduling
deadline, not a hard completion-time guarantee.

The original review found that worker-port quarantine left an owner's active
job running. This is closed in
[commit 71ea4bb59b57eedf6effe23ed8d9f66e9507e9ef](https://github.com/techrote/espluster/commit/71ea4bb59b57eedf6effe23ed8d9f66e9507e9ef):
cm_service_cancel_owner now runs on driver quarantine, explicit port faults
and finite DONE retirement. The foreground service cancels only that owner's
active work, using the same provisional-output/touched-state invalidation path.
Other owners remain independent. The implementation is serialized with kernel
execution; it does not introduce concurrent PSRAM or DMA ownership changes.

## Instrumentation bounds

Per-job extents and progress are bounded before multiplication/indexing:
sample counts, field width/height, FFT length, delay capacity and declared
object sizes constrain every kernel staging access. Job metrics fit uint64_t
within one admitted job. Lifetime counters use unsigned storage with defined
wrap behaviour; they are diagnostic and are not used as an ownership or health
authority. Some mailbox views expose only the low 32 bits, so later physical
campaigns must record wrap intervals or extend the report format before
treating those fields as unbounded totals.

No additional production-memory change was justified by this review. The
explicit handoff test and its failure cases are the new implementation evidence.
