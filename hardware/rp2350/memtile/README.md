# RP2350-MEMTILE-001 — MT-A0 isolated native-QMI tile

[Issue #4](https://github.com/techrote/espluster/issues/4), [programme #3](https://github.com/techrote/espluster/issues/3). **Draft/HOLD. Not fabrication-ready; no authority to power, flash, order or manufacture.**

This is one RP2350A (A4 candidate) + one APS6404L-SQN-SN (8 MiB), 3.3V bank0 and 1.8V QSPI/PSRAM. First design candidate F0 uses an octal passive bus switch for six QMI lines, three-input NAND and defined biases: only RUN high + ARM strap high + GP2 high couple the bus. ARM normally absent. External regulated 3.3V input, independent SWD, UART and 26 GPIO breakout, no USB/flash on this cell. It can be replicated as a hierarchical block on DevBase/HAT/dual/quad. S3 compute clients are not built into this cell.

- **Editable review schematic:** open `memtile-carrier.kicad_sch` in KiCad; child `memtile.kicad_sch`, local `MemTile.kicad_sym`, symbol table, `tile.json`, `pins.csv`, candidate `bom.csv`. Native KiCad 7 source generated deterministically by `node generate_kicad.cjs`; legacy `.sch` files retained as historical draft only. Actual ERC/netlist/footprints must be reviewed. No routed PCB, no claim of manufacturability.
- **Electrical contract:** [ELECTRICAL.md](ELECTRICAL.md) covers source pins, boot options, hazards, power and timing, explicit gate state.
- **Firmware:** pinned Pico SDK 2.2.0, commit a1438dff1d38bd9c65dbd693f0e5db4b9ae91779, RAM-only ELF; safe-idle default plus separately compiled unqualified experimental QMI target. No automatic flash/OTP. `INIT` then exact `DESTROY ALL RAM` command only in experimental build and with manual hardware arm. Destructive test writes and reads full 8 MiB twice, inverted second pattern, uncached untranslated secure alias. STOP is handled only when command loop responsive; independent RUN and disconnect required. **Do not run experimental image before electrical approval and scope evidence.**
- **Tests:** portable diagnostic parser, bounds and pattern tested using GCC and Python; independent structural and timing checks; KiCad and target SDK build require CI or owner toolchain. [EVIDENCE.md](EVIDENCE.md) records actual results.

Build/test commands (no flashing):
~~~sh
python3 -m unittest discover -s hardware/rp2350/memtile/tests -p 'test_*.py' -v
python3 hardware/rp2350/memtile/tests/check_tile.py
export PICO_SDK_PATH=/path/to/pinned/pico-sdk
cmake -S hardware/rp2350/memtile/firmware -B build-mt -DMEMTILE_EXPERIMENTAL=OFF
cmake --build build-mt
# Separate experimental compile only:
cmake -S hardware/rp2350/memtile/firmware -B build-mt-exp -DMEMTILE_EXPERIMENTAL=ON
cmake --build build-mt-exp
~~~
Open native schematic in KiCad, then export XML netlist and compare:
~~~sh
cd hardware/rp2350/memtile
kicad-cli sch export netlist --format kicadxml -o memtile.xml memtile-carrier.kicad_sch
python3 tests/test_netlist_export.py memtile.xml
kicad-cli sch erc --exit-code-violations -o erc.rpt memtile-carrier.kicad_sch
~~~
No waived error or unverified footprint becomes PASS. F1/F2 are alternatives, not DNP variants in this schematic. #9 owns production memory protocol, not the UART diagnostic parser.

## Owner-proposed simpler variant

See [F0-PG / MT-B0](f0-pg/README.md), the separate direct-QMI, common switched-rail candidate. Preserve MT-A0 isolated F0 for comparison. F0-PG has priority for electrical investigation but neither candidate is approved for manufacture. Do not run MT-A0 firmware on MT-B0; enable semantics differ.

## Routed isolated first article

See [first-article/README.md](first-article/README.md) for the four-layer PCB,
native layout checks, first-stage BOM/CPL and the pre-order gates. The board
clears native layout and connectivity checks, but is still on order and
power HOLD. F0-PG is a separate, electrically held schematic. The legacy .sch
files remain historical; use the native .kicad_sch project.
