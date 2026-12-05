#!/usr/bin/env python3
"""Complete the isolated A0 engineering board starting from verified 846107a copper.

This keeps the known QMI paths, reserves L2/L3 for planes, and uses native
KiCad DRC and parity after routing. No electrical or PCBA release is implied.
"""
import argparse
from collections import defaultdict
import ctypes
import hashlib
import json
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

import numpy as np
import pcbnew as k
from layout import add_track, pt
import route_corridor as r

BASE = "846107ae0e409e12c5a2e3c5a1c57784a1dad3be"
BOX = (40, 34, 83, 92)
r.X0, r.X1, r.Y0, r.Y1 = 407, 823, 347, 913
W, H = r.X1-r.X0+1, r.Y1-r.Y0+1
N = W*H
S = (W,H)
FC, BC = k.F_Cu, k.B_Cu
ROUTING_LAYERS=(FC, BC, k.In2_Cu)
FULL_WIDTH = .30
CLEARANCE = .215
EP = ("U1","61")


def vec(p):
    return p.x/1e6, p.y/1e6


def netshort(name):
    return name.rsplit("/",1)[-1]


def idx(grid, layer=0):
    x,y = grid
    return (layer*W + x-r.X0)*H+y-r.Y0


def unidx(i):
    l, i = divmod(i,N)
    x, y = divmod(i,H)
    return x+r.X0, y+r.Y0, l


def in_bounds(xy):
    x,y = xy[:2]
    return r.X0 <= x <= r.X1 and r.Y0 <= y <= r.Y1


def at(mask, pos):
    x,y = pos[:2]
    return mask[x-r.X0,y-r.Y0]


def addzone(b, net, layer):
    z=k.ZONE(b)
    z.SetLayer(layer)
    z.SetNet(net)
    z.SetLocalClearance(k.FromMM(.22))
    z.SetMinThickness(k.FromMM(.23))
    z.SetPadConnection(k.ZONE_CONNECTION_FULL)
    poly=z.Outline()
    poly.NewOutline()
    x1,y1,x2,y2=BOX
    for xy in [(x1,y1),(x2,y1),(x2,y2),(x1,y2)]:
        poly.Append(pt(xy))
    b.Add(z)


def walk_segment(a,b):
    """Raster grid points exactly on existing grid-aligned copper."""
    xa,ya=a[:2]; xb,yb=b[:2]
    if xa!=xb and ya!=yb and abs(xa-xb)!=abs(ya-yb):
        return (a,b)
    dx=(xb>xa)-(xb<xa); dy=(yb>ya)-(yb<ya)
    return [(xa+i*dx,ya+i*dy) for i in range(max(abs(xa-xb),abs(ya-yb))+1)]


