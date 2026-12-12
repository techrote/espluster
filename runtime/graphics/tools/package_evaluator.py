#!/usr/bin/env python3
"""Package exact committed source, prebuilt artifacts and offline visual review.

This helper never compiles, flashes, resets, opens a port or contacts a board.
The input candidate manifest must already identify the independently checked
artifacts. Every supplied artifact byte is compared with its expected digest.
"""
import argparse,copy,hashlib,io,json,pathlib,re,shutil,subprocess,tarfile,zipfile

ROOT=pathlib.Path(__file__).resolve().parents[3]
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source',required=True);p.add_argument('--candidate',type=pathlib.Path,required=True)
 p.add_argument('--artifacts',type=pathlib.Path,required=True);p.add_argument('--corpus',type=pathlib.Path,required=True)
 p.add_argument('--reviewer',type=pathlib.Path,required=True);p.add_argument('--output',type=pathlib.Path,required=True);p.add_argument('--zip',type=pathlib.Path,required=True);a=p.parse_args()
 if not re.fullmatch('[0-9a-f]{40}',a.source):p.error('full source commit required')
 manifest=json.loads(a.candidate.read_text())
 if manifest.get('firmware_source_commit')!=a.source:p.error('candidate/source mismatch')
 if manifest.get('physical_measurements') is not False:p.error('this delivery has no new physical measurements')
 artifact_root=a.artifacts.resolve();entries=manifest.get('artifact_files',[])
 if not entries:p.error('candidate contains no independently collected artifact hashes')
 for entry in entries:
  f=(artifact_root/entry['path']).resolve()
  if not f.is_relative_to(artifact_root) or not f.is_file() or sha(f)!=entry['sha256'] or f.stat().st_size!=entry['bytes']:p.error('artifact mismatch: '+entry['path'])
 out=a.output.resolve();out.mkdir(parents=True,exist_ok=False)
 for entry in entries:
  f=artifact_root/entry['path'];target=out/'artifacts'/entry['path'];target.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(f,target)
 archive=subprocess.check_output(['git','archive',a.source,'runtime','docs/graphics-acceleration-cinematic-streaming-001'],cwd=ROOT)
 with tarfile.open(fileobj=io.BytesIO(archive)) as t:
  for item in t.getmembers():
   if item.issym() or item.islnk() or item.name.startswith('/') or '..' in pathlib.PurePosixPath(item.name).parts:raise ValueError('unexpected source archive member')
  t.extractall(out/'source',filter='data')
 docs=out/'source/docs/graphics-acceleration-cinematic-streaming-001'
 shutil.copy2(a.candidate,out/'EVALUATION-CANDIDATE.json')
 shutil.copy2(a.reviewer,out/'visual-review.html')
 corpus_path=a.corpus.resolve();corpus=json.loads(corpus_path.read_text());selected=next(c for c in corpus['clips'] if c['clip_id']=='crystal-run-corridor-1s-20fps')
 if len(selected['frames'])!=20:raise ValueError('expected twenty-frame authentic fixture')
 reduced=copy.deepcopy(corpus);reduced['clips']=[copy.deepcopy(selected)];reduced['delivery_subset']=True
 destination=out/'corpus';destination.mkdir()
 for frame in selected['frames']:
  for key in ('rgb565_be_path','index8_path','palette_path'):
   source=(corpus_path.parent/frame[key]).resolve()
   if not source.is_relative_to(corpus_path.parent):raise ValueError('corpus path escapes root')
   target=destination/frame[key];target.parent.mkdir(parents=True,exist_ok=True)
   if not target.exists():shutil.copy2(source,target)
  if sha(corpus_path.parent/frame['rgb565_be_path'])!=frame['sha256']:raise ValueError('corpus frame hash mismatch')
 (destination/'manifest.json').write_text(json.dumps(reduced,indent=2)+'\n')
 (out/'README-START-HERE.md').write_text('''# ESPluster graphics laboratory evaluator — Draft/HOLD

This package contains source-matched experimental firmware, Windows host checks,
raw research evidence, a twenty-frame authentic corpus and an offline visual
reviewer. No device operation is authorized by opening this package.

## Start here on Windows

1. Extract the complete ZIP to a normal local directory.
2. Run `03-VERIFY-PACKAGE.cmd` to check every supplied file hash.
3. Run `01-OFFLINE-CHECKS.cmd` with Python3.10+ installed. These checks use only
   local child processes and files. They do not enumerate/open serial ports.
4. Open `02-VISUAL-REVIEW.cmd` or `visual-review.html` in Firefox/another browser.
   Browser animation speed is not an embedded performance measurement.
5. Read the research report and physical campaign document under
   `source/docs/graphics-acceleration-cinematic-streaming-001/`.

The offline launcher exercises the shipped portable graphics suite, console
models, encoded worker and Python capture/appliance checks. Full cross-platform
CTest evidence remains in the candidate's CI receipts. GCC/Clang-only extracted
display-branch checks are not silently claimed as Windows executable tests.

Firmware is under `artifacts/`, labelled by exact profile and build receipt.
80MHz LCD,120MHz PSRAM and optional PIE candidates are experimental; no image is
automatically selected or installed. Board identification, owner authorization,
an exclusive DevRig lease and separately admitted loading/recovery are required.
No flash/reset/wiring/eFuse/OTP/storage action is included in these launchers.

`EVALUATION-CANDIDATE.json` identifies the exact firmware source, SDKs, CI and
artifact hashes. The evidence contains host timings, compiled resources and
labelled historical observations; all new physical measurements remain NOT_RUN.
The authentic20-frame clip loops with an end-to-start camera discontinuity.
''',encoding='utf-8')
 commands={
 '00-START-HERE.cmd':'@echo off\r\nstart "" "%~dp0README-START-HERE.md"\r\n',
 '01-OFFLINE-CHECKS.cmd':'@echo off\r\npy -3 "%~dp0source\\runtime\\graphics\\tools\\offline_evaluate.py" --package "%~dp0."\r\npause\r\n',
 '02-VISUAL-REVIEW.cmd':'@echo off\r\nstart "" "%~dp0visual-review.html"\r\n',
 '03-VERIFY-PACKAGE.cmd':'@echo off\r\npy -3 "%~dp0source\\runtime\\graphics\\tools\\offline_evaluate.py" --package "%~dp0." --verify-only\r\npause\r\n'}
 for name,value in commands.items():(out/name).write_bytes(value.encode('ascii'))
 paths=sorted(x for x in out.rglob('*') if x.is_file())
 (out/'SHA256SUMS').write_text(''.join(sha(x)+'  '+x.relative_to(out).as_posix()+'\n' for x in paths))
 a.zip.parent.mkdir(parents=True,exist_ok=True)
 with zipfile.ZipFile(a.zip,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=6) as z:
  for f in sorted(x for x in out.rglob('*') if x.is_file()):z.write(f,f.relative_to(out).as_posix())
 print(json.dumps({'source':a.source,'files':len(paths)+1,'zip':str(a.zip),'bytes':a.zip.stat().st_size,'sha256':sha(a.zip)}))
if __name__=='__main__':main()
