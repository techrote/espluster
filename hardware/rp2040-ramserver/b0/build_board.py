#!/usr/bin/env python3
"""Build a real editable KiCad board from B0, using KiCad's installed libraries.
No fabricating exports. This is placement and routing-candidate generation, not sign-off.
"""
import argparse, collections, json, pathlib, re, shutil
import pcbnew as k

ROOT=pathlib.Path(__file__).resolve().parent
def mm(v): return int(round(v*1_000_000))
def xy(x,y): return k.VECTOR2I(mm(x),mm(y))
def load():
    return json.loads((ROOT/"design.json").read_text())
def library(fp):
    lib,name=fp.split(":",1)
    d=pathlib.Path("/usr/share/kicad/footprints")/(lib+".pretty")
    if not (d/(name+".kicad_mod")).exists():
        raise RuntimeError(f"Exact footprint missing: {fp}; do not silently substitute")
    obj=k.FootprintLoad(str(d),name)
    if not obj: raise RuntimeError(fp)
    # KiCad 7 SWIG cannot accept Python str for LIB_ID.SetLibNickname.
    # Geometry is loaded from the exact official library. Restore the full
    # library identifier in the serialized board and reload for verification.
    return obj

def board_make(d,out):
    b=k.BOARD()
    b.SetCopperLayerCount(4)
    nets={}
    for name in sorted({q["net"] for p in d["parts"] for q in p["pins"] if q["net"]}):
        n=k.NETINFO_ITEM(b,name)
        b.Add(n)
        nets[name]=n
    for p in d["parts"]:
        fp=library(p["footprint"])
        fp.SetReference(p["ref"])
        fp.SetValue(p["value"])
        x,y,rot=p["at"]
        fp.SetOrientationDegrees(rot)
        fp.SetPosition(xy(x+10,y+10))
        b.Add(fp)
        expect={q["num"]:q["net"] for q in p["pins"]}
        found=set()
        for pad in fp.Pads():
            n=str(pad.GetNumber())
            if not n: continue  # manufacturer's unnumbered paste apertures
            if n not in expect:
                raise RuntimeError(f"{p['ref']} unexpected numbered pad {n}")
            found.add(n)
            if expect[n]:
                pad.SetNet(nets[expect[n]])
        if found!=set(expect):
            raise RuntimeError(f"{p['ref']} footprint missing pins {set(expect)-found}")
        # Hide value on silkscreen, preserve visible reference where supported.
        fp.Value().SetVisible(False)
        if p.get("assembly","").startswith("DNP"):
            # Not a fitted component. Its pads and nets remain in the board.
            if hasattr(fp,"SetDNP"): fp.SetDNP(True)
    # Edge.Cuts is the actual 64 x 50 mm end-card outline.
    corners=[(10,10),(10+d["width_mm"],10),(10+d["width_mm"],10+d["height_mm"]),(10,10+d["height_mm"])]
    for i,a in enumerate(corners):
        c=corners[(i+1)%4]
        s=k.PCB_SHAPE()
        s.SetShape(k.SHAPE_T_SEGMENT)
        s.SetStart(xy(*a));s.SetEnd(xy(*c))
        s.SetLayer(k.Edge_Cuts);s.SetWidth(mm(.05))
        b.Add(s)
    # Mark prototype only; no mounting holes until owner mechanical review.
    label=k.PCB_TEXT(b)
    label.SetText("ESPluster B0 / HOLD")
    label.SetLayer(k.B_SilkS); label.SetPosition(xy(42,12))
    label.SetTextSize(xy(1,1));label.SetTextThickness(mm(.15))
    if hasattr(label,"SetMirrored"): label.SetMirrored(True)
    b.Add(label)
    b.BuildConnectivity()
    p=out/"b0.kicad_pcb"
    if not k.SaveBoard(str(p),b): raise RuntimeError("SaveBoard")
    s=p.read_text()
    blocks=re.split(r'(\n[ \t]+\(footprint\s+(?:"[^"]*"|[^()\s]+))',s)
    byref={item["ref"]:item["footprint"] for item in d["parts"]}
    seen=set()
    for i in range(1,len(blocks),2):
        m=re.search(r'\(fp_text\s+reference\s+"?([A-Z]+[0-9]+)"?',blocks[i+1])
        if not m:
            m=re.search(r'\(property\s+"Reference"\s+"([A-Z]+[0-9]+)"',blocks[i+1])
        if not m or m.group(1) not in byref: raise RuntimeError("Cannot restore footprint library ID")
        ref=m.group(1)
        seen.add(ref)
        blocks[i]=re.sub(r'(\(footprint\s+).*(d,b):
    expect={p["ref"]:{q["num"]:q["net"] for q in p["pins"]} for p in d["parts"]}
    got={}
    for fp in b.GetFootprints():
        ref=fp.GetReference()
        if ref not in expect: raise RuntimeError("Unexpected ref "+ref)
        m={}
        for pad in fp.Pads():
            n=str(pad.GetNumber())
            if not n: continue
            name=pad.GetNetname() or None
            if n in m and m[n]!=name: raise RuntimeError(f"Duplicated pad conflict {ref}.{n}")
            m[n]=name
        got[ref]=m
    if got!=expect:
        errors=[ref for ref in set(got)|set(expect) if got.get(ref)!=expect.get(ref)]
        raise RuntimeError("Board pad/net mismatch "+repr(errors))
    tracks=list(b.GetTracks())
    lengths=collections.defaultdict(float)
    layers=collections.Counter()
    vias=0
    for t in tracks:
        if isinstance(t,k.PCB_VIA):
            vias+=1
        else:
            layers[b.GetLayerName(t.GetLayer())]+=1
            lengths[t.GetNetname()]+=t.GetLength()/1e6
    report={"revision":"B0","footprints":len(got),"unique_numbered_pads":sum(map(len,got.values())),"net_parity":"PASS","copper_layers":b.GetCopperLayerCount(),"tracks_by_layer":dict(layers),"via_count":vias,"track_length_mm_by_net":dict(sorted(lengths.items()))}
    return report

def plane(b):
    # Fill only a signal-free In1.Cu. An autorouter may not spend this reference plane.
    if any(not isinstance(t,k.PCB_VIA) and t.GetLayer()==k.In1_Cu for t in b.GetTracks()):
        raise RuntimeError("In1.Cu reserved for ground plane; routing violated reservation")
    z=k.ZONE(b)
    z.SetLayer(k.In1_Cu)
    g=b.FindNet("GND")
    if not g: raise RuntimeError("Ground net missing")
    z.SetNet(g)
    z.SetLocalClearance(mm(.15))
    z.SetMinThickness(mm(.18))
    z.SetPadConnection(k.ZONE_CONNECTION_FULL)
    poly=z.Outline()
    poly.NewOutline()
    for x,y in [(10.5,10.5),(73.5,10.5),(73.5,59.5),(10.5,59.5)]:
        poly.Append(mm(x),mm(y))
    b.Add(z)
    b.BuildConnectivity()
    k.ZONE_FILLER(b).Fill(b.Zones())

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--out",type=pathlib.Path,required=True)
    ap.add_argument("--import-session",type=pathlib.Path)
    a=ap.parse_args()
    out=a.out.resolve();out.mkdir(parents=True,exist_ok=True)
    d=load()
    p=out/"b0.kicad_pcb"
    if not a.import_session:
        for name in ("b0.kicad_pro","b0.kicad_dru","b0.kicad_sch","b0.kicad_sym","sym-lib-table"):
            shutil.copyfile(ROOT/name,out/name)
        b=board_make(d,out)
        (out/"placement-parity.json").write_text(json.dumps(check_board(d,b),indent=2))
        # Save actual placement separately before routing.
        shutil.copyfile(p,out/"b0-placement.kicad_pcb")
        if not k.ExportSpecctraDSN(b,str(out/"b0.dsn")):
            raise RuntimeError("KiCad DSN export failed")
        dsn=(out/"b0.dsn").read_text()
        # v2.1 router handles Specctra power layers as non-signal layers.
        # Keep L2 free for a continuous GND reference; use L1/L3/L4 for routes.
        dsn,n=re.subn(r'(\(layer\s+"?In1\.Cu"?\s*\(type\s+)signal',r'\g<1>power',dsn,count=1)
        if n!=1:
            raise RuntimeError("Could not reserve exact In1.Cu reference plane in DSN")
        (out/"b0.dsn").write_text(dsn)
    else:
        b=k.LoadBoard(str(out/"b0-placement.kicad_pcb"))
        if not k.ImportSpecctraSES(b,str(a.import_session.resolve())):
            raise RuntimeError("KiCad SES import failed")
        report=check_board(d,b)
        if not report["tracks_by_layer"]:
            raise RuntimeError("Empty routing session")
        # Always retain the route candidate even if plane/DRC fails.
        k.SaveBoard(str(p),b)
        (out/"routing-parity.json").write_text(json.dumps(report,indent=2))
        plane(b)
        k.SaveBoard(str(p),b)
        (out/"routing-parity.json").write_text(json.dumps(check_board(d,b),indent=2))
if __name__=="__main__": main()
,lambda m:m.group(1)+json.dumps(byref[ref]),blocks[i])
    if seen!=set(byref): raise RuntimeError("Library ID restoration coverage mismatch")
    p.write_text("".join(blocks))
    return k.LoadBoard(str(p))

