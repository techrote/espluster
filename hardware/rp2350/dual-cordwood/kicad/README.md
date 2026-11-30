# Editable KiCad source

This directory begins the native schematic for RP2350-DUAL-CORDWOOD-001.

- `dual-cordwood.kicad_sch`: root hierarchy containing M0 and M1.
- `memtile-a.kicad_sch`: inherited editable MT-A0/A-MEM electrical tile from MEMTILE #4 / PR #10.
- `MemTile.kicad_sym`: project-local symbols inherited from the ERC-closed MEMTILE implementation.
- `sym-lib-table`, `fp-lib-table`: local library bindings.
- `dual-cordwood.kicad_pro`: project metadata.

## Current boundary

This is real editable KiCad source, not a generated diagram. The first checkpoint intentionally duplicates the conservative continuously-powered 1.8-V native-QMI tile. Connector/fabric remapping and peer-link circuitry still require explicit pin assignment and ERC before F2 can pass.

Do not fabricate from this checkpoint.