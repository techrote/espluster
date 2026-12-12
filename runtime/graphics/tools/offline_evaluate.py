#!/usr/bin/env python3
"""Verify a delivered package and run its Windows host checks; never opens a port."""
import argparse,hashlib,json,pathlib,subprocess,sys,time

TESTS=('graphics_resident_tests','graphics_codec_tests','graphics_temporal_tests','graphics_display_tests',
       'graphics_kernel_tests','graphics_service_tests','graphics_memory_tests','graphics_flash_bank_tests','graphics_scheduler_tests')
def verify(root):
 sums=root/'SHA256SUMS';checked=0
 if not sums.is_file():raise ValueError('package SHA256SUMS missing')
 for line in sums.read_text().splitlines():
  digest,relative=line.split('  ',1);target=(root/relative).resolve()
  if not target.is_relative_to(root) or not target.is_file():raise ValueError('missing/invalid package path: '+relative)
  if hashlib.sha256(target.read_bytes()).hexdigest()!=digest:raise ValueError('package hash differs: '+relative)
  checked+=1
 return checked
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--package',type=pathlib.Path,required=True)
 p.add_argument('--verify-only',action='store_true');p.add_argument('--output',type=pathlib.Path);a=p.parse_args()
 root=a.package.resolve();checked=verify(root);print(f'Package hashes PASS: {checked} files. No device access.')
 if a.verify_only:return
 if sys.platform!='win32':p.error('prebuilt evaluator executables target Windows; use repository CMake tests on other hosts')
 out=(a.output or root/'results'/time.strftime('%Y%m%d-%H%M%S')).resolve();out.mkdir(parents=True,exist_ok=False)
 def binary(name):
  hits=list((root/'artifacts').rglob(name+'.exe'))
  if len(hits)!=1:raise ValueError('expected one Windows executable: '+name)
  return str(hits[0])
 source=root/'source/runtime/graphics';jobs=[(n,[binary(n)]) for n in TESTS]
 console=binary('graphics_memory_console_tests')
 jobs.extend(('console-'+name,[console,name]) for name in ('success','blocked-write','blocked-retirement','format-overflow','owned','install-failure'))
 jobs += [('independent-protocol',[sys.executable,str(source/'tools/test_fabric_client.py'),'--worker',binary('graphics_native_worker'),'--receipt',str(out/'protocol.json')]),
          ('capture-analysis',[sys.executable,str(source/'tools/test_capture_analysis.py')]),
          ('memory-appliance-probe',[sys.executable,str(source/'tools/test_memory_appliance_probe.py')])]
 results=[]
 for name,command in jobs:
  began=time.monotonic();log=out/(name+'.log')
  with log.open('w',encoding='utf-8') as f:
   try:done=subprocess.run(command,cwd=root,stdout=f,stderr=subprocess.STDOUT,timeout=120);code=done.returncode
   except subprocess.TimeoutExpired:code=124;f.write('\nExplicit120-second host test timeout.\n')
  results.append({'name':name,'exit_code':code,'seconds':time.monotonic()-began,'log':log.name});print(name+': '+('PASS' if code==0 else 'FAIL'))
 record={'schema':'espluster.graphics.offline-evaluation.v1','package_files_verified':checked,'physical_devices_opened':False,
         'candidate':json.loads((root/'EVALUATION-CANDIDATE.json').read_text()),'tests':results,'passed':all(x['exit_code']==0 for x in results)}
 (out/'results.json').write_text(json.dumps(record,indent=2)+'\n');print('Results: '+str(out))
 raise SystemExit(0 if record['passed'] else 2)
if __name__=='__main__':main()
