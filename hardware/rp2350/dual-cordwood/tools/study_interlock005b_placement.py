#!/usr/bin/env python3
"""One-tile native placement experiment on COPY of immutable PR21 PCB.
No netlist update, routing, DRC closure, Gerber, or manufacturing authorization.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import subprocess
import pcbnew as k

ROOT=Path(__file__).resolve().parents[1]
LIB=Path("/usr/share/kicad/footprints")
DONOR=ROOT/"retained-pcb-21/dual-cordwood.kicad_pcb"
BLOB="c6397f6cad6f425cc5119f231a79a9f7b772e4a5"
def mm(x):return k.FromMM(float(x))
def pos(v):return (k.ToMM(v.x),k.ToMM(v.y))
def vec(p):return k.VECTOR2I(mm(p[0]),mm(p[1]))
def rect(obj):
    try:b=obj.GetBoundingBox(False,False)
    except TypeError:b=obj.GetBoundingBox()
    return (k.ToMM(b.GetX()),k.ToMM(b.GetY()),k.ToMM(b.GetRight()),k.ToMM(b.GetBottom()))
def grow(r,d):return (r[0]-d,r[1]-d,r[2]+d,r[3]+d)
def move(r,p):return (r[0]+p[0],r[1]+p[1],r[2]+p[0],r[3]+p[1])
def overlap(a,b):return a[0]<b[2] and a[2]>b[0] and a[1]<b[3] and a[3]>b[1]
def bounds(fp):
    # Include body/pads and courtyard drawing boxes; no arbitrary footprint substitute.
    a=[rect(fp)]
    a.extend(rect(x) for x in fp.GraphicalItems() if x.GetLayer() in (k.F_CrtYd,k.B_CrtYd))
    return (min(x[0] for x in a),min(x[1] for x in a),max(x[2] for x in a),max(x[3] for x in a))
def distance(a,b):return math.hypot(a[0]-b[0],a[1]-b[1])
def main():
    ap=argparse.ArgumentParser();ap.add_argument("--out",type=Path,required=True);args=ap.parse_args()
    args.out.mkdir(parents=True,exist_ok=True)
    data=DONOR.read_bytes()
    assert hashlib.sha1(("blob "+str(len(data))+"\0").encode()+data).hexdigest()==BLOB
    board=k.LoadBoard(str(DONOR))
    existing={fp.GetReference():fp for fp in board.GetFootprints()}
    old={ref:(pos(fp.GetPosition()),fp.GetOrientationDegrees()) for ref,fp in existing.items()}
    old_tracks=len(board.GetTracks())
    area=board.GetBoardEdgesBoundingBox()
    left,top=k.ToMM(area.GetX()),k.ToMM(area.GetY())
    right,bottom=left+k.ToMM(area.GetWidth()),top+k.ToMM(area.GetHeight())
    assert 103<=right-left<=105 and 71<=bottom-top<=73,(left,top,right,bottom)
    limit=(left+1,top+1,(left+right)/2-0.5,bottom-1)
    fixed=[grow(bounds(fp),.20) for fp in existing.values()]
    items={}
    for name in ("isolation-005-layout-delta.json","interlock-005b-layout-delta.json"):
        for a in json.loads((ROOT/name).read_text())["added"]:
            if a["tile"]==0:
                assert a["ref"] not in items and a["ref"] not in existing
                items[a["ref"]]=a
    assert len(items)==62,len(items)
    # Largest/critical packages first. Control-plane parts near MCU rather
    # than between native QMI pads. All remain top-side.
    priority=["U4","U5","U51","U108","U52","U53","U58","U101","U103","U109","J601"]
    def key(ref):
        return (0,priority.index(ref)) if ref in priority else (1 if ref.startswith("U") else 2 if ref.startswith("R") else 3,ref)
    mcu=old["U1"][0];ram=old["U2"][0]
    mid=((mcu[0]+ram[0])/2,(mcu[1]+ram[1])/2)
    grid=[(left+x/2,top+y/2) for x in range(2,int((limit[2]-left)*2)) for y in range(2,int((bottom-top-1)*2))]
    placed={};failed=[];footprints={}
    for ref in sorted(items,key=key):
        a=items[ref];lib,name=a["footprint"].split(":",1)
        fp=k.FootprintLoad(str(LIB/(lib+".pretty")),name)
        if fp is None:
            failed.append({"ref":ref,"reason":"library footprint missing","footprint":a["footprint"]});continue
        fp.SetReference(ref);fp.SetValue(a.get("value") or a.get("mpn") or ref)
        actual={pad.GetNumber() for pad in fp.Pads() if pad.GetNumber()}
        expect=set(a["pins"])
        if actual!=expect:
            failed.append({"ref":ref,"reason":"pad-number mismatch","actual":sorted(actual),"expected":sorted(expect)});continue
        target=mid if ref in ("U4","U5","U51","U108") else mcu
        if ref=="J601": target=(left+8,bottom-12)
        candidates=sorted(grid,key=lambda p:(distance(p,target),p))
        offsets=[]
        for angle in (0,90):
            fp.SetPosition(vec((0,0)));fp.SetOrientationDegrees(angle)
            offsets.append((angle,bounds(fp)))
        best=None
        for p in candidates:
            for angle,off in offsets:
                r=move(off,p)
                if r[0]<limit[0] or r[1]<limit[1] or r[2]>limit[2] or r[3]>limit[3]:continue
                if any(overlap(grow(r,.20),b) for b in fixed):continue
                best=(p,angle,r);break
            if best:break
        if best is None:
            failed.append({"ref":ref,"reason":"no free candidate rectangle in tile0 envelope"});continue
        p,angle,r=best
        fp.SetPosition(vec(p));fp.SetOrientationDegrees(angle);board.Add(fp)
        fixed.append(grow(r,.20));footprints[ref]=fp
        placed[ref]={"xy_mm":p,"angle":angle,"footprint":a["footprint"],"actual_pad_numbers":sorted(actual)}
    out=args.out/"tile0-005b-placement-only-NOT-FAB.kicad_pcb"
    assert k.SaveBoard(str(out),board)
    loaded=k.LoadBoard(str(out))
    after={fp.GetReference():fp for fp in loaded.GetFootprints()}
    assert len(after)==len(old)+len(placed)
    assert all((pos(after[r].GetPosition()),after[r].GetOrientationDegrees())==v for r,v in old.items())
    assert len(loaded.GetTracks())==old_tracks
    qmi={}
    for ref in ("U4","U5","U51","U108"):
        if ref in placed:
            p=placed[ref]["xy_mm"]
            qmi[ref]={"center_to_rp_mm":round(distance(p,mcu),3),"center_to_ram_mm":round(distance(p,ram),3)}
    assert DONOR.read_bytes()==data
    report={"source":subprocess.check_output(["git","rev-parse","HEAD"],text=True).strip(),
        "status":"PLACEMENT_ONLY_HOLD" if not failed else "INCOMPLETE_PLACEMENT_HOLD",
        "donor_blob":BLOB,"original_footprints":len(old),"retained_tracks":old_tracks,
        "tile0_added_expected":len(items),"placed":len(placed),"failed":failed,
        "original_placement_unchanged":True,"placement":placed,"qmi_center_distance_not_route":qmi,
        "board_sha256":hashlib.sha256(out.read_bytes()).hexdigest(),
        "limitations":["new footprints intentionally unconnected","retained donor nets obsolete for isolated interface","heuristic rectangle test not native clearance/DRC","does not assess via escape, trace length, capacitance, local decoupling connectivity or manufacturability"],
        "fabrication_authorized":False}
    (args.out/"placement-study.json").write_text(json.dumps(report,indent=2)+"\n")
    print(json.dumps({k:v for k,v in report.items() if k!="placement"},indent=2))
if __name__=="__main__":main()
