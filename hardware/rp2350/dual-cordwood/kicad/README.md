# Editable KiCad source

`dual-cordwood.kicad_sch` is the current nine-sheet hierarchy. `m0.kicad_sch` and `m1.kicad_sch` implement separate direct-CS0 A-MEM domains. `MemTile.kicad_sym` and `DualCordwood.kicad_sym` contain explicit local symbols; the latter avoids pretending that custom connector pin geometry is an unchanged generic library symbol.

`memtile-a.kicad_sch` is the retained predecessor reference. It is not instantiated in the dual-board hierarchy and must not be substituted for the corrected tile files.

The source includes worker, debug, peer, power, series-conditioning and idle-bias sheets. `pinmap-reva.csv` records actual firmware directions and reserved NC GPIO. `SCHEMATIC-STATUS.md` records native evidence and the remaining boundary.

There is no PCB layout. Do not fabricate from schematic exports or source-contract metadata. The first target is a generic-header electrical article; direct cordwood mating remains contingent on complete measured mechanical data.
