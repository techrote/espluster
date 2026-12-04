#!/usr/bin/env python3
"""Native KiCad 9 PCB seed. Not a manufacturing release.

All physical connections originate in the native XML netlist. Placement uses
actual library pad geometry; a bounded geometric router attempts real copper.
Failed connections remain explicit. Only native DRC determines connectivity.
"""
import argparse
import faulthandler
faulthandler.enable()
import collections
import csv
import hashlib
import itertools
import json
import math
from pathlib import Path
import xml.etree.ElementTree as ET
import pcbnew as k

ROOT=Path(__file__).resolve().parents[1]
KICAD=ROOT/"kicad"
LIB=Path("/usr/share/kicad/footprints")
W,H=104.,72.
ORIGIN=(30.,30.)
TRACE,GAP,EDGE,VIA,DRILL=.15,.205,.30,.60,.30
# Native CLI reported the effective 0.20 mm clearance. Route above it
# rather than reduce the native DRC requirement. QFN lands are unchanged.
F,B,G,P=k.F_Cu,k.B_Cu,k.In1_Cu,k.In2_Cu
ANCHOR={
    "U1":(26,34,0),"U2":(23.7,24.2,90),"U3":(35,23,0),
    "L1":(29,26.7,180),"Y1":(24,43,0),
    "U11":(78,34,0),"U12":(75.7,24.2,90),"U13":(87,23,0),
    "L11":(81,26.7,180),"Y11":(76,43,0),
    "J101":(4,9,0),"J102":(4,42,0),"J201":(100,9,0),"J202":(100,42,0),
    "J301":(17,57,90),"J302":(69,57,90),"J401":(44,65,90),"J501":(49,5,90),
    "C501":(46,10,0),"C502":(52,10,0),
}
MECH={"MH1":(3,3,0),"MH2":(101,3,0),"MH3":(11,69,0),"MH4":(93,69,0),
      "FID1":(9,4,0),"FID2":(95,4,0),"FID3":(85,68,0)}
QMI=[(60,1,3),(56,6,4),(57,5,5),(59,2,6),(58,3,7),(55,7,8)]

def mm(x): return k.FromMM(float(x))
def vec(p): return k.VECTOR2I(mm(p[0]+ORIGIN[0]),mm(p[1]+ORIGIN[1]))
def xy(v): return (k.ToMM(v.x)-ORIGIN[0],k.ToMM(v.y)-ORIGIN[1])
def sha(path): return hashlib.sha256(path.read_bytes()).hexdigest()
def add(a,b): return a[0]+b[0],a[1]+b[1]
def sub(a,b): return a[0]-b[0],a[1]-b[1]
def dist(a,b): return math.hypot(*sub(a,b))
def cross(a,b): return a[0]*b[1]-a[1]*b[0]
def grow(r,x): return r[0]-x,r[1]-x,r[2]+x,r[3]+x
def move(r,p): return r[0]+p[0],r[1]+p[1],r[2]+p[0],r[3]+p[1]
def overlap(a,b):
    # KiCad integer-nanometre quantization can differ by a few nm between
    # translated bounding boxes and actual placement. Retain all 0.55 mm+
    # body padding; ignore only sub-10-nm numerical tangencies.
    eps=0.00001
    return a[0]<b[2]-eps and a[2]>b[0]+eps and a[1]<b[3]-eps and a[3]>b[1]+eps
def inside(r): return r[0]>=EDGE and r[1]>=EDGE and r[2]<=W-EDGE and r[3]<=H-EDGE
def box(p):
    b=p.GetBoundingBox()
    return k.ToMM(b.GetX())-ORIGIN[0],k.ToMM(b.GetY())-ORIGIN[1],k.ToMM(b.GetRight())-ORIGIN[0],k.ToMM(b.GetBottom())-ORIGIN[1]
def envelope(rs):
    return min(r[0] for r in rs),min(r[1] for r in rs),max(r[2] for r in rs),max(r[3] for r in rs)
def intersects_rect(a,b,r):
    lo,hi=0.,1.
    for x,y,left,right in ((a[0],b[0],r[0],r[2]),(a[1],b[1],r[1],r[3])):
        d=y-x
        if abs(d)<1e-10:
            if not left<=x<=right: return False
        else:
            u,v=sorted(((left-x)/d,(right-x)/d))
            lo,hi=max(lo,u),min(hi,v)
            if lo>hi: return False
    return True
