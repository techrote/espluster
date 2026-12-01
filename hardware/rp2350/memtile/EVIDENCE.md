# MT-A0 evidence
- Connector structural/timing assertions: 1086 PASS, 46 components; exact pin group and port checks, 120–150MHz timing sweep. Not a real KiCad netlist.
- Native host test executed locally using Debian GCC 14.2.0, Python unittest, all 3 tests PASS: commands (10,024 assertions), word patterns (20,010), bounds (10,010); total 40,044 assertions, plus compiler warnings-as-errors. Files tested with SHA256:
  - diag.h 4237bec77364d3e1f80c663336894258f7e4bf476563b6acdf03030ad19273cc
  - diag.c cfe929f55f4c28ae93299dccb7d21ea5625bbf3cd5055f0fc598520af684906c
  - test_protocol.py 41ae7747caecee6817f30d5ff1344cd3a1f07f09a227eded69bad978b412a9e8
- Local container lacks KiCad, ARM compiler, SDK and DNS access. Actual target SDK compile, schematic import/netlist/ERC, footprint check, routing, DRC, full BOM and JLC source status, rail/reset/SI and memory/client physical results HOLD unless independent later CI/physical evidence establishes otherwise. No fabrication/flash/merge.

## CI evidence at c1674f9
- PR run https://github.com/techrote/espluster/actions/runs/46393610148: host PASS, SDK experimental OFF PASS, SDK experimental ON PASS. Legacy KiCad load FAILED at CLI 7.0.11; no netlist or ERC pass.
- Native KiCad hierarchy generated from the unchanged pin graph as a corrective candidate. New netlist/ERC remains HOLD until successor run establishes results. Physical gates unchanged.

## Corrected native schematic checkpoint at dc4fdcd
- [PR run 46394140417](https://github.com/techrote/espluster/actions/runs/46394140417): host, SDK OFF and SDK ON PASS. Native KiCad XML export and exact pin-group comparison PASS (55 groups); `sch erc` not implemented in KiCad 7.0.11 CLI (exit 1, not electrical-rule result). [Netlist artifact](https://github.com/techrote/espluster/actions/runs/46394140417/artifacts/15364648843). ERC remains HOLD, not waived. F0-PG developed separately.
