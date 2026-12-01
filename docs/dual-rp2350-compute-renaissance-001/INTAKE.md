# DUAL-RP2350-COMPUTE-RENAISSANCE-001 — source intake

Disposition: **Draft/HOLD. Cloud engineering only.** No physical electrical,
performance, power, thermal, fabrication or acceptance claim.

## Source freeze — 1 December 2026

| Source | Exact input | Scope |
|---|---|---|
| Main | c4ffbe84244d3787b6529f89552de3c972cd8ba2 | Common baseline |
| PR #16 | 501ce8f34a75a1dc9f31a027c6c105bd82f009db | Rev-A dual schematic/freeze |
| PR #15 | 568cbfd6b7a846ecfc3af6753286febcc7b19071 | Sustained transport/controller |
| PR #13 | 24ca6db6ea819c44970bcc06f26d4961a2c613f6 | Included ancestor of #15 |
| PR #11 | 2b88d825095cfbdbdaac2a88e7adea54d5a7ccda | Included ancestor of #15 |
| PR #10 | 264a008dc308c287818c234c201d6fa48e53c76d | QMI/electrical donor |

All 168 inherited files were retrieved through the authorized GitHub connector
and validated against their Git blob hashes. The source trees have no content
conflicts. Integration retains #16, #15 and #10 as parents. Their branches keep
their existing owners. Issue #7 and the later Rev-A electrical freeze were read
together; the latter governs continuous 1.8 V and SRAM/SWD first bring-up.

## Substrate

Two autonomous RP2350A owners, each with one APS6404L-SQN-SN 8 MiB bank.
A-MEM continuously powers the nominal 1.8 V QSPI_IOVDD/PSRAM rail. A-SAFE
keeps that RP domain powered with memory DNP. A-PG is experimental, not the
first-article firmware default. No OTP. Four generic S3 diagnostic ports, two
per tile, plus the narrow peer provision. Direct mechanical mating is deferred.
The pinned #16 has editable schematic source but **no editable PCB layout**.
No manufacturing-ready Gerber/CPL package is present.

## Serious hypotheses

Independent resident-memory tiles; statically partitioned cooperative tiles;
memory/compute asymmetry including its peer movement penalty; independent
DSP and graphics/simulation services. Existing ESPL v0 framing, ownership,
generations, epochs, lazy-zero and retries are reused. The bounded static
kernel catalogue is not a general remote-code VM.

## Intake findings

- Routed worker SPI signals do not match predecessor hardware-SPI pin functions;
  use deliberate PIO on the routed pins.
- Worker REQ is listed as input but the RP clock-master transport drives it;
  reconcile firmware, ledger and schematic.
- The QMI donor GPIO2/3 enable/arm assumptions are not this board's contract;
  use explicit debugger arm, with no guessed rail-control output.
- Native KiCad 9.0.2 rerun of the pinned schematic produced 16 errors and 58
  warnings. Review real connectivity; do not suppress classes to claim a pass.
- PSRAM needs bounded backend callbacks, not an ordinary-RAM pointer cast.

## Team

Principal: job semantics, integration, hardware review, cost model, CI and
physical-campaign preparation. Exactly three subagents: memory/QMI;
transport/PIO/DMA; portable kernels/workloads. Cloud evidence and pending
physical gates remain separate throughout.