def point_segment(p,a,b):
    d=sub(b,a); q=sub(p,a); dd=d[0]**2+d[1]**2
    u=0 if not dd else max(0,min(1,(q[0]*d[0]+q[1]*d[1])/dd))
    return dist(p,add(a,(u*d[0],u*d[1])))
def segment_distance(a,b,c,d):
    ab,cd=sub(b,a),sub(d,c); den=cross(ab,cd)
    if abs(den)>1e-10 and 0<=cross(sub(c,a),cd)/den<=1 and 0<=cross(sub(c,a),ab)/den<=1: return 0.
    return min(point_segment(a,c,d),point_segment(b,c,d),point_segment(c,a,b),point_segment(d,a,b))
def candidates(a,b):
    dx,dy=sub(b,a); q=min(abs(dx),abs(dy)); sx=1 if dx>=0 else -1; sy=1 if dy>=0 else -1
    paths=[[a,(a[0]+sx*q,a[1]+sy*q),b],[a,(b[0]-sx*q,b[1]-sy*q),b],[a,(a[0],b[1]),b],[a,(b[0],a[1]),b]]
    for d in (0,.6,-.6,1.2,-1.2,2.4,-2.4,4,-4,7,-7,12,-12,18,-18):
        x=(a[0]+b[0])/2+d; y=(a[1]+b[1])/2+d
        paths.extend([[a,(x,a[1]),(x,b[1]),b],[a,(a[0],y),(b[0],y),b]])
    return sorted(paths,key=lambda p:(sum(dist(x,y) for x,y in zip(p,p[1:])),len(p)))