def check_board(d,b):
    expect={p["ref"]:{q["num"]:q["net"] for q in p["pins"]} for p in d["parts"]}
    got={}
    for fp in b.GetFootprints():
        ref=fp.GetReference()
        if ref not in expect: raise RuntimeError("Unexpected ref "+ref)
        m={}
        for pad in fp.Pads():
            n=str(pad.GetNumber())
            if not n: continue
            name=pad.GetNetname() or None
            if n in m and m[n]!=name: raise RuntimeError(f"Duplicated pad conflict {ref}.{n}")
            m[n]=name
        got[ref]=m
    if got!=expect:
        errors=[ref for ref in set(got)|set(expect) if got.get(ref)!=expect.get(ref)]
        raise RuntimeError("Board pad/net mismatch "+repr(errors))
    tracks=list(b.GetTracks())
    lengths=collections.defaultdict(float)
    layers=collections.Counter()
    vias=0
    for t in tracks:
        if isinstance(t,k.PCB_VIA):
            vias+=1
        else:
            layers[b.GetLayerName(t.GetLayer())]+=1
            lengths[t.GetNetname()]+=t.GetLength()/1e6
    report={"revision":"B0","footprints":len(got),"unique_numbered_pads":sum(map(len,got.values())),"net_parity":"PASS","copper_layers":b.GetCopperLayerCount(),"tracks_by_layer":dict(layers),"via_count":vias,"track_length_mm_by_net":dict(sorted(lengths.items()))}
    return report

