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
sub("if final and label in ('alt-40-region20','alt-80-region20','alt-80-stream20','alt-40-return20'):","if final and c['verify'] and c['clock']==80000000:")
ns={'__name__':'margin_library'}
exec(compile(src,'A/B serial runner','exec'),ns)
cfg=ns['cfg']
def case(name,fast=1,strip=16,buffers=2,fps=0,clock=80000000,seconds=3,logged=0,addr='frame-stream'):
 return name,cfg(clock,clip=0,fps=fps,duration=seconds,address=addr,strip=strip,buffers=buffers,
     instrument=logged,verify=1,stripcrc=1,fastpal=fast)
def matrix(port,phase):
 allm=['full','scanlines','bounds','tiles','merged']
 if port=='COM14':allm=allm[::-1]
 def m(mode,hz,fps):
  return f'dirty-{hz//1000000}-{fps}-{mode}',cfg(hz,clip=0,fps=fps,duration=3,strip=16,buffers=3,transfer='async',update=mode,address='region',instrument=int(fps==20),verify=1,stripcrc=0,fastpal=1,indexstrip=0)
 return [m(mode,80000000,fps) for fps in (0,20) for mode in allm] + [m(mode,40000000,0) for mode in allm]
ns['matrix']=matrix
from concurrent.futures import ThreadPoolExecutor
o=Path(sys.argv[1]);o.mkdir(exist_ok=False)
with ThreadPoolExecutor(2) as ex:out=list(ex.map(lambda p:ns['run_port'](p,'cinematic',o), ['COM13','COM14']))
raise SystemExit(0 if all(out) else 5)

