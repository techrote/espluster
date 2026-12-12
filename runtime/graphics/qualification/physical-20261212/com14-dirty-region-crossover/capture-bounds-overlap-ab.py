import sys,os,json,re,time,types
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
home=Path.home()
root=home/'build'/'es-dirtysweep-1212'
lab=home/'espluster-gfx001-physical-20261212'
os.environ['GFX_TEST_BAUD']='230400'
os.environ['GFX_TEST_SOURCE']=(root/'source-tag.txt').read_text().strip()
manifest=json.loads((root/'dirty-shape-manifest.json').read_text())
src=(lab/'capture_cyd_230400_crcgram.py').read_text()
src=src.replace("raise Fault('wrong fixture '+str(clips))","raise Fault('wrong fixture '+str(clips))\n        if [j['id'] for j in clips]!=[j['id'] for j in manifest]: raise Fault('fixture identity mismatch')")
src=src.replace("expect=AUTH_CRC if phase=='cinematic' else crc_ref.get('primary' if c['clip']!=5 else 'entropy')","expect=manifest[c['clip']]['frame_crc32']")
src=src.replace("if phase=='gram' and final:","if phase=='gram' and final:")
src=src.replace("if label=='gram-40000000-full-4-region-0'", "if label=='40000000-full-0'")
src=src.replace("q['gram']=g","q['gram']=g\n                q['gram_exact']=min(g.get('rgb_bad',1),g.get('bgr_bad',1))==0")
src=src.replace("and j.get('run_id')==rid:final=j;break","and j.get('run_id')==rid:final=j;break")
src=src.replace("q['deadline_consistent']=bool(c['fps'] and q['distinct_fps']>=.99*c['fps'] and not any(final[k] for k in ['missed_deadlines','repeated_frames','dropped_frames','failed_frames']))","q['deadline_consistent']=bool(c['fps'] and q['distinct_fps']>=.99*c['fps'] and not any(final[k] for k in ['missed_deadlines','repeated_frames','dropped_frames','failed_frames']))\n                assert final['status']=='COMPLETE_TRANSFER_ONLY' and not final['failed_frames'] and final['completed_transfers']>10")
g={'__name__':'dirtycapture','manifest':manifest}
exec(compile(src,'capture_cyd_230400_crcgram.py','exec'),g)
def matrix(port,phase):
 cfg=g['cfg']
 return [(f'{hz}-{mode}-{i}-{transfer}-{n}',cfg(hz,clip=i,update=mode,transfer=transfer,buffers=buf,duration=3,fps=0))
 for n,(hz,i,mode,transfer,buf) in enumerate([
 (80000000,1,'bounds','async',2),
 (80000000,1,'bounds','blocking',1),
 (80000000,1,'bounds','blocking',1),
 (80000000,1,'bounds','async',2),
 (80000000,1,'merged','async',2),
 (40000000,1,'bounds','async',2),
 (80000000,3,'bounds','blocking',1),
 (80000000,5,'bounds','blocking',1)])]
g['matrix']=matrix
now=time.strftime('%H%M%S',time.gmtime())
out=root/f'physical-{now}'
out.mkdir()
(out/'capture.py').write_text(sys.stdin.read() if False else 'Variant of capture_cyd_230400_crcgram.py, manifest-relative CRC guard.')
(out/'fixture.json').write_text(json.dumps(manifest,indent=2))
print(out, flush=True)
ports=sys.argv[1:]
with ThreadPoolExecutor(len(ports)) as e: results=list(e.map(lambda p:g['run_port'](p,'gram',out),ports))
raise SystemExit(not all(results))

