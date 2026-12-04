"""Independent Rev-A manufacturing evidence. No electrical or F8 authorization."""
from __future__ import annotations
import argparse, csv, hashlib, json, math, re, shutil, subprocess, sys, tempfile, zipfile
from pathlib import Path, PurePosixPath
import xml.etree.ElementTree as ET

HW = Path("hardware/rp2350/dual-cordwood")
POPULATIONS = ("A-SAFE", "A-MEM")
SHA40 = re.compile(r"[0-9a-f]{40}")
SHA64 = re.compile(r"[0-9a-f]{64}")
LAYERS = "F.Cu,In1.Cu,In2.Cu,B.Cu,F.Mask,B.Mask,F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,Edge.Cuts"
REQUIRED = {"README.md","source-manifest.json","gerbers.zip","bom-jlc.csv","cpl-jlc.csv",
            "assembly-drawing.pdf","schematic.pdf","pcb.pdf","population-matrix.csv","testpoints.csv"}
def require(ok, msg):
    if not ok: raise ValueError(msg)
def digest(p):
    h = hashlib.sha256()
    with p.open("rb") as f:
        for b in iter(lambda:f.read(1024*1024), b""): h.update(b)
    return h.hexdigest()
def read_json(p): return json.loads(p.read_text(encoding="utf-8"))
def write_json(p, obj): p.write_text(json.dumps(obj, indent=2, sort_keys=True, allow_nan=False)+"\n", encoding="utf-8")
def git(repo, *args):
    return subprocess.check_output(["git","-C",str(repo),*args], text=True).strip()
def safe_name(s):
    p = PurePosixPath(s)
    require(s and p.parts and s == p.as_posix() and not p.is_absolute() and ".." not in p.parts
            and "\\" not in s and ":" not in s and all(part not in (".","") for part in p.parts), "unsafe path: "+s)
    return p
def inventory(root, skip=()):
    require(root.is_dir(), "missing directory")
    files={}
    for p in sorted(root.rglob("*")):
        require(not p.is_symlink(), "symlink forbidden: "+str(p))
        if p.is_file():
            n=p.relative_to(root).as_posix()
            safe_name(n)
            if n not in skip: files[n]=digest(p)
    return files
def checksums(root, manifest="checksums.sha256"):
    seen={}
    for line in (root/manifest).read_text(encoding="utf-8").splitlines():
        a=line.split(maxsplit=1)
        require(len(a)==2 and SHA64.fullmatch(a[0]), "malformed checksum")
        name=a[1].removeprefix("*"); safe_name(name)
        require(name!=manifest and name not in seen, "duplicate/self checksum: "+name)
        seen[name]=a[0]
    actual=inventory(root,(manifest,))
    require(seen and seen==actual, "checksum coverage or content mismatch: "+str(sorted(set(actual)^set(seen))))
    return seen
def source_identity(repo):
    source,tree=git(repo,"rev-parse","HEAD"),git(repo,"rev-parse","HEAD^{tree}")
    require(SHA40.fullmatch(source) and SHA40.fullmatch(tree),"unresolved source")
    require(not git(repo,"status","--porcelain","--untracked-files=no"),"tracked checkout modified")
    # Reject extra untracked CAD/library files, even ignored ones, in source inputs.
    paths=git(repo,"ls-files",str(HW)).splitlines()
    hashes={}
    for n in paths:
        p=repo/n
        require(p.is_file() and not p.is_symlink(),"missing/symlink source "+n)
        hashes[n]=digest(p)
    require(set(hashes)=={str(HW.as_posix()+"/"+n) for n in inventory(repo/HW)}, "untracked hardware inputs")
    return {"source_commit":source,"source_tree":tree,"hardware_files":hashes}
def rows(path):
    with path.open(newline="", encoding="utf-8-sig") as f:
        r=csv.DictReader(f)
        require(r.fieldnames and len(set(r.fieldnames))==len(r.fieldnames),"bad CSV header "+str(path))
        data=list(r)
    require(data and all(None not in row and all(v is not None for v in row.values()) for row in data),"bad CSV rows "+str(path))
    return data
def refs(value):
    rs=re.split(r"[\s,;]+",value.strip())
    require(rs and all(re.fullmatch(r"[A-Za-z][A-Za-z0-9_-]*[0-9]+",x) for x in rs),"bad designator list "+value)
    require(len(rs)==len(set(rs)),"duplicate designators")
    return rs