class Layout:
    def __init__(self, netlist, out, evidence):
        self.out=out; self.evidence=evidence
        doc=ET.parse(netlist).getroot()
        self.comps={c.get("ref"):c for c in doc.findall("./components/comp")}
        self.nodes=collections.defaultdict(list); self.pins={}
        for n in doc.findall("./nets/net"):
            for node in n.findall("node"):
                key=node.get("ref"),node.get("pin")
                if key[0] not in self.comps: continue
                assert key not in self.pins
                self.pins[key]=n.get("name"); self.nodes[n.get("name")].append(key)
        with (ROOT/"bom-engineering.csv").open() as f:
            self.bom={r:row for row in csv.DictReader(f) for r in row["Designator"].split()}
        assert set(self.bom)==set(self.comps) and len(self.comps)==123
        self.board=k.BOARD(); self.board.SetCopperLayerCount(4)
        self.nets={}
        for name in sorted(self.nodes):
            n=k.NETINFO_ITEM(self.board,name); self.board.Add(n); self.nets[name]=n
        self.fps={}; self.pad=collections.defaultdict(list); self.lib_sources={}
        self.placed={}; self.bounds={}; self.usage=collections.Counter()
        self.obstacles=[]; self.tracks=[]; self.vias=[]; self.failed=[]

    def load(self,ref,identity,value,component=None):
        lib,name=identity.split(":",1)
        folder=KICAD/"MemTileFootprints.pretty" if lib=="MemTileFootprints" else LIB/(lib+".pretty")
        path=folder/(name+".kicad_mod")
        assert path.is_file(),("missing exact footprint",ref,str(path))
        fp=k.FootprintLoad(str(folder),name)
        assert fp,("unreadable footprint",ref,identity)
        fp.SetFPIDAsString(identity)
        assert fp.GetFPIDAsString()==identity, (ref,identity,fp.GetFPIDAsString())
        fp.SetReference(ref); fp.SetValue(value); fp.Value().SetVisible(False)
        if component is not None:
            sheet=component.find("sheetpath"); stamp=component.findtext("tstamps","").split()
            assert sheet is not None and len(stamp)==1,("schematic path",ref)
            fp.SetPath(k.KIID_PATH(sheet.get("tstamps","").rstrip("/")+"/"+stamp[0]))
            if any(p.get("name")=="dnp" for p in component.findall("property")):
                fp.SetAttributes(fp.GetAttributes()|k.FP_DNP)
        self.board.Add(fp); self.fps[ref]=fp
        self.lib_sources[identity]={"sha256":sha(path),"source":str(path)}
        for p in fp.Pads():
            key=ref,p.GetNumber()
            if key in self.pins:
                p.SetNet(self.nets[self.pins[key]]); self.pad[key].append(p)
        if component is not None:
            required={pin for r,pin in self.pins if r==ref}
            assert required<={p.GetNumber() for p in fp.Pads()},("pad contract",ref)
        return fp

    def geom(self,ref,p,angle):
        fp=self.fps[ref]; fp.SetOrientationDegrees(angle); fp.SetPosition(vec(p))
        rects=[box(q) for q in fp.Pads() if q.GetNumber() or q.GetDrillSize().x]
        if not rects: rects=[(p[0]-.8,p[1]-.8,p[0]+.8,p[1]+.8)]
        return grow(envelope(rects),.85 if ref.startswith(("J","MH")) else .55)

    def place(self,ref,x,y,a):
        bounds=self.geom(ref,(x,y),a)
        colliders=[r for r,b in self.bounds.items() if overlap(bounds,b)]
        assert inside(bounds) and not colliders,("anchor/placement collision",ref,bounds,colliders)
        self.bounds[ref]=bounds; self.placed[ref]=(x,y,a)

    @staticmethod
    def tile(ref):
        n=int(ref[1:])
        if n<200: return int(n>=100)
        if 401<=n<=419: return 0 if n<=408 or n in (417,419) else 1
        if 601<=n<=622: return 0 if n<=610 or n>=621 else 1
        raise ValueError(ref)

    def position(self,key): return xy(self.pad[key][0].GetPosition())
    def targets(self,ref):
        t=self.tile(ref); rp="U1" if not t else "U11"; ram="U2" if not t else "U12"; ldo="U3" if not t else "U13"
        n=int(ref[1:])%100; result=[]
        for (r,pin),net in sorted(self.pins.items()):
            if r!=ref or net=="GND": continue
            pts=[q for q in self.nodes[net] if q[0] in self.placed and q[0]!=ref]
            if not pts: continue
            preferred=[q for q in pts if q[0] in (rp,ram,ldo)]
            if ref.startswith("C") and n in (19,20):
                preferred=[q for q in pts if q[0]==ram] or preferred
            elif ref.startswith("C") and n in (1,2):
                preferred=[q for q in pts if q[0] in (rp,"Y1" if not t else "Y11")] or preferred
            elif ref.startswith("C") and n not in (6,19,20):
                preferred=[q for q in pts if q[0]==rp] or preferred
            q=min(preferred or pts,key=lambda q:(self.usage[q],dist(self.position(q),(26+52*t,34)),q))
            result.append((pin,self.position(q),q))
        return result

    def placement(self):
        for ref,comp in sorted(self.comps.items()):
            identity=comp.findtext("footprint","")
            assert identity and identity==self.bom[ref]["Package"],("footprint/BOM mismatch",ref,identity,self.bom[ref]["Package"])
            self.load(ref,identity,comp.findtext("value",""),comp)
        for ref,pos in ANCHOR.items(): self.place(ref,*pos)
        for ref,pos in MECH.items():
            identity="MountingHole:MountingHole_2.2mm_M2" if ref.startswith("MH") else "Fiducial:Fiducial_1mm_Mask2mm"
            fp=self.load(ref,identity,ref)
            flags=0
            for name in ("FP_BOARD_ONLY","FP_EXCLUDE_FROM_BOM","FP_EXCLUDE_FROM_POS_FILES"): flags|=getattr(k,name,0)
            fp.SetAttributes(fp.GetAttributes()|flags); fp.Reference().SetVisible(False)
            self.place(ref,*pos)
        def order(ref):
            n=int(ref[1:]); a=n%100
            if n<200 and ((ref.startswith("C") and a in (19,20,1,2,3,4,5,6,7,9)) or (ref.startswith("R") and a in (1,2,3,4,5,6,7,8,12))): return (0,n,ref)
            if n<200: return (1,n,ref)
            return (2 if n<500 else 3,n,ref)
        for ref in sorted(set(self.comps)-set(self.placed),key=order):
            t=self.tile(ref); cx=26+52*t; targets=self.targets(ref); origin=targets[0][1] if targets else (cx,34)
            possible=[]
            for angle in (0,90,180,270):
                rect=self.geom(ref,(0,0),angle)
                offsets={p.GetNumber():xy(p.GetPosition()) for p in self.fps[ref].Pads() if p.GetNumber()}
                for i in range(-20,21):
                    for j in range(-20,21):
                        p=(round((origin[0]+i*.65)*20)/20,round((origin[1]+j*.65)*20)/20)
                        if not cx-21<=p[0]<=cx+21 or not 7<=p[1]<=60: continue
                        bb=move(rect,p)
                        if not inside(bb) or any(overlap(bb,b) for b in self.bounds.values()): continue
                        score=sum(dist(add(p,offsets[pin]),q) for pin,q,_ in targets) if targets else dist(p,origin)
                        # Keep a north-facing QMI corridor available for escape.
                        if cx-5<p[0]<cx+1 and 26<p[1]<30 and ref not in ("R3","R4","R5","R6","R7","R8","R103","R104","R105","R106","R107","R108"): score+=12
                        possible.append((score,dist(p,origin),p[0],p[1],angle))
            if not possible:
                rect=self.geom(ref,(0,0),0)
                for x in range(int(cx-20),int(cx+21),2):
                    for y in range(9,61,2):
                        bb=move(rect,(x,y))
                        if inside(bb) and not any(overlap(bb,b) for b in self.bounds.values()):
                            possible.append((100+dist((x,y),origin),dist((x,y),origin),x,y,0))
            assert possible,("placement exhausted",ref)
            for _,_,x,y,a in sorted(possible):
                actual=self.geom(ref,(x,y),a)
                if inside(actual) and not any(overlap(actual,b) for b in self.bounds.values()):
                    self.place(ref,x,y,a)
                    break
            else: raise AssertionError(("all actual placement candidates collided",ref))
            for _,_,q in targets: self.usage[q]+=1
        corners=[(0,0),(W,0),(W,H),(0,H),(0,0)]
        for a,b in zip(corners,corners[1:]):
            line=k.PCB_SHAPE(self.board); line.SetShape(k.SHAPE_T_SEGMENT); line.SetLayer(k.Edge_Cuts)
            line.SetStart(vec(a)); line.SetEnd(vec(b)); line.SetWidth(mm(.05)); self.board.Add(line)
        for label,p in [("ESPLUSTER REV-A DRAFT HOLD",(52,2)),("M0",(26,68)),("M1",(78,68)),
                        ("3V3 IN",(52,8)),("W0",(9,9)),("W1",(9,42)),("W2",(95,9)),("W3",(95,42)),
                        ("SWD M0",(24,62)),("SWD M1",(76,62))]:
            txt=k.PCB_TEXT(self.board); txt.SetLayer(k.F_SilkS); txt.SetText(label); txt.SetPosition(vec(p))
            txt.SetTextSize(k.VECTOR2I(mm(1),mm(1))); txt.SetTextThickness(mm(.15)); self.board.Add(txt)
        for ref,fp in self.fps.items():
            for p in fp.Pads():
                for l in (F,B):
                    if p.IsOnLayer(l): self.obstacles.append((l,p.GetNetname(),box(p)))
        k.SaveBoard(str(self.out),self.board)

    def clear(self,a,b,layer,net):
        if not all(EDGE+TRACE/2<=x<=W-EDGE-TRACE/2 and EDGE+TRACE/2<=y<=H-EDGE-TRACE/2 for x,y in (a,b)): return False
        gap=GAP+TRACE/2
        for l,n,r in self.obstacles:
            if l==layer and n!=net and intersects_rect(a,b,grow(r,gap)): return False
        for l,n,c,d in self.tracks:
            if l==layer and n!=net and segment_distance(a,b,c,d)<GAP+TRACE-1e-8: return False
        return all(n==net or point_segment(p,a,b)>=gap+VIA/2 for n,p in self.vias)

    def path(self,a,b,layer,net):
        for route in candidates(a,b):
            if all(self.clear(x,y,layer,net) for x,y in zip(route,route[1:])): return route
        return None
    def emit(self,path,layer,net):
        for a,b in zip(path,path[1:]):
            if dist(a,b)<1e-6: continue
            tr=k.PCB_TRACK(self.board); tr.SetStart(vec(a)); tr.SetEnd(vec(b)); tr.SetLayer(layer); tr.SetWidth(mm(TRACE))
            tr.SetNet(self.nets[net]); self.board.Add(tr); self.tracks.append((layer,net,a,b))
    def via_clear(self,p,net):
        if not EDGE+VIA/2<=p[0]<=W-EDGE-VIA/2 or not EDGE+VIA/2<=p[1]<=H-EDGE-VIA/2: return False
        if any(intersects_rect(p,p,grow(r,GAP+VIA/2)) for _,_,r in self.obstacles): return False
        if any(n!=net and point_segment(p,a,b)<GAP+VIA/2+TRACE/2 for _,n,a,b in self.tracks): return False
        return all(dist(p,q)>=VIA+GAP for _,q in self.vias)
    def dogbones(self,p,net):
        points=[]
        for radius in (.8,1.,1.3,1.7,2.2,3.,4.):
            for i in range(8):
                a=i*math.pi/4
                q=(round((p[0]+radius*math.cos(a))*20)/20,round((p[1]+radius*math.sin(a))*20)/20)
                if self.via_clear(q,net) and self.clear(p,q,F,net): points.append(q)
            if len(points)>=5: break
        return sorted(set(points),key=lambda q:(dist(p,q),q))[:5]
    def via(self,p,net):
        v=k.PCB_VIA(self.board); v.SetPosition(vec(p)); v.SetViaType(k.VIATYPE_THROUGH); v.SetLayerPair(F,B)
        v.SetWidth(mm(VIA)); v.SetDrill(mm(DRILL)); v.SetNet(self.nets[net]); self.board.Add(v); self.vias.append((net,p))
    def pair(self,a,b,net,front=False):
        p,q=self.position(a),self.position(b)
        if dist(p,q)<1e-6: return True
        route=self.path(p,q,F,net)
        if route: self.emit(route,F,net); return True
        if front: return False
        for u in self.dogbones(p,net):
            for v in self.dogbones(q,net):
                if dist(u,v)<VIA+GAP: continue
                route=self.path(u,v,B,net)
                if route:
                    self.emit([p,u],F,net); self.emit([q,v],F,net); self.via(u,net); self.via(v,net); self.emit(route,B,net)
                    return True
        return False
    def attempt(self,a,b,net,front=False):
        if not self.pair(a,b,net,front): self.failed.append({"net":net,"a":list(a),"b":list(b),"front_only":front})

    def routing(self):
        qmi=set(); critical=set()
        for t,(rp,ram) in enumerate((("U1","U2"),("U11","U12"))):
            for a,b,pull in QMI:
                p=(rp,str(a)); q=(ram,str(b)); rr=("R"+str(pull+100*t),"1")
                net=self.pins[p]; assert self.pins[q]==self.pins[rr]==net
                qmi.add(net); self.attempt(p,q,net,True)
                nearest=min((p,q),key=lambda z:dist(self.position(z),self.position(rr)))
                self.attempt(nearest,rr,net,True)
            for pin in (21,22,46,48,50): critical.add(self.pins[rp,str(pin)])
        for net in sorted(set(self.nodes)-qmi-{"GND","V3V3"},key=lambda n:(n not in critical,len(self.nodes[n]),n)):
            nodes=sorted(set(self.nodes[net])); reached={nodes[0]}; remaining=set(nodes[1:])
            while remaining:
                a,b=min(itertools.product(reached,remaining),key=lambda q:(dist(self.position(q[0]),self.position(q[1])),q))
                self.attempt(a,b,net,net in critical); reached.add(b); remaining.remove(b)
        for net,layer in (("GND",G),("V3V3",P)):
            for key in sorted(self.nodes[net]):
                p=self.pad[key][0]
                if p.IsOnLayer(layer): continue
                pos=self.position(key); options=self.dogbones(pos,net)
                if options: self.emit([pos,options[0]],F,net); self.via(options[0],net)
                else: self.failed.append({"net":net,"a":list(key),"reason":"no legal dogbone; local plane entry requires review"})
        k.SaveBoard(str(self.out),self.board)
        print("ROUTED BOARD SAVED",len(self.tracks),"segments",len(self.vias),"vias",flush=True)

    def planes(self):
        # The board created from scratch segfaulted in the native connectivity/
        # zone stage. Reload the actual saved board/project, build real zones
        # on the unbroken reference and distribution layers, and save before
        # filling. Keep the routed checkpoint and independent report available.
        print("Reloading routed board for zone construction",flush=True)
        board=k.LoadBoard(str(self.out))
        for net,layer in (("GND",G),("V3V3",P)):
            print("Constructing zone",net,flush=True)
            z=k.ZONE(board); z.SetLayer(layer)
            ni=board.FindNet(net)
            assert ni is not None,net
            z.SetNet(ni)
            z.SetLocalClearance(mm(.20)); z.SetMinThickness(mm(.15)); z.SetThermalReliefGap(mm(.25)); z.SetThermalReliefSpokeWidth(mm(.25))
            poly=z.Outline(); poly.NewOutline()
            for p in ((EDGE+.05,EDGE+.05),(W-EDGE-.05,EDGE+.05),(W-EDGE-.05,H-EDGE-.05),(EDGE+.05,H-EDGE-.05)):
                v=vec(p); poly.Append(v.x,v.y)
            board.Add(z)
        k.SaveBoard(str(self.out),board)
        print("Unfilled zone geometry saved; reload for native fill",flush=True)
        board=k.LoadBoard(str(self.out))
        print("Build native connectivity",flush=True)
        board.BuildConnectivity()
        print("Native zone fill",flush=True)
        k.ZONE_FILLER(board).Fill(board.Zones())
        print("Native fill complete",flush=True)
        k.SaveBoard(str(self.out),board)


    def report(self):
        board=k.LoadBoard(str(self.out)); assert board.GetCopperLayerCount()==4
        refs={}; seen={}
        for fp in board.GetFootprints():
            r=fp.GetReference()
            if r not in self.comps: continue
            assert r not in refs; refs[r]=fp
            for p in fp.Pads():
                if not p.GetNumber() or not p.GetNetname(): continue
                key=r,p.GetNumber()
                if key in seen: assert seen[key]==p.GetNetname()
                seen[key]=p.GetNetname()
        assert set(refs)==set(self.comps)
        assert seen==self.pins,("saved PCB pin graph mismatch",sorted(set(seen.items())^set(self.pins.items()))[:20])
        routes=collections.defaultdict(lambda:{"length_mm":0.,"segments":0,"vias":0,"layers":[]})
        for t in board.GetTracks():
            info=routes[t.GetNetname()]
            if isinstance(t,k.PCB_VIA): info["vias"]+=1
            else:
                info["length_mm"]+=k.ToMM(t.GetLength()); info["segments"]+=1
                l=board.GetLayerName(t.GetLayer())
                if l not in info["layers"]: info["layers"].append(l)
        for info in routes.values(): info["length_mm"]=round(info["length_mm"],4)
        report={"status":"DRAFT_HOLD_NOT_FOR_FABRICATION","dimensions_mm":[W,H],"origin_mm":ORIGIN,
                "electrical_references":len(refs),"mechanical_references":len(MECH),"pin_graph":"PASS_NATIVE_RELOAD",
                "netlist_pins":len(seen),"nets":len(self.nets),"tracks":len(self.tracks),"vias":len(self.vias),
                "uncompleted_router_attempts":self.failed,"routes":dict(sorted(routes.items())),
                "footprint_sources":self.lib_sources,"board_sha256":sha(self.out),
                "zones":[{"net":z.GetNetname(),"layer":board.GetLayerName(z.GetLayer())} for z in board.Zones()],
                "limits":["Native DRC is authoritative; router attempts are not native unrouted counts.",
                          "GND/V3V3 inner planes require native filled-zone, continuity and island review; EP, local 1V1/1V8 rail and regulator-loop sizing require manual review.",
                          "Net copper length is not QMI point-to-point delay or SI qualification.",
                          "Dedicated testpoints, passive/connector MPNs and rotation qualification remain open."]}
        self.evidence.mkdir(parents=True,exist_ok=True)
        (self.evidence/"layout-seed.json").write_text(json.dumps(report,indent=2,sort_keys=True)+"\n")
        with (self.evidence/"placement-review.csv").open("w",newline="") as f:
            wr=csv.writer(f); wr.writerow(["ref","value","footprint","x_mm_board_local","y_mm_board_local","kicad_rotation_deg","A-SAFE","A-MEM","LCSC","status"])
            for ref in sorted(refs):
                row=self.bom[ref]; x,y,a=self.placed[ref]
                wr.writerow([ref,row["Value"],row["Package"],x,y,a,"POP" if "A-SAFE" in row["Population"] else "DNP","POP" if "A-MEM" in row["Population"] else "DNP",row["LCSC"],"ENGINEERING_NOT_CPL"])
        print("Native reload graph PASS:",len(refs),"refs;",len(seen),"pins;",len(self.tracks),"tracks;",len(self.vias),"vias;",len(self.failed),"failed router attempts")

if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("netlist",type=Path); p.add_argument("--board",type=Path,default=KICAD/"dual-cordwood.kicad_pcb")
    p.add_argument("--evidence",type=Path,required=True)
    a=p.parse_args(); layout=Layout(a.netlist,a.board,a.evidence)
    layout.placement(); layout.routing(); layout.report(); layout.planes(); layout.report()
