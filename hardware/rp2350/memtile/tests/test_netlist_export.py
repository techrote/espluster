"""Compare actual KiCad XML against the physical graph, ignoring only four
explicit virtual ERC declarations; no real component/NC ignored."""
import sys,json,pathlib,xml.etree.ElementTree as ET
def check(path):
    root=pathlib.Path(__file__).resolve().parents[1]
    g=json.loads((root/'tile.json').read_text())
    expected={}
    allowed_flags={('#FLG0'+str(101+i),'1'):f['net'] for i,f in enumerate(g['power_declarations'])}
    valid_pins=set()
    for c in g['components']:
        for p in c['pins']:
            key=(c['ref'],str(p['n']));valid_pins.add(key)
            if p['net'] is not None: expected.setdefault(p['net'],set()).add(key)
    by_pin={pin:label for label,nodes in expected.items() for pin in nodes}
    observed=[]
    for n in ET.parse(path).getroot().findall('./nets/net'):
        allnodes={(k.attrib['ref'],k.attrib['pin']) for k in n.findall('node')}
        unexpected=allnodes-valid_pins-set(allowed_flags)
        if unexpected: raise SystemExit(f'FAIL unknown node {unexpected}')
        nodes=allnodes & valid_pins
        labels={by_pin[k] for k in nodes if k in by_pin}
        if len(labels)>1:raise SystemExit(f'FAIL unexpected short {labels}: {nodes}')
        for k in allnodes & set(allowed_flags):
            if labels and labels!={allowed_flags[k]}:raise SystemExit(f'FAIL flag {k} on wrong net {labels}')
        if any(k not in by_pin for k in nodes) and len(nodes)>1:raise SystemExit(f'FAIL NC joined: {nodes}')
        if nodes:observed.append(nodes)
    for label,nodes in expected.items():
        if len(nodes)>1 and nodes not in observed:raise SystemExit(f'FAIL {label}: expected {sorted(nodes)}')
    print(f'PASS net groups={len(expected)}; physical graph, only named non-populated ERC declarations allowed')
if __name__=='__main__': check(sys.argv[1])
