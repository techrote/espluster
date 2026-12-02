"""Build and verify the owner archive from exact-commit CI artifacts."""
from __future__ import annotations
import argparse
import hashlib
import io
import statistics
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import zipfile
from resident_lab import evaluate, benchmark, write_json

def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()

def verify_checksums(root):
    manifest=root/"SHA256SUMS"
    if not manifest.is_file():
        raise ValueError(f"missing checksums: {root}")
    count=0
    for line in manifest.read_text(encoding="utf-8").splitlines():
        digest,name=line.split(maxsplit=1)
        path=root/name.lstrip("*")
        if not path.resolve().is_relative_to(root.resolve()) or not path.is_file() or sha(path)!=digest:
            raise ValueError(f"checksum mismatch: {path}")
        count+=1
    if not count:
        raise ValueError("empty manifest")
    return count

def git(repo,*args):
    return subprocess.check_output(["git","-C",str(repo),*args],text=True).strip()

def make(repo,binaries,artifacts,output):
    source=git(repo,"rev-parse","HEAD")
    tree=git(repo,"rev-parse","HEAD^{tree}")
    output.mkdir(parents=True,exist_ok=True)
    stage=output/"ESPLUSTER-Resident-Compute-002"
    if stage.exists():
        raise ValueError("refusing to overwrite staged package")
    stage.mkdir()
    bindir=stage/"bin";bindir.mkdir()
    names=["resident_lab","compute_service_tests","compute_kernel_tests","compute_fir_client_tests","compute_resident_client_tests","compute_foundry"]
    for name in names:
        path=binaries/(name+".exe")
        if not path.is_file():
            raise ValueError(f"missing Release native executable: {path}")
        shutil.copy2(path,bindir/path.name)
    tracked=subprocess.check_output(["git","-C",str(repo),"archive","--format=zip",source,
        "runtime/compute","runtime/fabric","docs/resident-compute-002","docs/dual-rp2350-compute-renaissance-001",
        ".github/workflows/dual-rp2350-compute.yml"])
    with zipfile.ZipFile(io.BytesIO(tracked)) as z:
        z.extractall(stage/"source")
    shutil.copy2(repo/"runtime/compute/workloads/resident_lab.py",stage/"resident_lab.py")
    target_root=stage/"targets";target_root.mkdir()
    required=["compute-rp2350-"+x+"-build-only" for x in ("qmi-safe","qmi-experimental","transport","machine-safe","machine-experimental")]
    required+=["compute-esp32s3-"+x+"-build-only" for x in ("CRC","FIR","RESIDENT")]
    evidence=[]
    for name in required:
        src=artifacts/name
        checks=verify_checksums(src)
        ids=(src/"source.txt").read_text(encoding="utf-8").splitlines()
        if ids!=[source,tree]:
            raise ValueError(f"target identity mismatch {name}: {ids}")
        shutil.copytree(src,target_root/name)
        evidence.append({"artifact":name,"source":source,"tree":tree,"verified_checksum_entries":checks})
    for cc in ("gcc","clang","msvc"):
        name="compute-host-"+cc+"-evidence"
        shutil.copytree(artifacts/name,stage/"host-evidence"/name)
    lab=stage/"laboratory"
    report,oracle=evaluate(bindir/"resident_lab.exe",lab)
    rows=benchmark(bindir/"resident_lab.exe",lab/"benchmarks")
    print("RESIDENT_LAB_REPORT "+json.dumps(report,sort_keys=True))
    print("RESIDENT_ORACLES "+json.dumps(oracle,sort_keys=True))
    sched=json.loads((lab/"scheduling.json").read_text(encoding="utf-8"))
    print("RESIDENT_SCHEDULING_512 "+json.dumps([{k:v for k,v in s.items() if k!="assignments"} for s in sched["runs"] if s["bandwidth_model_bytes_per_tick"]==512],sort_keys=True))
    summary=[]
    for key in sorted({(r["kind"],r["width"],r["height"],r["steps"]) for r in rows}):
        selected=[r for r in rows if (r["kind"],r["width"],r["height"],r["steps"])==key and not r["warmup"]]
        summary.append({"workload":key,"modes":[{"name":m["name"],"median_host_clock_seconds":statistics.median(r["modes"][i]["metrics"]["host_clock_seconds"] for r in selected),
            "payload_bytes":m["metrics"]["host_upload_payload_bytes"]+m["metrics"]["host_download_payload_bytes"],"rpc_slots":m["metrics"]["rpc_slots"]}
            for i,m in enumerate(selected[0]["modes"])]})
    write_json(lab/"benchmark-summary.json",summary)
    print("RESIDENT_BENCHMARK_SUMMARY "+json.dumps(summary,sort_keys=True))
    (stage/"START-HERE.cmd").write_text('@echo off\r\nstart "" "%~dp0laboratory\\index.html"\r\n',encoding="ascii")
    (stage/"REPLAY.cmd").write_text('@echo off\r\nsetlocal\r\ncd /d "%~dp0"\r\nif not exist replay mkdir replay\r\nbin\\resident_lab.exe demo replay\r\nif errorlevel 1 exit /b 1\r\nstart "" "replay\\report.json"\r\n',encoding="ascii")
    (stage/"START-HERE.md").write_text(f"""# ESPLUSTER Resident Compute 002
Draft/HOLD. Physical P0–P7 NOT RUN. All firmware files are build-only candidates; do not flash.
Exact source: {source}
Tree: {tree}

1. Extract the entire archive. Double-click START-HERE.cmd (or laboratory/index.html) to see actual generated world, spectrum and PCM.
2. REPLAY.cmd runs the native service demo without Python. Output goes to replay/. Python 3 is optional for generating new visual reports:
   python resident_lab.py --exe bin/resident_lab.exe --output replay-report
3. Explore a bounded world: python resident_lab.py --exe bin/resident_lab.exe --output custom --world 128 128 32 1 ca
   Choose dimensions 1..256, total cells*steps <=1048576, boundary 0 zero / 1 periodic / 2 clamp, ca or diff.
4. Use the native test executables in bin/ to repeat software checks. Full portable sources, original tests, host CI logs, model observations and target ELF/maps/images/manifests are included.
5. SHA256SUMS covers every bundled file except itself. Target manifests have additionally been checked against this exact source/tree.

The model counts synthetic fixed slots, checked bank traffic and host timing separately. Neither RP2350 nor S3 physical speed, PSRAM timing, peer throughput, thermal behavior or fabrication readiness is asserted.
""",encoding="utf-8")
    meta={"source":source,"tree":tree,"disposition":"Draft/HOLD; physical P0-P7 NOT RUN","targets":evidence,
        "native_world_crc32":report["world"]["final_crc32"],"native_audio_crc32":report["audio"]["output_crc32"],"native_synth_crc32":report["synthesis"]["crc32"],
        "oracle":oracle,"file_count_excluding_manifests":sum(p.is_file() for p in stage.rglob("*"))}
    write_json(stage/"MANIFEST.json",meta)
    (stage/"SHA256SUMS").write_text("".join(f"{sha(p)}  {p.relative_to(stage).as_posix()}\n" for p in sorted(stage.rglob("*")) if p.is_file()),encoding="utf-8")
    # write_text evaluates the RHS before creating SHA256SUMS; exclude manifest itself explicitly on verification.
    verify_checksums(stage)
    archive=output/"ESPLUSTER-Resident-Compute-002.zip"
    with zipfile.ZipFile(archive,"w",compression=zipfile.ZIP_DEFLATED,compresslevel=6) as z:
        for p in sorted(stage.rglob("*")):
            if p.is_file():
                z.write(p,p.relative_to(stage).as_posix())
    with tempfile.TemporaryDirectory(prefix="espl-extracted-") as temp:
        temp=Path(temp);extracted=temp/"package";extracted.mkdir()
        with zipfile.ZipFile(archive) as z:
            if z.testzip() is not None:
                raise ValueError("corrupt zip")
            for n in z.namelist():
                if not (extracted/n).resolve().is_relative_to(extracted.resolve()):
                    raise ValueError("invalid archive path")
            z.extractall(extracted)
        manifest_count=verify_checksums(extracted)
        if manifest_count!=sum(p.is_file() for p in extracted.rglob('*'))-1:
            raise ValueError('archive manifest coverage mismatch')
        # Execute actual extracted binary package; independent output comparison.
        replay=temp/"replay"
        replay_report,_=evaluate(extracted/"bin/resident_lab.exe",replay)
        for file in ("world-in.raw","world-out.raw","audio-in.pcm","audio-out.pcm","spectrum.f32","bands.f32","synth.pcm","synth-state.bin","world-preview.raw"):
            if sha(replay/file)!=sha(extracted/"laboratory"/file):
                raise ValueError(f"extracted replay mismatch {file}")
        logs={}
        for name in ("compute_service_tests","compute_kernel_tests","compute_fir_client_tests","compute_resident_client_tests"):
            result=subprocess.run([str(extracted/"bin"/(name+".exe"))],cwd=temp,text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,check=True)
            logs[name]=result.stdout
        result={"archive":archive.name,"bytes":archive.stat().st_size,"sha256":sha(archive),"source":source,"tree":tree,
            "extracted_manifest_entries_verified":manifest_count,"target_artifacts_verified":evidence,
            "extracted_replay_crc32":replay_report["world"]["final_crc32"],"extracted_audio_crc32":replay_report["audio"]["output_crc32"],"extracted_synth_crc32":replay_report["synthesis"]["crc32"],
            "extracted_test_logs":logs,"physical":"NOT RUN"}
        write_json(output/"extracted-qualification.json",result)
    (output/"ESPLUSTER-Resident-Compute-002.zip.sha256").write_text(f"{sha(archive)}  {archive.name}\n",encoding="ascii")
    print(json.dumps({k:v for k,v in result.items() if k!="extracted_test_logs"},indent=2))

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("--repo",type=Path,required=True)
    p.add_argument("--binaries",type=Path,required=True)
    p.add_argument("--artifacts",type=Path,required=True)
    p.add_argument("--output",type=Path,required=True)
    a=p.parse_args()
    make(a.repo.resolve(),a.binaries.resolve(),a.artifacts.resolve(),a.output.resolve())