def reference_rows(data, key):
    found={}
    for row in data:
        for ref in refs(row[key]):
            require(ref not in found,"duplicate designator "+ref)
            found[ref]=row
    return found
def ledger(hw, population):
    require(population in POPULATIONS,"unimplemented population "+population)
    matrix={r["variant"]:r for r in rows(hw/"population-matrix.csv")}
    require(set(matrix)==set(POPULATIONS)|{"A-PG"} and matrix["A-PG"]["implemented"]=="no","population matrix")
    for variant in POPULATIONS:
        r=matrix[variant]
        require(r["implemented"]=="yes","population not implemented")
        for bank in ("0","1"):
            require(r["RP"+bank]=="POP" and r["STATIC18_"+bank]=="POP" and r["SWITCH18_"+bank]=="ABSENT"
                    and r["PSRAM"+bank]==("POP" if variant=="A-MEM" else "DNP"),"rail/PSRAM population conflict")
    all_refs=reference_rows(rows(hw/"bom-engineering.csv"),"Designator")
    fitted={k:r for k,r in all_refs.items() if population in r["Population"].split()}
    for ref,mpn in {"U1":"RP2350A","U11":"RP2350A","U2":"APS6404L-SQN-SN","U12":"APS6404L-SQN-SN"}.items():
        require(all_refs.get(ref,{}).get("MPN")==mpn,"critical part identity "+ref)
        require((ref in fitted)==(ref in ("U1","U11") or population=="A-MEM"),"critical fit "+ref)
    return all_refs,fitted
def netlist(path):
    root=ET.parse(path).getroot()
    comps={}
    for c in root.findall("./components/comp"):
        ref=c.attrib["ref"]; require(ref not in comps,"duplicate schematic ref")
        comps[ref]=c.findtext("footprint") or ""
    pins={}
    for net in root.findall("./nets/net"):
        for n in net.findall("node"):
            key=(n.attrib["ref"],n.attrib["pin"])
            require(key not in pins,"duplicate schematic pin "+str(key))
            pins[key]=net.attrib["name"]
    require(comps and pins,"empty native netlist")
    return comps,pins
def compare_graph(xml, pcb_refs, pcb_pins, expected):
    comps,pins=netlist(xml)
    require(set(comps)==set(pcb_refs)==set(expected),"schematic/PCB/engineering reference disagreement")
    for ref,fp in comps.items():
        require(fp and fp==pcb_refs[ref],"footprint mismatch "+ref)
    for key,name in pins.items():
        require(pcb_pins.get(key)==name,"net mismatch "+str(key)+": "+str(pcb_pins.get(key))+" != "+name)
    for key,name in pcb_pins.items():
        require(not name or key in pins,"unexpected connected pad "+str(key))
def board_graph(path):
    import pcbnew
    board=pcbnew.LoadBoard(str(path))
    require(board.GetCopperLayerCount()==4,"not a four-layer PCB")
    box=board.GetBoardEdgesBoundingBox()
    require(box.GetWidth()>0 and box.GetHeight()>0,"empty board outline")
    require(any(d.GetLayer()==pcbnew.Edge_Cuts for d in board.GetDrawings()),"missing edge geometry")
    footprints,pins={},{}
    mechanical = {**{f"MH{i}": "MountingHole:MountingHole_2.2mm_M2" for i in range(1,5)},
                  **{f"FID{i}": "Fiducial:Fiducial_1mm_Mask2mm" for i in range(1,4)}}
    seen = set()
    for f in board.GetFootprints():
        ref=f.GetReference()
        require(ref not in seen,"duplicate PCB reference "+ref)
        seen.add(ref)
        ident=f.GetFPIDAsString()
        flags=f.GetAttributes()
        if ref in mechanical:
            required=pcbnew.FP_BOARD_ONLY|pcbnew.FP_EXCLUDE_FROM_BOM|pcbnew.FP_EXCLUDE_FROM_POS_FILES
            require(ident==mechanical[ref] and flags&required==required and all(not p.GetNetname() for p in f.Pads()),"invalid mechanical-only footprint "+ref)
            continue
        require(not flags&pcbnew.FP_BOARD_ONLY,"unexpected board-only electrical footprint "+ref)
        require(bool(flags&pcbnew.FP_DNP)==(ref=="J401"),"electrical DNP mismatch "+ref)
        footprints[ref]=ident
        for p in f.Pads():
            num=p.GetNumber()
            if not num: continue
            key=(ref,num); name=p.GetNetname()
            require(key not in pins or pins[key]==name,"conflicting duplicate pad "+str(key))
            pins[key]=name
    return footprints,pins
