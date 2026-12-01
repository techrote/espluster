import csv,hashlib,json,pathlib,re,sys
root=pathlib.Path(sys.argv[1]).resolve()
required=["README.md","source-manifest.json","gerbers.zip","bom-jlc.csv","cpl-jlc.csv","assembly-drawing.pdf","schematic.pdf","pcb.pdf","population-matrix.csv","testpoints.csv","checksums.sha256"]
missing=[x for x in required if not (root/x).is_file()]
if missing:raise SystemExit("FAIL missing "+repr(missing))
m=json.loads((root/"source-manifest.json").read_text())
if m.get("schema")!=1 or m.get("erc")!="PASS" or m.get("drc")!="PASS" or m.get("mechanical_measured") is not True:raise SystemExit("FAIL release manifest gates")
if m.get("population")=="A-PG":raise SystemExit("FAIL A-PG is unimplemented; no releasable circuit/BOM")
if m.get("population") not in ("A-SAFE","A-MEM"):raise SystemExit("FAIL population")
for k in ("source_commit","source_tree"):
    if not re.fullmatch("[0-9a-f]{40}",m.get(k,"")):raise SystemExit("FAIL "+k)
hashes={}
for line in (root/"checksums.sha256").read_text().splitlines():
    h,n=line.split(maxsplit=1);n=n.lstrip("*")
    if not re.fullmatch("[0-9a-f]{64}",h) or n=="checksums.sha256" or n in hashes:raise SystemExit("FAIL checksum manifest")
    hashes[n]=h
for n,h in hashes.items():
    p=root/n
    if not p.is_file() or hashlib.sha256(p.read_bytes()).hexdigest()!=h:raise SystemExit("FAIL hash "+n)
for n in required:
    if n!="checksums.sha256" and n not in hashes:raise SystemExit("FAIL unhashed "+n)
bom={r["Designator"] for r in csv.DictReader((root/"bom-jlc.csv").open())}
cpl={r["Designator"] for r in csv.DictReader((root/"cpl-jlc.csv").open())}
if bom!=cpl:raise SystemExit("FAIL BOM/CPL designator mismatch")
print("PASS immutable fabrication package structure/hash/BOM-CPL gates; does not establish electrical qualification")
