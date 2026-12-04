#!/usr/bin/env python3
"""Verify native XML exported by KiCad, not the schematic source parser."""
import sys, json, pathlib, xml.etree.ElementTree as ET
root=ET.parse(sys.argv[1]).getroot()
ledger=json.loads((pathlib.Path(__file__).parent/"procurement-005d.json").read_text())
refs={c.attrib["ref"]:c for c in root.findall("./components/comp")}
expected={r["reference"]:r for r in ledger["references"]}
errors=[]
for r,v in expected.items():
    c=refs.get(r)
    if c is None: errors.append("missing "+r);continue
    if c.findtext("value")!=v["value"] or c.findtext("footprint")!=v["footprint"]: errors.append("BOM mismatch "+r)
extra=set(refs)-set(expected)
if extra: errors.append("unexpected "+str(sorted(extra)))
pins={}
for net in root.findall("./nets/net"):
    n=net.attrib["name"]
    for node in net.findall("node"):
        k=(node.attrib["ref"],node.attrib["pin"])
        if k in pins:errors.append("duplicate pin "+str(k))
        pins[k]=n
for t in range(2):
    cpu,ram,nor=(f"U{10*t+i}" for i in (1,2,4))
    pairs=[(36,6),(37,1),(40,5),(41,2),(42,3),(43,7)]
    q_pairs=[(55,7),(56,6),(57,5),(58,3),(59,2),(60,1)]
    def same(a,b,links):
        nets=[]
        for p,q in links:
            x,y=pins.get((a,str(p))),pins.get((b,str(q)))
            if not x or x!=y: errors.append(f"native mismatch {a}:{p} {b}:{q} {x} {y}")
            nets.append(x)
        if len(set(nets))!=len(nets):errors.append("short "+b)
        return set(nets)
    p=same(cpu,ram,pairs);q=same(cpu,nor,q_pairs)
    if p&q: errors.append("PIO/QMI joined "+str(p&q))
    for dev,pin,rail in ((cpu,54,"V3V3"),(ram,8,"V3V3"),(nor,8,"V3V3"),(ram,4,"GND"),(nor,4,"GND")):
        if pins.get((dev,str(pin))) not in (rail,"/"+rail):errors.append(f"rail mismatch {dev}:{pin}")
print(json.dumps({"native_components":len(refs),"errors":errors,"status":"FAIL" if errors else "PASS"},indent=2))
sys.exit(bool(errors))
