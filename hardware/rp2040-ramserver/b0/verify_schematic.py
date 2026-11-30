#!/usr/bin/env python3
"""Compare actual KiCad-exported netlist to the canonical B0 pad graph."""
import json, sys, xml.etree.ElementTree as ET
from collections import defaultdict
from pathlib import Path
d=json.loads(Path(sys.argv[1]).read_text())
expected=defaultdict(set)
physical={p["ref"]:p for p in d["parts"]}
for p in d["parts"]:
    for q in p["pins"]:
        if q["net"]:
            expected[q["net"]].add((p["ref"],q["num"]))
root=ET.parse(sys.argv[2]).getroot()
actual=defaultdict(set)
for net in root.findall("./nets/net"):
    for node in net.findall("node"):
        if node.attrib["ref"] in physical:
            actual[net.attrib["name"].lstrip("/")].add((node.attrib["ref"],node.attrib["pin"]))
assert len(expected)==84, "Unexpected connectivity inventory"
# KiCad creates named unconnected nets for explicitly NC physical pins;
# ignore ONLY those exact marked pins, never ignore real graph mismatches.
nc={(p["ref"],q["num"]) for p in physical.values() for q in p["pins"] if not q["net"]}
for name, pins in list(actual.items()):
    if name.startswith("unconnected-") and len(pins)==1 and pins <= nc:
        del actual[name]
diff=[]
for name in sorted(set(expected)|set(actual)):
    if expected[name]!=actual[name]:
        diff.append({"net":name,"missing":sorted(expected[name]-actual[name]),"extra":sorted(actual[name]-expected[name])})
components={c.attrib["ref"] for c in root.findall("./components/comp")}
missing=set(physical)-components
report={"revision":"B0","physical_components":len(physical),"expected_nets":len(expected),"actual_nets":len(actual),"missing_components":sorted(missing),"differences":diff}
print(json.dumps(report,indent=2))
if missing or diff: sys.exit(1)