def run_logged(out, tag, cmd, cwd):
    result=subprocess.run([str(x) for x in cmd], cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, encoding="utf-8", errors="replace", timeout=300)
    (out/(tag+".log")).write_text(json.dumps({"argv":[str(x) for x in cmd],"exit":result.returncode})+"\n"+result.stdout,encoding="utf-8")
    require(result.returncode==0,tag+" failed; inspect retained log")
    return result.stdout.strip()
def rule_report(path, kind):
    obj=read_json(path)
    require(isinstance(obj,dict) and isinstance(obj.get("kicad_version"),str),"malformed native report")
    if kind=="erc":
        require(isinstance(obj.get("sheets"),list) and obj["sheets"],"missing ERC sheets")
        for sheet in obj["sheets"]:
            require(isinstance(sheet.get("violations"),list) and not sheet["violations"],"ERC violations")
    else:
        for field in ("violations","unconnected_items","schematic_parity"):
            require(isinstance(obj.get(field),list) and not obj[field],"DRC "+field+" absent or nonempty")
def gerber_signature(blob):
    s=blob.decode("ascii")
    require("M02*" in s and "%FS" in s and "%MO" in s,"invalid Gerber framing")
    m=re.search(r"TF\.FileFunction,([^*\r\n]+)\*",s)
    require(m,"missing Gerber X2 layer identity")
    # Ignore only metadata timestamps and line endings, not drawing commands.
    lines=[l.strip() for l in s.splitlines() if "TF.CreationDate," not in l and not l.startswith("G04 Created by")]
    return m[1], hashlib.sha256("\n".join(lines).encode()).hexdigest()
def drill_signature(blob):
    s=blob.decode("ascii")
    require("M48" in s and re.search(r"(?m)^M30\s*$",s) and re.search(r"(?m)^T\d+C[0-9.]+",s),"invalid Excellon tool/header/end")
    require(re.search(r"(?m)^(?:G0[05])?X[-0-9.]+Y[-0-9.]+",s),"no Excellon coordinates")
    return hashlib.sha256("\n".join(l.strip() for l in s.splitlines() if not l.startswith(";")).encode()).hexdigest()
def fab_signatures(items):
    copper,drills={},[]
    for name,blob in items:
        safe_name(name)
        low=name.lower()
        if low.endswith((".gbr",".ger",".gtl",".gbl",".g1",".g2",".gts",".gbs",".gto",".gbo",".gko",".gm1",".gtp",".gbp")):
            k,s=gerber_signature(blob)
            require(k not in copper,"duplicate Gerber function "+k)
            copper[k]=s
        elif low.endswith((".drl",".xln")):
            drills.append(drill_signature(blob))
    required=("Copper,L1,Top","Copper,L2,Inr","Copper,L3,Inr","Copper,L4,Bot",
              "Soldermask,Top","Soldermask,Bot","Legend,Top","Legend,Bot","Profile,")
    require(all(any(k.startswith(v) for k in copper) for v in required),"missing required four-layer fabrication outputs")
    require(drills,"missing parseable drills")
    return copper,sorted(drills)
def zip_items(path):
    with zipfile.ZipFile(path) as z:
        names=set(); items=[]; total=0
        for info in z.infolist():
            if info.is_dir(): continue
            name=info.filename;safe_name(name)
            require(name.casefold() not in names,"duplicate archive path")
            names.add(name.casefold()); total+=info.file_size
            require(total<=256*1024*1024 and ((info.external_attr>>16)&0o170000)!=0o120000,"oversize/symlink archive")
            items.append((name,z.read(info)))
        return items
def number(s):
    v=float(re.sub(r"\s*mm$","",str(s).strip()))
    require(math.isfinite(v),"nonfinite placement")
    return v
