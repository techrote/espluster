# JLCPCB first-article fabrication notes

Candidate process: 4-layer FR-4, 1.6 mm nominal, 1 oz outer copper, ENIG, green soldermask for Economic PCBA compatibility unless order-time quote dictates Standard PCBA. Use a standard JLC 4-layer stackup selected at upload; the source does not invent dielectric thicknesses. Current official JLC capability snapshot is recorded in jlc-capability-snapshot.json and must be refreshed at release.

General design rules: 0.15 mm track/space, 0.30 mm copper-to-routed-edge target, 0.30/0.60 mm via drill/diameter target. Local QFN escape may require a specifically documented rule; do not globally lower rules. L2 is uninterrupted GND. No plane split under QMI or fabric clocks.

Assembly: first articles use explicit population variants. A-MEM is preferred for native-memory first article. A-SAFE PSRAM DNP provides debug/fabric diagnostic boards. A-PG must be a separately identified experimental population and is not first power-on. BOM/CPL must never combine static and PG source components/links on one tile.

Panel/rails/fiducials are selected at order release after final outline and assembly service choice. JLC Economic PCBA does not require edge rails/fiducials, but a small board may still benefit from panelization; do not add panel features until final dimensions are frozen.

No substitutions for RP2350A, APS6404L-SQN-SN, core inductor, rail topology or crystal/reference-clock parts without engineering review. Archive JLC's order-time component matching/stock report. Verify all QFN/SOP pin-1 rotations in the online assembly preview against schematic and datasheets before authorizing order.
