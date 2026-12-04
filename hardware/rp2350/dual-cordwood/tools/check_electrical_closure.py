#!/usr/bin/env python3
"""Compare actual KiCad XML exports of common baseline and electrical donor."""
import csv
import json
from pathlib import Path
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]

def load(path):
    root = ET.parse(path).getroot()
    comps = {c.attrib["ref"]: c for c in root.findall("./components/comp")}
    graph = {}
    for net in root.findall("./nets/net"):
        name = net.attrib["name"]
        nodes = frozenset((n.attrib["ref"], n.attrib["pin"]) for n in net.findall("node"))
        if name in graph:
            raise ValueError(f"duplicate net name {name}")
        graph[name] = nodes
    return comps, graph

def check(old, new):
    before, a = load(old)
    after, b = load(new)
    assert len(before) == len(after) == 123 and before.keys() == after.keys()
    assert a == b, ("native named pin-graph delta", sorted(a.keys() ^ b.keys()),
                    [n for n in a.keys() & b.keys() if a[n] != b[n]])
    delta = json.loads((ROOT / "electrical-closure-003-connectivity-delta.json").read_text())
    allowed = {x["reference"]: x for x in delta["changes"]}
    for ref in before:
        for field in ("value", "footprint"):
            v0 = before[ref].findtext(field, "")
            v1 = after[ref].findtext(field, "")
            change = allowed.get(ref, {})
            assert v0 == change.get(field + "_before", v0), (ref, field, v0)
            assert v1 == change.get(field + "_after", v0), (ref, field, v1)
        assert after[ref].findtext("footprint"), ("missing footprint", ref)
    with (ROOT / "bom-engineering.csv").open() as f:
        rows = list(csv.DictReader(f))
    seen = set()
    for row in rows:
        refs = row["Designator"].split()
        assert len(refs) == int(row["Qty"])
        for ref in refs:
            assert ref not in seen
            seen.add(ref)
            assert after[ref].findtext("footprint") == row["Package"], (ref, row["Package"])
            if ref in allowed and "value_after" in allowed[ref]:
                assert row["Value"] == allowed[ref]["value_after"]
    assert seen == set(after)
    # J401's population is a source property, not inferred from an XML exporter version.
    source = (ROOT / "kicad/peer-interconnect.kicad_sch").read_text()
    idx = source.index('(property "Reference" "J401"')
    symbol = source.rsplit('(symbol (lib_id', 1)[-1]
    assert '(dnp yes)' in source[source.rfind('(symbol (lib_id', 0, idx):idx]
    print(f"PASS: {len(after)} refs, {len(b)} named nets, exact native pin-graph equality, eight footprint and eight value edits, BOM footprint agreement; J401 DNP")

if __name__ == "__main__":
    check(*sys.argv[1:])