def check_assembly(root, fitted, pos_path):
    bom=reference_rows(rows(root/"bom-jlc.csv"),"Designator")
    cpl=reference_rows(rows(root/"cpl-jlc.csv"),"Designator")
    require(set(bom)==set(cpl)==set(fitted),"BOM/CPL/fitted population disagreement")
    native=reference_rows(rows(pos_path),"Ref")
    for ref,r in fitted.items():
        b=bom[ref]; c=cpl[ref]
        if r["MPN"]:
            require(b.get("MPN",b.get("Manufacturer Part Number"))==r["MPN"],"MPN mismatch "+ref)
        if r["LCSC"]:
            require(b.get("LCSC Part #",b.get("LCSC"))==r["LCSC"],"LCSC mismatch "+ref)
        require(ref in native,"missing native placement "+ref)
        n=native[ref]
        require(abs(number(c["Mid X"])-number(n["PosX"]))<=0.02 and abs(number(c["Mid Y"])-number(n["PosY"]))<=0.02,
                "coordinate mismatch "+ref)
        require(c["Layer"].lower() in ("top","bottom") and n["Side"].lower() in ("top","bottom")
                and c["Layer"].lower()==n["Side"].lower(),"side mismatch "+ref)
        require(abs((number(c["Rotation"])-number(n["Rot"])+180)%360-180)<=0.1,
                "rotation mismatch "+ref+"; vendor-specific transforms need separately reviewed contract")
def package_check(root, identity, pop, hw, native_dir, fitted):
    require(REQUIRED<=set(p.name for p in root.iterdir()),"missing release outputs")
    hashes=checksums(root)
    m=read_json(root/"source-manifest.json")
    require(m.get("schema")==1 and m.get("population")==pop and m.get("revision")=="Rev-A-ELECTRICAL","release revision/population mismatch")
    for k in ("source_commit","source_tree","hardware_files"): require(m.get(k)==identity[k],"release identity mismatch "+k)
    require(m.get("kicad_version")==read_json(native_dir/"erc.json")["kicad_version"],"release KiCad version mismatch")
    require(m.get("files")=={k:v for k,v in hashes.items() if k!="source-manifest.json"},"source manifest output inventory mismatch")
    for n in ("population-matrix.csv","testpoints.csv"):
        require(digest(root/n)==digest(hw/n),"stale copied "+n)
    for n in ("assembly-drawing.pdf","schematic.pdf","pcb.pdf"):
        require((root/n).read_bytes().startswith(b"%PDF-"),"invalid PDF header "+n)
    actual=zip_items(root/"gerbers.zip")
    separate=[(p.relative_to(root).as_posix(),p.read_bytes()) for p in (root/"drill").rglob("*") if p.is_file()]
    require(separate,"missing separate drill directory")
    # Some packages include drills in the Gerber archive as well. Compare separate
    # drill files independently; do not count duplicated copies as additional tools.
    actual_g=[(n,b) for n,b in actual if not n.lower().endswith((".drl",".xln"))]
    regenerated=[(p.name,p.read_bytes()) for p in (native_dir/"fab").iterdir() if p.is_file()]
    require(fab_signatures(actual_g+separate)==fab_signatures(regenerated),"fabrication geometry differs from freshly regenerated exports")
    archived_drills=[drill_signature(b) for n,b in actual if n.lower().endswith((".drl",".xln"))]
    if archived_drills: require(sorted(archived_drills)==fab_signatures(regenerated)[1],"archive drill disagreement")
    check_assembly(root,fitted,native_dir/"positions.csv")
    return len(hashes)

