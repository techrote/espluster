# Rev-A schematic source status

**Draft/HOLD. Local native ERC: zero errors and zero warnings. PCB, manufacturing and physical qualification remain open.**

The RENAISSANCE-001 correction supersedes the earlier provisional-completion note. That note relied on text/parenthesis checks which missed multiple top-level S-expressions: native KiCad silently omitted circuitry after an early root close. It also missed repeated tile references, a stale isolated-memory topology and reversed connector numbering.

The current nine-sheet hierarchy contains both explicit A-MEM tiles, four worker headers, two SWD/RUN headers, power entry,19 source-series resistors, the peer measurement header and 22 candidate idle-bias resistors. The native XML contains123 BOM components. Power declarations are schematic annotations, not purchasable parts.

The following checks pass locally with KiCad 9.0.2:

- Complete parse with exactly one schematic root and correctly nested library caches.
- Unique instance references/UUIDs and correct hierarchy paths.
- Native ERC with `--exit-code-violations`, no exclusions or severity overrides.
- A-MEM XML checks for the12 direct QMI connections, independent static 1.8 V rails, core-power nets, SWD/RUN and deliberate NC pins.
- Fabric XML checks for all numbered header pins,19 source-series paths, 22 idle biases and complete engineering BOM reference/quantity coverage.

The workflow `rp2350-dual-cordwood.yml` runs on both the original hardware branch and the mission branch. Its artifact contains the native ERC JSON, schematic PDF, XML netlist, KiCad version, source commit and source-file hashes. The final CI result is authoritative for the committed snapshot; a local pass is not a claim about another revision.

## Remaining gates

There is no `.kicad_pcb` in this programme, hence no routed copper, PCB DRC, actual length report, Gerbers, drills or CPL. Connector footprints and exact passive sourcing remain unfinished. Testpoint requirements have not become accessible PCB pads. The switched A-PG population is explicitly unimplemented.

ERC verifies a symbolic electrical graph. It cannot establish ROM startup behaviour, supply sequencing, PSRAM compatibility/stability, timing, SI, power, thermal behaviour or S3 interoperability. The SRAM/SWD images remain unarmed by default, and physical P0–P7 qualification is still required.

## ELECTRICAL-CLOSURE-003 delta

Eight diagnostic connector footprints have been assigned and eight DQ pull-downs changed to 10k; these edits require fresh native ERC and native XML comparison. The historical KiCad 9.0.2 pass above applies to the preceding revision only. See ../ELECTRICAL-CLOSURE-003.md. No current pass is claimed before the exact-head workflow finishes.
