#!/usr/bin/env python3
"""Check native geometry, electrical net assignments, independent links, and DRC."""
from collections import defaultdict
from pathlib import Path
import json, math
import pcbnew as k
ROOT=Path(__file__).resolve().parent
p=ROOT/'CYD-2xSuperMini-100x100-PORTRAIT-P4CLEAR'
b=k.LoadBoard(str(p.with_suffix('.kicad_pcb')))
d=json.loads(p.with_suffix('.drc.json').read_text())
assert not d['violations'] and not d['unconnected_items']
assert b.GetCopperLayerCount()==2
assert k.ToMM(b.GetDesignSettings().GetBoardThickness())==1.6
edges=[x for t in b.GetDrawings() if t.GetLayer()==k.Edge_Cuts for x in [t.GetStart(),t.GetEnd()]]
for axis in ('x','y'):
 vals=[k.ToMM(getattr(p,axis)) for p in edges]
 assert min(vals)==0 and max(vals)==100
outline_rows=[]
for t in b.GetDrawings():
 if t.GetLayer()!=k.Edge_Cuts: continue
 assert t.GetShape()==k.SHAPE_T_SEGMENT
 outline_rows.append(((t.GetStart().x,t.GetStart().y),(t.GetEnd().x,t.GetEnd().y)))
def key(a,c):return tuple(sorted((a,c)))
def mirror(a):return k.FromMM(100)-a[0],a[1]
set_edges={key(a,c) for a,c in outline_rows}
assert len(set_edges)==len(outline_rows)
# Outline and bay pairs mirror exactly; the P1/P3 contact fingers deliberately break
# the symmetry of the large internal opening to match the actual connector positions.
from profile import OUTER
cv=lambda v:tuple(round(x*1000000) for x in v)
outer_native={key(cv(a),cv(c)) for a,c in zip(OUTER,OUTER[1:]+OUTER[:1])}
assert len(outer_native)==16 and outer_native<=set_edges
assert outer_native=={key(mirror(a),mirror(c)) for a,c in outer_native}
non_outer=set_edges-outer_native
unequal=non_outer-{key(mirror(a),mirror(c)) for a,c in non_outer}
assert unequal, "Contact fingers should distinguish P1 and P3."
assert {cv(a) for a in OUTER}=={(cv(a)[0],100000000-cv(a)[1]) for a in OUTER}
neighbours=defaultdict(list)
for a,c in set_edges:neighbours[a].append(c);neighbours[c].append(a)
assert all(len(v)==2 for v in neighbours.values())
remaining=set(neighbours)
areas=[]
while remaining:
 first=min(remaining);prior=None;here=first;path=[]
 while not path or here!=first:
  assert here in remaining
  remaining.remove(here);path.append(here)
  nextnode=next(i for i in neighbours[here] if i!=prior)
  prior,here=here,nextnode
 mmArea=abs(sum(a[0]*c[1]-a[1]*c[0] for a,c in zip(path,path[1:]+path[:1])))/2e12
 areas.append(mmArea)
base=max(areas);void=sum(areas)-base
assert len(areas)==8 and 9786<base<9792
assert 4600<void<6800,(areas,void)
print(f'PASS: mirrored outer Edge.Cuts; 7 milled windows; {void:.2f} mm² open relative to the square envelope ({100*void/10000:.1f}%).')
pads={};names=set();holes=0; mounts=set();foot_a=set();foot_b=set()
for f in b.GetFootprints():
 ref=f.GetReference()
 names.add(ref)
 for z in f.Pads():
  n=z.GetNumber()
  if not n:
   assert ref=='MH' and z.GetAttribute()==k.PAD_ATTRIB_NPTH
   holes+=1; mounts.add((z.GetPosition().x,z.GetPosition().y))
   continue
  rr=ref+'.'+n
  assert rr not in pads
  pads[rr]=z.GetNetname()
  if ref in ('AL','AR'):foot_a.add((z.GetPosition().x,z.GetPosition().y))
  if ref in ('BL','BR'):foot_b.add((z.GetPosition().x,z.GetPosition().y))
assert holes==4 and {x for x,y in mounts}=={29300000,70750000} and {y for x,y in mounts}=={10700000,89300000}
assert foot_a=={mirror(q) for q in foot_b}
assert set(y for x,y in foot_a)=={42380000,57620000}
assert set(y for x,y in foot_b)=={42380000,57620000}
assert set(x for x,y in foot_a)=={round((1.6+1.59+i*2.54)*1000000) for i in range(9)}
assert set(x for x,y in foot_b)=={round((98.4-1.59-i*2.54)*1000000) for i in range(9)}
assert {p.GetNumber() for f in b.GetFootprints() if f.GetReference()=='P1' for p in f.Pads()}=={'VIN','TXD0_NC','RXD0_NC','G'}
assert {p.GetNumber() for f in b.GetFootprints() if f.GetReference()=='P3' for p in f.Pads()}=={'IO21_NC','TX','RX','G'}
assert pads['P1.TXD0_NC']==pads['P1.RXD0_NC']==pads['P3.IO21_NC']==''
print('PASS: two four-position 1.25 mm CYD contact fingers; three explicitly unconnected terminals.')
print('PASS: one S3 each side, mirrored mounting patterns centered on y=50 mm.')
assert sorted([n for n in names if n in ('AL','AR','BL','BR')])==['AL','AR','BL','BR']
assert len([n for n in pads if n.split('.')[0] in ('AL','AR','BL','BR')])==36
def joins(*refs,expected=None):
 found={pads[x] for x in refs}
 assert len(found)==1 and '' not in found,(refs,found)
 if expected:assert found=={expected}
