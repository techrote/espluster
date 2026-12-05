#!/usr/bin/env python3
"""Preflight review CAM metadata; emit no manufacturing release authorization."""
import argparse
import csv
import json
from pathlib import Path


def read_rows(path):
    with path.open(newline="") as fd:
        return list(csv.DictReader(fd))


def write_rows(path, header, content):
    with path.open("w", newline="") as fd:
        writer = csv.writer(fd, lineterminator="\n")
        writer.writerow(header)
        writer.writerows(content)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("drc", type=Path)
    p.add_argument("position", type=Path, help="native KiCad top SMT position CSV")
    p.add_argument("output", type=Path)
    args = p.parse_args()
    d = json.loads(args.drc.read_text())
    for key in ("violations", "schematic_parity", "unconnected_items"):
        if d.get(key) != []:
            raise SystemExit(f"REFUSED: native check {key!r} is absent or not zero.")
    rows = read_rows(Path(__file__).with_name("assembly-parts-candidate.csv"))
    bom = {r["Designator"]: r for r in rows}
    if len(rows) != len(bom) or len(rows) != 46:
        raise SystemExit("REFUSED: duplicate or missing BOM references.")
    hand_fit = {ref for ref,row in bom.items() if row["Population"] == "hand-fit"}
    if hand_fit != {"J1","J2","J3","J4","C20"}:
        raise SystemExit("REFUSED: incorrect hand population.")
    smt = set(bom)-hand_fit
    positions = read_rows(args.position)
    cpl = {r["Ref"]: r for r in positions}
    if len(cpl) != len(positions) or smt != set(cpl):
        raise SystemExit(f"REFUSED: native placement mismatches {smt ^ set(cpl)}.")
    for ref, row in cpl.items():
        if row["Side"] != "top" or row["Package"] != bom[ref]["Footprint"]:
            raise SystemExit(f"REFUSED: placement side or land pattern differs for {ref}.")
        if not bom[ref]["Catalogue ID"].startswith("C"):
            raise SystemExit(f"REFUSED: missing candidate catalogue identity for {ref}.")
    safe = smt-{"U2"}
    args.output.mkdir(parents=True,exist_ok=True)
    p = args.output
    order = sorted(safe)
    write_rows(p/"BOM-FIRST-STAGE-U2-DNP-REVIEW.csv",
               ["Comment","Designator","Footprint","JLCPCB Part #","Manufacturer Part Number"],
               [(bom[r]["Value"],r,bom[r]["Footprint"],bom[r]["Catalogue ID"],bom[r]["MPN"]) for r in order])
    write_rows(p/"CPL-FIRST-STAGE-U2-DNP-REVIEW.csv",
               ["Designator","Mid X","Mid Y","Layer","Rotation"],
               [(r,cpl[r]["PosX"]+"mm",cpl[r]["PosY"]+"mm","Top",cpl[r]["Rot"]) for r in order])
    write_rows(p/"HAND-FIT-AND-DEFERRED.csv",
               ["Designator","Manufacturer Part Number","Disposition"],
               [(r,bom[r]["MPN"],bom[r]["Population"]) for r in sorted(hand_fit|{"U2"})])
    print("PASS: reusable 46-reference BOM, 41 eligible top SMT positions, 40 first-stage placements, C20 and four headers hand-fit, U2 DNP.")
    print("REVIEW ONLY: verify quote allocation, physical rotations, filled/capped vias and electrical release independently.")


if __name__ == "__main__":
    main()
