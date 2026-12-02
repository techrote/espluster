# First-article fabrication planning notes

**DRAFT/HOLD. No PCB layout, fabrication package, assembly order or physical
qualification is established by this source.**

Candidate process: 4-layer FR-4, 1.6 mm nominal, 1 oz outer copper, ENIG.
Select the actual supplier stackup and assembly service at release; the source
does not invent dielectric thicknesses. The inherited capability snapshot in
jlc-capability-snapshot.json must be refreshed against order-time requirements.

Candidate design rules: 0.15 mm track/space, 0.30 mm copper-to-routed-edge,
0.30/0.60 mm via drill/diameter. Local QFN escape may require a documented
exception; do not globally lower rules. The layout intent is uninterrupted
L2 GND with no split beneath QMI or fabric clocks. Actual routing/DRC is pending.

Only A-SAFE and A-MEM are implemented source populations. A-MEM includes both
PSRAMs; A-SAFE omits them while retaining the continuously powered QSPI_IOVDD
rails. Each tile has one always-enabled AP2112K-1.8. There are no alternative
power-gated regulators or source-selection links in this source.

A-PG is an unimplemented future design study and is rejected by the release
manifest schema/checker. It cannot be ordered by changing a population row.
A future A-PG design requires separately reviewed electrical source, population
rules, isolation/startup evidence and release gates.

Panelization, assembly rails and fiducials must follow the selected service's
order-time requirements after final outline and connector placement. No present
manufacturing capability, stock, tolerance or yield is qualified here.

No substitutions for RP2350A, APS6404L-SQN-SN, core inductor, rail topology or
crystal/reference-clock parts without engineering review. Archive the supplier's
order-time matching/stock report. Verify QFN/SOP pin-1 and placement rotations
against reviewed footprints and datasheets before an order is authorized.