def qualify(repo,out,pop,package=None,kicad="kicad-cli"):
    out.mkdir(parents=True,exist_ok=False)
    report={"schema":1,"revision":"Rev-A-ELECTRICAL","population":pop,"disposition":"DRAFT_HOLD",
            "fabrication_authorized":False,"physical_acceptance":False,"checks":{}}
    def gate(name, fn):
        try:
            value=fn()
            report["checks"][name]={"status":"PASS","detail":value}
            return True
        except (ValueError,KeyError,TypeError,AttributeError,ImportError,OSError,ET.ParseError,
                subprocess.SubprocessError,zipfile.BadZipFile,UnicodeError) as e:
            report["checks"][name]={"status":"FAIL","detail":str(e)}
            return False
    def mark(n,s,why): report["checks"][n]={"status":s,"detail":why}
    scratch=tempfile.TemporaryDirectory(prefix="espl-native-cad-")
    hw=Path(scratch.name)/"dual-cordwood"; cad=hw/"kicad"; board=cad/"dual-cordwood.kicad_pcb"; sch=cad/"dual-cordwood.kicad_sch"
    identity={}; expected={}; fitted={}
    def source():
        identity.update(source_identity(repo)); report["identity"]=identity
        shutil.copytree(repo/HW,hw)
        write_json(out/"source-identity.json",identity)
        return "exact tracked hardware input inventory"
    def population():
        a,b=ledger(hw,pop); expected.update(a); fitted.update(b)
        return {"references":len(a),"fitted":len(b)}
    src_ok=gate("source",source)
    pop_ok=gate("population",population) if src_ok else False
    if not src_ok: mark("population","NOT_RUN","source identity not established")
    def schematic():
        require(sch.is_file(),"missing schematic")
        v=run_logged(out,"version",[kicad,"version"],cad)
        require(re.search(r"\b9\.",v),"KiCad 9 required")
        report["kicad_version"]=v
        run_logged(out,"erc",[kicad,"sch","erc","--severity-all","--exit-code-violations","--format","json","-o",out/"erc.json",sch],cad)
        rule_report(out/"erc.json","erc")
        run_logged(out,"netlist",[kicad,"sch","export","netlist","--format","kicadxml","-o",out/"netlist.xml",sch],cad)
        for script in ("check_amem_netlist.py","check_fabric_netlist.py"):
            run_logged(out,script,[sys.executable,hw/"tools"/script,out/"netlist.xml"],hw)
        return "fresh ERC and exported native pin graph"
    sch_ok=gate("native_schematic",schematic) if src_ok else False
    if not src_ok: mark("native_schematic","NOT_RUN","source identity not established")
    pcb_ok=False; export_ok=False
    if not board.is_file():
        mark("native_pcb","HOLD","actual routed PCB absent")
    elif not(sch_ok and pop_ok):
        mark("native_pcb","NOT_RUN","schematic or population gate incomplete")
    else:
        def pcb():
            run_logged(out,"drc",[kicad,"pcb","drc","--schematic-parity","--severity-all","--exit-code-violations","--format","json","-o",out/"drc.json",board],cad)
            rule_report(out/"drc.json","drc")
            a,b=board_graph(board); compare_graph(out/"netlist.xml",a,b,expected)
            return {"footprints":len(a),"numbered_pads":len(b),"copper_layers":4}
        pcb_ok=gate("native_pcb",pcb)
    if pcb_ok:
        def exports():
            fab=out/"fab"; fab.mkdir()
            run_logged(out,"gerber",[kicad,"pcb","export","gerbers","--layers",LAYERS,"--use-drill-file-origin","-o",str(fab)+"/",board],cad)
            run_logged(out,"drill",[kicad,"pcb","export","drill","--format","excellon","--drill-origin","plot","--excellon-units","mm","-o",str(fab)+"/",board],cad)
            run_logged(out,"positions",[kicad,"pcb","export","pos","--format","csv","--units","mm","--use-drill-file-origin","-o",out/"positions.csv",board],cad)
            fab_signatures([(p.name,p.read_bytes()) for p in fab.iterdir() if p.is_file()])
            return "fresh independent fabrication export"
        export_ok=gate("native_exports",exports)
    else: mark("native_exports","NOT_RUN","PCB gate incomplete")
    if package and export_ok:
        gate("release_package",lambda:package_check(package,identity,pop,hw,out,fitted))
    elif package:
        mark("release_package","NOT_RUN","native source/PCB/export evidence unavailable")
    else: mark("release_package","HOLD","no release package supplied")
    policy_path=hw/"first-article-admission-005.json"
    if src_ok and policy_path.is_file():
        policy=read_json(policy_path)
        require(policy["fabrication_authorized"] is False and policy["physical_qualification"]=="NOT_RUN","unsafe admission policy")
        mark("electrical_admission","HOLD",policy["populations"][pop]["disposition"])
    mark("engineering_review","HOLD","order-time stock/assembly eligibility, stackup, SI, pin-1, mechanical and test access require independent review")
    mark("F8","HOLD","explicit owner authorization required")
    mark("P0-P7","NOT_RUN","no physical evidence admitted by this tool")
    report["output_hashes"]=inventory(out)
    write_json(out/"qualification.json",report)
    scratch.cleanup()
    return report
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--repo",type=Path,required=True);p.add_argument("--output",type=Path,required=True)
    p.add_argument("--population",required=True,choices=POPULATIONS);p.add_argument("--package",type=Path)
    p.add_argument("--kicad",default="kicad-cli")
    a=p.parse_args()
    r=qualify(a.repo.resolve(),a.output.resolve(),a.population,a.package.resolve() if a.package else None,a.kicad)
    print(json.dumps(r,indent=2))
    return 1 if any(c["status"]=="FAIL" for c in r["checks"].values()) else 2
if __name__=="__main__": raise SystemExit(main())
