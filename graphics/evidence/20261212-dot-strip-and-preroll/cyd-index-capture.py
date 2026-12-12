from pathlib import Path
import os,sys,json
base=Path(os.environ['BENCH_BASE'])
src=(base/'capture_cave_codec_ab.py').read_text()
def sub(a,b):
 global src
 assert src.count(a)==1,a
 src=src.replace(a,b)
sub("        assert st.get('clip')=='crystal-run-corridor-1s-20fps/index8/'+os.environ['GFX_ALT_CODEC']",
    "        assert st.get('clip')=='crystal-run-corridor-1s-20fps/index8/lz4_block'")
sub("or st['instrument']!=bool(c['instrument']):","or st['instrument']!=bool(c['instrument']) or st['strip_crc_before_dma']!=bool(c['stripcrc']) or st['fast_palette']!=bool(c['fastpal']) or st['index_crc_before_dma']!=bool(c['indexstrip']):")
sub("if final and label in ('alt-40-region20','alt-80-region20','alt-80-stream20','alt-40-return20'):","if final and c['verify'] and (c['fps']==20 or (c['fps']>=25 and not final['missed_deadlines'])):")
ns={'__name__':'margin_library'}
exec(compile(src,'A/B serial runner','exec'),ns)
cfg=ns['cfg']
def case(name,fast=1,strip=16,buffers=2,fps=0,clock=80000000,seconds=3,logged=0,addr='frame-stream'):
 return name,cfg(clock,clip=0,fps=fps,duration=seconds,address=addr,strip=strip,buffers=buffers,
     instrument=logged,verify=1,stripcrc=1,fastpal=fast)
def matrix(port,phase):
 def mark(name,index,fps=0,logged=0,seconds=3):
  k,c=case(name,fast=1,strip=16,buffers=3,fps=fps,seconds=seconds,logged=logged)
  return k,c|{'indexstrip':index}
 if len(sys.argv)>3:
  return [mark('index-strip-sustain',1,fps=int(sys.argv[3]),seconds=60)]
 return ([mark(f'idx-profile-{n}',n,fps=20,logged=1) for n in (0,1)]
        +[mark(f'idx-free-{n}',n) for n in (0,1)]
        +[mark(f'idx-{fps}-{n}',n,fps=fps,seconds=5) for fps in (28,29,30,31,32,33) for n in (0,1)])
ns['matrix']=matrix
o=Path(sys.argv[2]);o.mkdir(exist_ok=False)
raise SystemExit(0 if ns['run_port'](sys.argv[1],'cinematic',o) else 5)

