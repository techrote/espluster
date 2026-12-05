#!/usr/bin/env bash
# Native first-stage DNP manufacturing-file preview, never approval to order.
set -euo pipefail
here="$(cd -- "$(dirname -- "$0")" && pwd)"
src="$(cd -- "$here/.." && pwd)"
out="${1:?Usage: export_review.sh new-absolute-review-directory}"
[[ "$out" == /* && ! -e "$out" ]]
mkdir -p "$out"
bash "$here/replay.sh" "$out/native-evidence"
export XDG_CONFIG_HOME="$out/native-evidence/kicad-config"
export XDG_CACHE_HOME="$out/native-evidence/kicad-cache"
export XDG_DATA_HOME="$out/native-evidence/kicad-data"
work="$(mktemp -d)"
trap 'rm -rf -- "$work"' EXIT
cd "$src"
cp -p memtile-carrier.kicad_{pro,pcb,sch} memtile.kicad_sch MemTile.kicad_sym {fp,sym}-lib-table "$work/"
cp -r MemTileFootprints.pretty "$work/"
sha256sum memtile-carrier.kicad_pcb > "$out/source-pcb-sha256.txt"
cd "$work"
mkdir -p "$out/review-cam" "$out/review-assembly"
kicad-cli pcb drc --schematic-parity --refill-zones --save-board --exit-code-violations \
  --format json -o "$out/native-evidence/filled-for-cam-drc.json" memtile-carrier.kicad_pcb
kicad-cli pcb export pos --side front --smd-only --format csv --units mm \
  -o "$out/native-evidence/native-cpl-all.csv" memtile-carrier.kicad_pcb
python3 "$here/assembly_review.py" "$out/native-evidence/filled-for-cam-drc.json" \
  "$out/native-evidence/native-cpl-all.csv" "$out/review-assembly"
kicad-cli pcb export gerbers --layers F.Cu,In1.Cu,In2.Cu,B.Cu,F.Paste,F.Mask,B.Mask,F.Silkscreen,Edge.Cuts \
  --check-zones --no-x2 -o "$out/review-cam/" memtile-carrier.kicad_pcb
mkdir -p "$work/stencil" "$work/paste-export"
"${KICAD_PYTHON:-/usr/bin/python3}" "$here/stencil_dnp.py" memtile-carrier.kicad_pcb "$work/stencil/memtile-carrier.kicad_pcb"
kicad-cli pcb export gerbers --layers F.Paste --no-x2 -o "$work/paste-export/" "$work/stencil/memtile-carrier.kicad_pcb"
base_flash=$(grep -c "D03\*" "$out/review-cam/memtile-carrier-F_Paste.gtp")
dnp_flash=$(grep -c "D03\*" "$work/paste-export/memtile-carrier-F_Paste.gtp")
test "$((base_flash-dnp_flash))" -eq 8
printf "F.Paste flashes: native %s, U2-DNP %s\n" "$base_flash" "$dnp_flash" > "$out/native-evidence/paste-dnp.txt"
cp "$work/paste-export/memtile-carrier-F_Paste.gtp" "$out/review-cam/"
kicad-cli pcb export drill --excellon-units mm --generate-report \
  --report-path "$out/native-evidence/drill-report.txt" -o "$out/review-cam/" memtile-carrier.kicad_pcb
kicad-cli pcb export pdf --layers F.Fab,F.Silkscreen,Edge.Cuts -o "$out/top-placement.pdf" memtile-carrier.kicad_pcb
kicad-cli sch export pdf -o "$out/schematic.pdf" memtile-carrier.kicad_sch