def exact(net,*refs):
 assert {r for r,n in pads.items() if n==net}==set(refs),net
exact('5V_IN','J1.+','C1.+','LK1.IN','LK2.IN','LK3.IN')
exact('GND','J1.-','C1.-','P1.G','P3.G','AR.GND','BR.GND','LK6.MAIN_G')
exact('AUX_5V','J2.+','J3.+')
exact('AUX_GND','J2.-','J3.-','LK6.AUX_G')
for n in range(1,5):exact(f'CN1_RAW_{n}',f'CN1.{n}',f'JC.{n}')
assert pads['LK6.AUX_G']!=pads['LK6.MAIN_G']
print('PASS: four isolated raw CN1 breakouts; AUX 5 V and AUX ground separate from the cluster by default; ground-only link.')
exact('CYD_5V','LK1.OUT','P1.VIN')
exact('A_5V','LK2.OUT','AR.5V')
exact('B_5V','LK3.OUT','BR.5V')
for aa,bb in [
 ('P3.TX','LK4.CTX'),('AL.5','LK4.ARX'),('P3.RX','LK4.CRX'),('AL.4','LK4.ATX'),
 ('AL.6','LK5.ATX'),('BR.12','LK5.BRX'),('AL.7','LK5.ARX'),('BR.13','LK5.BTX')]:
 joins(aa,bb);exact(pads[aa],aa,bb)
assert len({n for key,n in pads.items() if key.startswith(('LK4.','LK5.'))})==8
expect_a={'TXD','RXD','1','2','3','3V3','13','12','11','10','9','8'}
expect_b={'TXD','RXD','1','2','3','4','5','6','7','3V3','11','10','9','8'}
for slot,expected in [('A',expect_a),('B',expect_b)]:
 rows={k.split('.')[1] for k in pads if k.startswith('X'+slot)}
 assert rows==expected,(slot,rows)
 for pin in expected:
  k0=next(x for x in pads if x.startswith('X'+slot) and x.endswith('.'+pin))
  source=k0[1:]
  exact(slot+'_EXT_'+pin,source,k0)
assert pads['AR.3V3']=='A_EXT_3V3' and pads['BR.3V3']=='B_EXT_3V3'
assert all(n not in {'GND','5V_IN','A_5V','B_5V'} for k,n in pads.items() if k.startswith(('XA','XB')))
print('PASS: 26 independently netted breakouts: 12 on A and 14 on B, including separate local 3.3 V taps.')
# Check every 4 mm inner bevel by exact diagonal vectors in the finished artwork.
bevel_count=sum(abs(a[0]-b[0])==abs(a[1]-b[1])==k.FromMM(4) for a,b in non_outer)
assert bevel_count==16,bevel_count
print('PASS: 4 mm bevel set-backs at all 16 corners of the four unused windows.')
vias=[t for t in b.GetTracks() if isinstance(t,k.PCB_VIA)]
assert all(t.GetDrillValue()==k.FromMM(.3) for t in vias)
print(f'{len(vias)} ordinary through vias, if any, at 0.30 mm drill; no filled/capped requirement.')
tracks=defaultdict(list)
for t in b.GetTracks():
 if isinstance(t,k.PCB_VIA):continue
 xy=t.GetEnd()-t.GetStart()
 tracks[t.GetNetname()].append([k.ToMM(t.GetWidth()),k.ToMM(math.hypot(xy.x,xy.y))])
for net in ('5V_IN','CYD_5V','A_5V','B_5V','GND','AUX_5V','AUX_GND'):
 vals=tracks[net]
 mn=min(x[0] for x in vals)
 assert mn>=(.55 if net=='GND' else .8),(net,mn)
 print(f'{net} : min track {mn:g} mm, total routed length {sum(x[1] for x in vals):.1f} mm')
print('PASS: exact 100x100 mm board-edge centerline, 1.6 mm / two layers, four CYD mounts, two 18-pad SuperMini bays.')
print('PASS: one 5 V source with three open branch links; common GND; no 3V3 tie, two crossed UART pairs each breakable.')
print('PASS: KiCad native geometry and continuity. HOLD: physical fit, VIN/P3 continuity, supply and USB-backfeed verification.')
# Check full plated-pad envelope, not just drill centers, against host keepouts.
jc=[z for f in b.GetFootprints() if f.GetReference()=='JC' for z in f.Pads()]
assert len(jc)==4
assert all(z.GetAttribute()==k.PAD_ATTRIB_PTH and k.ToMM(z.GetDrillSize().x)==1 for z in jc)
assert all(k.ToMM(z.GetPosition().x)==24 for z in jc)
assert [round(y,2) for y in sorted(k.ToMM(z.GetPosition().y) for z in jc)]==[60.8,62.8,64.8,66.8]
cyd_gap=min(25.5-k.ToMM(z.GetPosition().x+z.GetSize().x//2) for z in jc)
s3_gap=min(k.ToMM(z.GetPosition().y-z.GetSize().y//2)-59 for z in jc)
assert cyd_gap>=.67 and s3_gap>=.97,(cyd_gap,s3_gap)
print(f'PASS: all four JC plated pads outside CYD and S3 A envelopes; copper-to-envelope gaps {cyd_gap:.3f} mm and {s3_gap:.3f} mm.')
