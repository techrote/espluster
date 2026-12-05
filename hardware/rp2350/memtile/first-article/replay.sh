#!/usr/bin/env bash
# Recheck the committed board. This does not emit fabrication output.
set -euo pipefail
here="$(cd -- "$(dirname -- "$0")" && pwd)"
out="${1:?Usage: replay.sh new-absolute-evidence-directory}"
[[ "$out" == /* && ! -e "$out" ]]
mkdir -p "$out"
export PYTHONDONTWRITEBYTECODE=1
export XDG_CONFIG_HOME="$out/kicad-config"
export XDG_CACHE_HOME="$out/kicad-cache"
export XDG_DATA_HOME="$out/kicad-data"
version="$(kicad-cli version)"
[[ "$version" == 10.* ]]
printf '%s\n' "$version" > "$out/version.txt"
cfg="$XDG_CONFIG_HOME/kicad/10.0"
mkdir -p "$cfg"
cp "${KICAD_TEMPLATE_DIR:-/usr/share/kicad/template}"/{fp-lib-table,sym-lib-table} "$cfg/"
cd "$here/.."
kicad-cli sch export netlist --format kicadxml -o "$out/a0.xml" memtile-carrier.kicad_sch
python3 tests/test_netlist_export.py "$out/a0.xml"
kicad-cli sch erc --severity-all --exit-code-violations -o "$out/a0.erc" memtile-carrier.kicad_sch
kicad-cli pcb drc --schematic-parity --refill-zones --exit-code-violations --format json -o "$out/a0-drc.json" memtile-carrier.kicad_pcb
"${KICAD_PYTHON:-/usr/bin/python3}" "$here/check_pcb.py" "$out/a0.xml" memtile-carrier.kicad_pcb "$out/a0-drc.json" | tee "$out/a0-layout.json"
cd f0-pg
kicad-cli sch export netlist --format kicadxml -o "$out/f0-pg.xml" memtile-carrier.kicad_sch
python3 tests/test_netlist_export.py "$out/f0-pg.xml"
kicad-cli sch erc --severity-all --exit-code-violations -o "$out/f0-pg.erc" memtile-carrier.kicad_sch