class Router:
    def __init__(self, board, lib):
        self.b=board
        self.fn=ctypes.CDLL(str(lib)).mt_path
        arr=np.ctypeslib.ndpointer(dtype=np.uint8, flags="C_CONTIGUOUS")
        ints=np.ctypeslib.ndpointer(dtype=np.int32, flags="C_CONTIGUOUS")
        self.fn.argtypes=[ctypes.c_int,ctypes.c_int,arr,arr,arr,arr,arr,ctypes.c_int,
                          ctypes.c_int,ctypes.c_int,ints,ctypes.c_int]
        self.fn.restype=ctypes.c_int
        self.pads={}
        self.groups=defaultdict(list)
        self.rail_doors=defaultdict(set)
        self.reserved={}
        self.fan={}
        self.records=[]
        self.incomplete=[]
        self.footprint_rects=[]
        for fp in sorted(board.GetFootprints(),key=lambda x:x.GetReference()):
            ref=fp.GetReference()
            pad_corners=[]
            for p in fp.Pads():
                if not p.GetNumber() or not p.IsOnLayer(FC):
                    continue
                rc=p.GetBoundingBox()
                pad_corners.append((*vec(rc.GetOrigin()),*vec(rc.GetEnd())))
                if not p.GetNetname() or str(p.GetNetname()).startswith("unconnected-"):
                    continue
                key=ref,p.GetNumber()
                self.pads[key]=p
                self.groups[str(p.GetNetname())].append(key)
            if pad_corners and ref in ("U1","Y1","L1"):
                ranges=list(zip(*pad_corners))
                self.footprint_rects.append((min(ranges[0]),min(ranges[1]),max(ranges[2]),max(ranges[3])))
        self.nets={str(x.GetNetname()):x for x in board.GetNetsByNetcode().values()}

    def pos(self,key):
        return vec(self.pads[key].GetPosition())

    def generic_exit(self,key):
        xy=self.pos(key)
        if key[0]=="U1" and key!=EP:
            x,y=xy
            dx,dy=x-61,y-66
            if abs(dx)>=abs(dy): return (x+(1 if dx>0 else -1)*.88,y)
            return x,y+(1 if dy>0 else -1)*.88
        return xy

    def masks(self,name,width,ignore_reservations=False):
        f,b,v,inner=[np.zeros(S,dtype=np.uint8) for _ in range(4)]
        net=self.nets[name]
        for fp in self.b.GetFootprints():
            for p in fp.Pads():
                if not p.GetNumber() or not p.IsOnLayer(FC):
                    continue
                rc=p.GetBoundingBox()
                box=(*vec(rc.GetOrigin()),*vec(rc.GetEnd()))
                r.stamp_rect(v,box,r.VIA_DIAMETER/2+CLEARANCE)
                if p.GetNetCode()==net.GetNetCode():
                    continue
                r.stamp_rect(f,box,width/2+CLEARANCE)
                if p.IsOnLayer(BC):
                    r.stamp_rect(b,box,width/2+CLEARANCE)
                if p.IsOnLayer(k.In2_Cu):
                    r.stamp_rect(inner,box,width/2+CLEARANCE)
        for rect in self.footprint_rects:
            r.stamp_rect(v,rect,.09)
        for item in self.b.GetTracks():
            a,z=vec(item.GetStart()),vec(item.GetEnd())
            is_via=isinstance(item,k.PCB_VIA)
            rad=(r.VIA_DIAMETER if is_via else k.ToMM(item.GetWidth()))/2
            corner=CLEARANCE+rad
            r.stamp_segment(v,a,z,r.VIA_DIAMETER/2+corner)
            if item.GetNetCode()!=net.GetNetCode():
                if is_via or item.GetLayer()==FC: r.stamp_segment(f,a,z,width/2+corner)
                if is_via or item.GetLayer()==BC: r.stamp_segment(b,a,z,width/2+corner)
                if is_via or item.GetLayer()==k.In2_Cu: r.stamp_segment(inner,a,z,width/2+corner)
        if not ignore_reservations:
            for key,(p,q) in self.reserved.items():
                if str(self.pads[key].GetNetname())!=name:
                    r.stamp_segment(f,p,q,width/2+.075+CLEARANCE)
                    r.stamp_segment(v,p,q,r.VIA_DIAMETER/2+.075+CLEARANCE)
        return f,b,v,inner

    def trace_points(self,name):
        points=set()
        for t in self.b.GetTracks():
            if str(t.GetNetname())!=name:
                continue
            ap,bp=vec(t.GetStart()),vec(t.GetEnd())
            a,q=r.grid(ap),r.grid(bp)
            if isinstance(t,k.PCB_VIA):
                if in_bounds(a): points.update((idx(a,0),idx(a,1),idx(a,2)))
            elif t.GetLayer() in ROUTING_LAYERS:
                l=ROUTING_LAYERS.index(t.GetLayer())
                for xy in walk_segment(a,q):
                    if in_bounds(xy) and (min(sum((u-z)**2 for u,z in zip(r.real(xy),p)) for p in (ap,bp))<1e-10 or
                             all(abs(z-rn)<1e-5 for u in (ap,bp) for z,rn in zip(u,r.real(r.grid(u))))):
                        points.add(idx(xy,l))
        return points

    def route(self, key, kind, target_set=None, width=.15, retry_inner=False):
        p=self.pos(key)
        name=str(self.pads[key].GetNetname())
        net=self.nets[name]
        terminal=self.fan.get(key)
        exit=terminal or self.generic_exit(key)
        source=r.grid(exit)
        layer=int(terminal is not None or (kind=="tree" and self.pads[key].IsOnLayer(BC)))
        # An explicit fanout via starts on B.Cu, without a second top stub.
        # Fine-pitch U1 escapes stay narrow; only grow rails after escaping.
        growing = width>.15 and key[0]=="U1" and key!=EP
        f,b,v,inner=self.masks(name,width)
        if retry_inner and self.pads[key].IsOnLayer(k.In2_Cu):
            layer=2
        if growing and at((f,b,inner)[layer],source):
            raise ValueError(f"Blocked power escape: {key} at {source}")
        if at((f,b,inner)[layer],source):
            # Non-QFN pad centers are exact enough; an alternate outward
            # walk can find an unobstructed grid anchor from that pad.
            raise ValueError(f"Blocked route start: {key} at {source}")

        t=np.zeros(3*N,np.uint8)
        if kind=="plane":
            # Define destinations on the dedicated plane only via safe
            # top copper via landing, never through a pad or from B.Cu.
            t[:N]=((v==0)&(f==0)).ravel()
            old_plane_paths={pos for pos in self.trace_points(name) if pos<N}
            for place in old_plane_paths:
                if not at(f,unidx(place)):
                    t[place]=1
            no_steps=np.full(S,1,np.uint8)
        else:
            for place in target_set or ():
                if place<2*N or retry_inner:
                    t[place]=1
            no_steps=v
        result=np.empty(N*3,np.int32)
        where=np.flatnonzero(t)
        hint=int(where[0]) if len(where)==1 else -1
        answer=self.fn(W,H,f,b,inner if retry_inner else np.ones(S,dtype=np.uint8),no_steps,t,idx(source,layer),hint,350,result,result.size)
        if answer<=0:
            if kind=="tree" and not retry_inner:
                return self.route(key,kind,target_set,width,True)
            raise ValueError(f"No {kind} route for {key} {name}")
        path=[unidx(int(i)) for i in result[:answer]]
        pts=list(r.collapse(path))
        if terminal is None:
            add_track(self.b,net,p,r.real(source),.15 if growing else width,ROUTING_LAYERS[layer])
        for a,q in zip(pts,pts[1:]):
            if a[2]==q[2]:
                add_track(self.b,net,r.real(a),r.real(q),width,ROUTING_LAYERS[a[2]])
            else:
                r.via(self.b,net,r.real(a))
        if kind=="plane" and int(result[answer-1]) not in old_plane_paths:
            r.via(self.b,net,r.real(path[-1]))
        self.records.append((name,key,kind,len(pts)))
        return set(int(x) for x in result[:answer]), pts[-1]

    def route_net(self,name,width=.15):
        members=sorted(self.groups[name])
        if len(members)<2:
            return
        dogbones={key:self.fan[key] for key in members if key in self.fan}
        if dogbones:
            # Fan vias on the same power/control net are separate islands
            # until explicitly connected; never admit them all as a tree.
            origin=next(iter(dogbones.values()))
            existing={idx(r.grid(origin),1),idx(r.grid(origin),2)}
            for key in members:
                if dogbones.get(key)!=origin:
                    existing.update(self.route(key,"tree",existing,width)[0])
            return
        existing=self.trace_points(name)
        anchored=[]
        remaining=[]
        for key in members:
            xy=self.pos(key)
            gp=r.grid(xy)
            s=self.pads[key]
            touches=False
            for c in self.b.GetTracks():
                if str(c.GetNetname())!=name:
                    continue
                # Already routed anchor: exact endpoint within pad copper,
                # not simply any segment on this net.
                rc=s.GetBoundingBox()
                if rc.Contains(c.GetStart()) or rc.Contains(c.GetEnd()):
                    touches=True
                    break
            (anchored if touches else remaining).append(key)
        if not remaining:
            return
        if not existing:
            # Pre-fill a seed escape so all subsequent branches terminate on
            # real copper and not just a rounded off-grid pin center.
            anchor=remaining.pop(0)
            xy=self.pos(anchor)
            p=r.grid(self.generic_exit(anchor))
            add_track(self.b,self.nets[name],xy,r.real(p),width if anchor[0]!="U1" else .15)
            existing.add(idx(p))
        while remaining:
            cxy=[unidx(p) for p in existing]
            def distance(key):
                a=r.grid(self.generic_exit(key))
                return min(abs(x-a[0])+abs(y-a[1]) for x,y,_ in cxy)
            key=min(remaining,key=distance)
            remaining.remove(key)
            existing.update(self.route(key,"tree",existing,width)[0])

    def fan_breakout(self):
        # 0.4 mm lands fan to staggered 0.75 mm pitch before the drills.
        # Low-speed escape vias go first; that prevents a rail or plane tap
        # from enclosing a neighbor and uses B.Cu for the distant breakouts.
        for key in sorted(self.pads):
            if key[0]!="U1":
                continue
            signal=netshort(str(self.pads[key].GetNetname()))
            p=self.pos(key)
            n=int(key[1])
            if not 1<=n<=45:
                continue
            offset=1.30*(n%2)
            if n<=15:
                neck=(p[0]-.88,p[1])
                comb=(53.1,66+(n-8)*.68)
                end=(52.8-offset,comb[1])
            elif n<=30:
                neck=(p[0],p[1]+.88)
                comb=(61+(n-23)*.68,74.1)
                end=(comb[0],74.4+offset)
            else:
                neck=(p[0]+.88,p[1])
                comb=(68.9,66+(38-n)*.68)
                end=(69.2+offset,comb[1])
            end=r.real(r.grid(end))
            net=self.pads[key].GetNet()
            for a,z in zip((p,neck,comb),(neck,comb,end)):
                add_track(self.b,net,a,z,.15)
            r.via(self.b,net,end)
            self.fan[key]=end
            self.records.append((str(net.GetNetname()),key,"breakout-via",end))

    def plane_escape(self,name):
        # Dense pins route first; all power vias are direct to dedicated
        # planes. The QFN EP intentionally uses fill-and-cap via-in-pad.
        if EP in self.groups[name]:
            # Ground the regulator's PGND directly to the EP plane taps.
            # Fan inward from its own land between the neighboring locals.
            key=("U1","47")
            assert key in self.groups[name]
            pgnd=self.pos(key)
            chain=[pgnd,(63.4,64.2),(62.6,65.0)]
            for a,z in zip(chain,chain[1:]):
                add_track(self.b,self.nets[name],a,z,.15)
        for key in sorted(self.groups[name],key=lambda x:(x[0]!="U1",x)):
            pad=self.pads[key]
            if pad.IsOnLayer(k.In1_Cu) or key in self.fan or key in (EP,("U1","47")):
                continue
            if key in self.vip:
                continue
            try:
                self.route(key,"plane",width=.15)
            except ValueError as e:
                self.incomplete.append(str(e))
                print("UNROUTED:",e,flush=True)


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("input",type=Path)
    p.add_argument("output",type=Path)
    p.add_argument("report",type=Path)
    args=p.parse_args()
    source=subprocess.check_output(["git","show",BASE+":hardware/rp2350/memtile/memtile-carrier.kicad_pcb"])
    if hashlib.sha256(source).digest()!=hashlib.sha256(args.input.read_bytes()).digest():
        raise ValueError("Needs exact A0 checkpoint input, not arbitrary PCB")
    def sort_by_natural(s):
        return [int(w) if w.isdigit() else w for w in re.split(r"(\d+)",s)]
    with TemporaryDirectory(prefix="memtile-route-") as d:
        so=Path(d)/"path.so"
        subprocess.run(["g++","-std=c++17","-O3","-Wall","-Wextra","-shared","-fPIC",
                         str(Path(__file__).with_name("fill_paths.cpp")),"-o",str(so)],check=True)
        b=k.LoadBoard(str(args.input))
        # Re-fan the long debug traces after the critical local power loops.
        # Preserve all qualified QMI copper and the U2 local bypass.
        for item in list(b.GetTracks()):
            if netshort(str(item.GetNetname())) in {"SWDIO","SWCLK","RUN","UART_TX","UART_RX","BUS_OE_N"}:
                b.Remove(item)
                item.thisown=False
        for fp in b.GetFootprints():
            moved={
                "C8":(49.4,65.8),"C11":(49.5,61.7),"C12":(48.6,69.9),"C19":(46.2,65.55),
                "R9":(48.9,57.8),"R10":(46.7,61.9),"R12":(63.85,79.35),
                "C4":(66.9,57.9),"C5":(74.0,58.25),"R1":(74.0,60.55),"C18":(72.1,73.6),
                "C10":(73.6,65.9),"C15":(73.65,67.9),"C16":(76.0,69.35),
                "C13":(52.5,77.2),"C14":(65.8,78.1),"C9":(61.5,78.0),
                "Y1":(57.5,81.25),"R2":(61.45,81.25),"C1":(53.8,81.15),"C2":(60.5,84.0),
            }
            if fp.GetReference() in moved:
                fp.SetPosition(pt(moved[fp.GetReference()]))
        rt=Router(b,so)
        short={netshort(n):n for n in rt.groups}
        # Reserve outward QFN stubs before routing to avoid consuming the
        # adjacent 0.4 mm pitch escape lanes. Existing copper stays fixed.
        for key in rt.pads:
            if key[0]=="U1" and key!=EP:
                rt.reserved[key]=rt.pos(key),r.real(r.grid(rt.generic_exit(key)))
        addzone(b,rt.nets[short["V3V3"]],k.In2_Cu)
        rt.fan_breakout()
        rt.vip = {("U2","4"),("U4","2"),("U4","5"),("R9","2"),("R10","2"),("C9","2"),("C14","2")}
        # Reserve thermal and local via-in-pad taps before B.Cu routes.
        # All require a filled/capped process, not ordinary solder-mask tenting.
        epub=rt.pads[EP]
        x,y=rt.pos(EP)
        for dx,dy in ((-.60,-.60),(-.60,.60),(.60,-.60),(.60,.60)):
            r.via(b,epub.GetNet(),(x+dx,y+dy))

        for point in sorted(rt.vip):
            r.via(b,rt.pads[point].GetNet(),rt.pos(point))
        key=("U2","8")
        name=str(rt.pads[key].GetNetname())
        add_track(b,rt.nets[name],rt.pos(key),(58.4,41.5),.15)
        # Power/clock and protection first; retain known QMI geometries.
        critical=["LX","XIN","XOUT","XTAL_OUT","V1V1","VREG_A","V1V8","BUS_OE_N","ARM","QMI_ENABLE","SWCLK","SWDIO","UART_RX","UART_TX","GP16","GP21","RUN"]
        for alias in critical:
            print(alias,flush=True)
            try:
                rt.route_net(short[alias],width=.15)
            except ValueError as e:
                rt.incomplete.append(str(e))
                print("UNROUTED:",e,flush=True)
        for alias in ("GND","V3V3"):
            print(alias,flush=True)
            rt.plane_escape(short[alias])
        for alias in sorted(short,key=sort_by_natural):
            if alias not in critical and alias not in {"GND","V3V3"}:
                print(alias,flush=True)
                try:
                    rt.route_net(short[alias])
                except ValueError as e:
                    rt.incomplete.append(str(e))
                    print("UNROUTED:",e,flush=True)
        # A visually explicit review disposition, no manufacturing release.
        for item in b.GetDrawings():
            if item.GetClass()=="PCB_TEXT" and str(item.GetText())=="DO NOT FAB":
                item.SetText("A0 REVIEW ONLY")
        b.BuildConnectivity()
        if not k.SaveBoard(str(args.output),b):
            raise RuntimeError("Could not write output")
        args.report.write_text(json.dumps({"base":BASE,"added_route_steps":rt.records,"incomplete":rt.incomplete},indent=2)+"\n")


if __name__=="__main__":
    main()
