#!/usr/bin/env python3
"""Collect an already tested host build. No target/device access."""
import argparse,hashlib,json,pathlib,re,shutil,subprocess

ROOT=pathlib.Path(__file__).resolve().parents[3]
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--build',type=pathlib.Path,required=True)
 p.add_argument('--output',type=pathlib.Path,required=True);p.add_argument('--source',required=True);p.add_argument('--compiler-label',required=True);a=p.parse_args()
 if not re.fullmatch('[0-9a-f]{40}',a.source):p.error('exact source required')
 if subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,text=True).strip()!=a.source:p.error('checkout differs from source')
 if subprocess.check_output(['git','status','--porcelain','--untracked-files=normal'],cwd=ROOT,text=True).strip():p.error('final host collection requires a clean checkout')
 b=a.build.resolve();o=a.output.resolve();o.mkdir(parents=True,exist_ok=True)
 test_log=b/'Testing/Temporary/LastTest.log'
 if not test_log.exists():p.error('completed CTest log missing')
 failed=b/'Testing/Temporary/LastTestsFailed.log'
 if failed.exists() and failed.read_text().strip():p.error('failed tests remain; do not package as qualified host build')
 files=[]
 for f in b.rglob('*'):
  if not f.is_file():continue
  name=f.name
  wanted=(name.endswith('.exe') or name in ('graphics_native_worker','graphics_kernel_benchmark') or
          name in ('LastTest.log','independent-protocol.json','CMakeCache.txt','CMakeCCompiler.cmake','CMakeCXXCompiler.cmake'))
  if wanted:
   target=o/f.relative_to(b);target.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(f,target)
   files.append({'path':str(f.relative_to(b)).replace('\\','/'),'bytes':f.stat().st_size,'sha256':sha(f)})
 if not any(pathlib.Path(x['path']).name in ('graphics_native_worker','graphics_native_worker.exe') for x in files):p.error('native worker missing')
 workers=[o/x['path'] for x in files if pathlib.Path(x['path']).name in ('graphics_native_worker','graphics_native_worker.exe')]
 if len(workers)!=1:p.error('ambiguous native worker')
 identity=json.loads(subprocess.check_output([str(workers[0]),'--build-identity'],text=True,timeout=10))
 if identity.get('source_commit')!=a.source:p.error('compiled worker source marker differs')
 receipt={'schema':'espluster.graphics.host-build.v1','source_commit':a.source,'source_tree':subprocess.check_output(['git','rev-parse','HEAD^{tree}'],cwd=ROOT,text=True).strip(),
          'compiler_label':a.compiler_label,'compiled_worker_identity':identity,'measurement_class':'compiled-host-and-host-functional-tests','physical_measurements':False,'files':files}
 (o/'receipt.json').write_text(json.dumps(receipt,indent=2)+'\n');print(json.dumps({'files':len(files),'source':a.source,'output':str(o)}))
if __name__=='__main__':main()