def plane(b):
    # Fill only a signal-free In1.Cu. An autorouter may not spend this reference plane.
    if any(not isinstance(t,k.PCB_VIA) and t.GetLayer()==k.In1_Cu for t in b.GetTracks()):
        raise RuntimeError("In1.Cu reserved for ground plane; routing violated reservation")
    z=k.ZONE(b)
    z.SetLayer(k.In1_Cu)
    g=b.FindNet("GND")
    if not g: raise RuntimeError("Ground net missing")
    z.SetNet(g)
    z.SetLocalClearance(mm(.15))
    z.SetMinThickness(mm(.18))
    z.SetPadConnection(k.ZONE_CONNECTION_FULL)
    poly=z.Outline()
    poly.NewOutline()
    for x,y in [(10.5,10.5),(73.5,10.5),(73.5,59.5),(10.5,59.5)]:
        poly.Append(mm(x),mm(y))
    b.Add(z)
    b.BuildConnectivity()
    k.ZONE_FILLER(b).Fill(b.Zones())

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--out",type=pathlib.Path,required=True)
    ap.add_argument("--import-session",type=pathlib.Path)
    a=ap.parse_args()
    out=a.out.resolve();out.mkdir(parents=True,exist_ok=True)
    d=load()
    p=out/"b0.kicad_pcb"
    if not a.import_session:
        for name in ("b0.kicad_pro","b0.kicad_dru","b0.sch","b0-cache.lib","sym-lib-table"):
            shutil.copyfile(ROOT/name,out/name)
        b=board_make(d,out)
        (out/"placement-parity.json").write_text(json.dumps(check_board(d,b),indent=2))
        # Save actual placement separately before routing.
        shutil.copyfile(p,out/"b0-placement.kicad_pcb")
        if not k.ExportSpecctraDSN(b,str(out/"b0.dsn")):
            raise RuntimeError("KiCad DSN export failed")
        dsn=(out/"b0.dsn").read_text()
        # v2.1 router handles Specctra power layers as non-signal layers.
        # Keep L2 free for a continuous GND reference; use L1/L3/L4 for routes.
        dsn,n=re.subn(r'(\(layer\s+"?In1\.Cu"?\s*\(type\s+)signal',r'\g<1>power',dsn,count=1)
        if n!=1:
            raise RuntimeError("Could not reserve exact In1.Cu reference plane in DSN")
        (out/"b0.dsn").write_text(dsn)
    else:
        b=k.LoadBoard(str(out/"b0-placement.kicad_pcb"))
        if not k.ImportSpecctraSES(b,str(a.import_session.resolve())):
            raise RuntimeError("KiCad SES import failed")
        report=check_board(d,b)
        if not report["tracks_by_layer"]:
            raise RuntimeError("Empty routing session")
        # Always retain the route candidate even if plane/DRC fails.
        k.SaveBoard(str(p),b)
        (out/"routing-parity.json").write_text(json.dumps(report,indent=2))
        plane(b)
        k.SaveBoard(str(p),b)
        (out/"routing-parity.json").write_text(json.dumps(check_board(d,b),indent=2))
if __name__=="__main__": main()
