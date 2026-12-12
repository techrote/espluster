from pathlib import Path
from serial.tools.list_ports import comports
from serial import Serial
import time,json,hashlib,csv,statistics,zipfile,sys,math,itertools,os
p=Path(__file__).resolve().parent
z=zipfile.ZipFile(p.parent/'ESPluster-S3-COM18-crystal-run-40-fixture.zip')
f=json.loads(z.read('fixture.json'))
assert hashlib.sha256(z.read('fixture.bin')).hexdigest()==f['transport_sha256']
crcs=[a['rgb_crc32'] for a in f['frames']]
assert len(crcs)==len(set(crcs))==40
port=next((q for q in comports() if q.device==os.environ['ESPL_S3_PORT']),None)
assert port and port.vid==0x303a and port.pid==0x1001
s=Serial(port=None,baudrate=115200,timeout=.038,write_timeout=2)
s.dtr=False;s.rts=False;s.port=port.device;s.open()
rows=[]
stamp=time.strftime('%H%M%S')
e=open(p/f'COM18-palette-{stamp}.ndjson','x',encoding='utf8')
def log(obj):
  line=json.dumps(obj,separators=(',',':'));print(line,flush=True);e.write(line+'\n');e.flush()
def exchange(line, kinds, timeout):
  time.sleep(.235);s.write((line+'\n').encode());s.flush()
  partial=bytearray();got={};t=time.monotonic()+timeout
  while time.monotonic()<t:
    b=s.read(s.in_waiting or 1)
    if not b:continue
    partial.extend(b)
    while b'\n' in partial:
      b,_,partial=partial.partition(b'\n')
      try: j=json.loads(b)
      except Exception:
        if b:log({'kind':'invalid-wire-line','text':b.decode('ascii','replace')})
        continue
      k=j.get('k')
      if k in ('refused','hold','format-overflow'):return j
      if k not in kinds:continue
      got[k]=j
      if len(got)==len(kinds):return got
  log(dict(kind='telemetry-timeout',cmd=line,partial=partial.decode('ascii','replace'),got=got))
  return None
o=None
for i in range(3):
  o=exchange('id',{'id'},2)
  if o:break
assert o and o['id']['id']=='ESPL-S3-LZ4-PALETTE-004' and o['id']['frames']==40 and o['id']['pack']==f['packed_bytes'] and not o['id']['hold'],o
log(o['id']);rom=o['id']['rom_exact']==1
selected=None
def choose(c):
  global selected
  if c==selected:return True
  j=exchange('cfg '+' '.join(map(str,c)),{'cfg'},3)
  if j is None:return False
  if j.get('k')=='hold':raise RuntimeError(j)
  if j.get('k')=='refused':log(dict(requested=list(c),**j));selected=None;return False
  v=j['cfg']
  assert tuple(v[k] for k in ('ps_source','int_stage','int_output','rom_crc'))==c and v['o0_ps']==v['o1_ps']==int(not c[2]),v
  log(v);selected=c;return True
def run(label,c,b,target,n,start=37,attempts=2,armed=False):
  if not choose(c):return
  cmd=f'{"arm" if armed else "bench"} {b} {target} {n} {start}'
  t=max(4,n/(target or 24)+3)
  j=None
  for i in range(attempts):
    j=exchange(cmd,{'bench','cpu','tail','startup'},t)
    if j:break
  if not j: return
  if j.get('k'):raise RuntimeError(j)
  a,cpu,tail=j['bench'],j['cpu'],j['tail']
  digest=0; wraps=0
  for index in range(n):
    k=(start+index)%40
    if index and k==0:wraps+=1
    digest=(((digest<<1)|(digest>>31))&0xffffffff)^crcs[k]
  assert a['r']==cpu['r']==tail['r'] and a['b']==b and a['t']==target and a['n']==n and a['s']==start and a['last']==(start+n-1)%40 and a['wrap']==wraps and a['digest']==digest and not a['hold'],j
  row=dict(kind='verified',phase=label,ps_source=c[0],int_stage=c[1],int_output=c[2],rom_crc=c[3],
           b=b,t=target,n=n,start=start,wraps=wraps,miss=a['miss'],seek_us=a['seek'],elapsed_us=a['us'],
           rate=round(n*1e6/a['us'],5),digest=digest,
           decode_mean_us=round(cpu['decode_sum']/n,3),copy_mean_us=round(cpu['copy_sum']/n,3),
           verify_mean_us=round(cpu['verify_sum']/n,3),wait_mean_us=round(cpu['wait_sum']/n,3),
           decode_max_us=cpu['decode_max'],verify_max_us=cpu['verify_max'],wait_max_us=cpu['wait_max'],
           **{k:v for k,v in tail.items() if k not in ('k','r')})
  q=j['startup']; assert q['r']==a['r'] and q['preroll']==armed and q['cold_first_verified_us']==q['prefill_us']+a['seek'],j
  row.update({k:v for k,v in q.items() if k not in ('k','r')})
  rows.append(row);log(row);return row



mode=None
def rr(m,label,b,target,n,start=37,armed=False):
  global mode
  if m!=mode:
    q=exchange(f'pal {m}',{'pal'},2)
    assert q and q['pal']['m']==m and q['pal']['selftest']==1,q
    log(q['pal']);mode=m
  v=run(f'p{m}-{label}',(0,0,1,1),b,target,n,start,2,armed)
  assert v is not None
  return v
kind=sys.argv[1]
if kind=='quick':
  for m in (0,1,2,2,1,0):
    for b in (1,2):
      rr(m,'uncapped',b,0,120,37)
  for m in (0,1,2):
    rr(m,'seek',2,0,1,17)
    rr(m,'old70',2,70,240,37,True)
    for hz in (75,80,85,90,95,100):
      if rr(m,'frontier',2,hz,240,37,True)['miss']>10:break
elif kind=='sustain':
  hz=int(sys.argv[2]);m=int(sys.argv[3])
  for start in (0,17,39):rr(m,'sustained',2,hz,750,start,True)
  for start in (0,17,39):rr(0,'scalar-control',2,hz,240,start,True)
  if m!=0:
    rr(m,'cadence-cold',2,hz,240,37)
    for start in (0,17,39):rr(m,'direct-seek',2,0,1,start)
else:raise SystemExit(f'wrong campaign: {kind}')
s.close();e.close()
with (p/f'COM18-palette-{stamp}.csv').open('x',newline='',encoding='utf8') as e:
  w=csv.DictWriter(e,fieldnames=list(rows[0]));w.writeheader();w.writerows(rows)
