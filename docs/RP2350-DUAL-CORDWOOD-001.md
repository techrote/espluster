# RP2350-DUAL-CORDWOOD-001 — implementation mission

Canonical issue: https://github.com/techrote/espluster/issues/7
Branch: `hardware/rp2350-dual-cordwood-001`
Disposition: ACTIVE ENGINEERING / Draft-HOLD

Execute issue #7 aggressively. The goal is not another architecture essay: produce the maximum reviewable implementation that can responsibly be completed before physical hardware is required.

## Immediate execution order

1. Reconcile current #4 MEMTILE and #9 FABRIC-RUNTIME work. Reuse qualified/source-backed work; do not fork incompatible protocols.
2. Pin exact RP2350A, APS6404L and boot-NOR requirements. Resolve QMI CS0/CS1, 1.8-V QSPI_IOVDD, CS1 translation/default deselect, ROM probe/reset behaviour and power sequencing from primary documentation.
3. Design and document the per-bank switched-PSRAM power domain. Select candidate load-switch/MOSFET topology only from verified electrical requirements; prove default-off/on behaviour, discharge, Ioff/backfeed, sequencing and control-state safety before incorporation.
4. Freeze a Rev-A logical net graph and resource manifest for two autonomous tiles, 2 S3 clients/tile primary and 4/tile provisioned.
5. Implement editable KiCad hierarchy and dual-board schematic. Run ERC and independent pin/footprint/net review. Continue into PCB placement/routing if the electrical gates are actually resolved.
6. Implement/provision a narrow direct M0-M1 peer transport with fixed ownership and DMA/PIO queues; keep local bank service independent of peer health.
7. Extend runtime/reference model for FAST/BULK allocation intent, bank affinity, memory-side kernels, peer copy/migration, reset epochs and PSRAM-only bank recovery.
8. Add deterministic host tests/fault injection and CI. Benchmark simulated/reference transport semantics without presenting simulation as hardware throughput.
9. Prepare BOM/source ledger, mechanical/connector model, four-layer stack assumptions, testpoint/debug plan, manufacturing checks and qualification handover.
10. Stop only at a genuine physical evidence gate. Mark those items NOT RUN/HOLD precisely; do not substitute speculation.

## Hard requirements

- No dedicated AUX RP.
- Normal target is autonomous boot of each RP2350 tile; F0 remains development/recovery.
- Each 8 MiB PSRAM bank is independently power-cycleable if electrical qualification supports the selected switch.
- Independent SWD and RUN for M0/M1.
- Direct peer link is provisioned.
- Four-S3 brick is primary Rev-A target.
- Explicit objects/handles/generations/epochs; no fake coherent memory.
- RP2350 is a memory-side processor, not merely a byte bridge.
- Local operation survives peer/coordinator loss.
- Do not order/fabricate, OTP-program, claim physical PASS or merge to main without owner authorization.

Record decisions and negative findings in the branch. Keep the implementation reviewable and reproducible.

## Owner manufacturing direction — first article

The owner intends JLCPCB manufacture before physical qualification and has no loose PSRAM devices. Therefore pre-fabrication closure is now the immediate mission. Rev-A is explicitly a **first-article experimental board**, not a production-qualified design. Physical qualification gates remain after assembly rather than being silently promoted to pre-order requirements.

The first article shall be designed so unresolved memory-domain behaviour cannot destroy the usefulness of the board:

- Each tile must be independently buildable and debug-accessible.
- PSRAM and any experimental switched-domain components require explicit population variants/DNP records; no ambiguous solder-jumper state.
- Preserve a supported/static QSPI_IOVDD configuration or isolatable diagnostic path where practical so RP2350 bring-up is possible without relying on the disputed 0-V QSPI operating condition.
- Include measurement/test access to 3V3, core rail, QSPI rail, PSRAM VDD, RUN, SWD, QMI CS/CLK/DQ and link handshakes.
- First articles may intentionally split population: at least one conservative bring-up population and one experimental power-gated population if the same copper can support both without dangerous simultaneous states. The BOM/CPL must identify the population unambiguously.
- No OTP. No claim that assembled first articles are safe to power until incoming inspection and bring-up procedure are completed.

JLCPCB target: ordinary rigid 4-layer FR-4, 1 oz outer copper, ENIG preferred for QFN/fine pitch, conservative >=0.15 mm signal width/spacing except unavoidable fanout, >=0.3 mm finished vias where practical, solid ground reference, short native QMI routing, and assembly-compatible fiducials/tooling/panel decision. Exact order capabilities, stock, extended-part charges and stackup must be rechecked at upload time. Do not use catalogue availability as a design-rule waiver.
