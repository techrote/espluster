#!/usr/bin/env python3
"""Independently check native schematic connectivity and assembly membership."""
import csv
import json
import sys
from pathlib import Path
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parent


def expected(contract):
    r = {(dev["ref"], str(i)): "/" + name for dev in contract["components"]
         for i, name in enumerate(dev["pins"], 1)}
    for ref, interface in (("J1", "u4"), ("J2", "aux")):
        r.update({(ref, str(pin["n"])): "/" + pin["net"] for pin in contract[interface] if pin["net"]})
    return r


def compare(doc, expect):
    seen = {}
    for net in doc.findall("nets/net"):
        for node in net.findall("node"):
            key = node.get("ref"), node.get("pin")
            if key in seen:
                raise ValueError(f"Duplicate schematic pin: {key}")
            seen[key] = net.get("name")
    if seen != expect:
        raise ValueError(f"Net contract mismatch: {sorted(set(seen.items()) ^ set(expect.items()))}")
    return len(seen)


def main():
    netlist, drc_path, positions = map(Path, sys.argv[1:4])
    contract = json.loads((ROOT / "connection-contract.json").read_text())
    expect = expected(contract)
    doc = ET.parse(netlist)
    n = compare(doc, expect)

    # Verify the checker itself rejects a touched flash pad and a wrong net.
    for attack in ("flash-contact", "wrong-net"):
        copy = ET.parse(netlist)
        net = copy.find("nets/net")
        if attack == "flash-contact":
            ET.SubElement(net, "node", {"ref": "J1", "pin": "6"})
        else:
            net.attrib["name"] = "/unexpected"
        try:
            compare(copy, expect)
        except ValueError:
            pass
        else:
            raise ValueError("Failed negative fixture: " + attack)

    drc = json.loads(drc_path.read_text())
    for key in ("violations", "unconnected_items", "schematic_parity"):
        if drc[key]:
            raise ValueError(f"Native CAD gate failed: {key}")
    with (ROOT / "bom-candidate.csv").open(newline="") as f:
        rows = list(csv.DictReader(f))
    bom = {p["Designator"] for p in rows}
    with positions.open(newline="") as f:
        cpl = list(csv.DictReader(f))
    assert len(cpl) == len(rows) == len(bom) == 5
    assert all(row["Side"] == "top" for row in cpl)
    assert {row["Ref"] for row in cpl} == bom == {"U1", "C1", "C2", "R1", "R2"}
    assert not contract["release"] and not contract["physical"]
    print(f"PASS: {n} exact native pad-net bindings; two rejection fixtures; five matching BOM/placement refs")
    print("HOLD: host continuity, voltage, reset behaviour and timing NOT RUN; no assembly allocation")


if __name__ == "__main__":
    main()
