"""Use: python tests/test_netlist_export.py exported.xml. Not a host unittest."""
import sys,json,pathlib,xml.etree.ElementTree as ET
def check(path):
    root=pathlib.Path(__file__).resolve().parents[1]
    g=json.loads((root/'tile.json').read_text())
    expected={}
    for c in g['components']:
        for p in c['pins']:
            if p['net'] is not None:
                expected.setdefault(p['net'],set()).add((c['ref'],str(p['n'])))
    observed=[]
    for n in ET.parse(path).getroot().findall('./nets/net'):
        nodes={(k.attrib['ref'],k.attrib['pin']) for k in n.findall('node')}
        if nodes: observed.append(nodes)
    by_pin={pin:label for label,nodes in expected.items() for pin in nodes}
    for label,nodes in expected.items():
        if len(nodes)>1 and nodes not in observed:
            raise SystemExit(f'FAIL {label}: expected {sorted(nodes)}')
    for ns in observed:
        labels={by_pin[k] for k in ns if k in by_pin}
        if len(labels)>1: raise SystemExit(f'FAIL unexpected short {labels}: {ns}')
    print(f'PASS net groups={len(expected)}; logical export only')
if __name__=='__main__': check(sys.argv[1])
