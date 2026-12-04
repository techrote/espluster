"""Wrap the existing independently replayed Resident Compute archive, then extract and test."""
import argparse, hashlib, io, json, os, shutil, subprocess, sys, tempfile, zipfile
from pathlib import Path
sys.dont_write_bytecode=True
from preflight import checksums,digest,git,inventory,read_json,require,safe_name,write_json,zip_items

def extract(path,dest):
    dest.mkdir(parents=True,exist_ok=False)
    for name,blob in zip_items(path):
        f=dest/name;f.parent.mkdir(parents=True,exist_ok=True);f.write_bytes(blob)
def make(repo,original,cad,output):
    src=git(repo,"rev-parse","HEAD");tree=git(repo,"rev-parse","HEAD^{tree}")
    output.mkdir(parents=True,exist_ok=False)
    with tempfile.TemporaryDirectory(prefix="espl-first-article-") as temp:
        t=Path(temp);stage=t/"package";extract(original,stage)
        manifest=read_json(stage/"MANIFEST.json")
        require((manifest["source"],manifest["tree"])==(src,tree),"resident archive source mismatch")
        previous=checksums(stage,"SHA256SUMS")
        require(len(previous)>0,"empty resident archive")
        tracked=subprocess.check_output(["git","-C",str(repo),"archive","--format=zip",src,
            "qualification/first_article","hardware/rp2350/dual-cordwood","docs/FABRICATION-READINESS.md"])
        archive=t/"tracked.zip";archive.write_bytes(tracked)
        for name,blob in zip_items(archive):
            target=stage/"source"/name
            require(not target.exists(),"tracked source collision "+name)
            target.parent.mkdir(parents=True,exist_ok=True);target.write_bytes(blob)
        for pop in ("A-SAFE","A-MEM"):
            report=read_json(cad/pop/"qualification.json")
            ident=report["identity"]
            require((ident["source_commit"],ident["source_tree"])==(src,tree),"CAD evidence source mismatch")
            require(report["revision"]=="Rev-A-ISO005B" and report["population"]==pop and report["fabrication_authorized"] is False,"CAD population/admission mismatch")
            require(report["output_hashes"]==inventory(cad/pop,("qualification.json",)),"CAD report hash mismatch")
            require(all(c["status"]!="FAIL" for c in report["checks"].values()),"CAD gate failure")
        shutil.copytree(cad,stage/"first-article-cad-evidence")
        (stage/"FIRST-ARTICLE.cmd").write_text('@echo off\r\nsetlocal\r\nwhere py >nul 2>nul\r\nif not errorlevel 1 (\r\n  py -3 -B "%~dp0source\\qualification\\first_article\\owner.py" --package "%~dp0." %*\r\n) else (\r\n  python -B "%~dp0source\\qualification\\first_article\\owner.py" --package "%~dp0." %*\r\n)\r\nexit /b %errorlevel%\r\n',encoding="ascii")
        shutil.copyfile(stage/"source/qualification/first_article/README.md",stage/"FIRST-ARTICLE.md")
        write_json(stage/"FIRST-ARTICLE-MANIFEST.json",{"schema":1,"source":src,"tree":tree,"resident_archive_sha256":digest(original),
                   "resident_file_count":len(previous),"revision":"Rev-A-ISO005B","physical":"NOT_RUN","disposition":"DRAFT_HOLD",
                   "physical_admission":False,"manufacturing_authorized":False,
                   "cad_report_hashes":{p:digest(cad/p/"qualification.json") for p in ("A-SAFE","A-MEM")}})
        files=inventory(stage,("SHA256SUMS",))
        (stage/"SHA256SUMS").write_text("".join(f"{v}  {k}\n" for k,v in files.items()),encoding="utf-8")
        name="ESPLUSTER-First-Article-ISO005B.zip";out=output/name
        with zipfile.ZipFile(out,"x",zipfile.ZIP_DEFLATED) as z:
            for n in sorted(inventory(stage)):z.write(stage/n,n)
        ext=t/"extracted";extract(out,ext)
        require(checksums(ext,"SHA256SUMS")==files,"extracted archive mismatch")
        for n in previous:
            require(digest(ext/n)==previous[n],"original resident evidence changed "+n)
        controller=ext/"source/qualification/first_article/owner.py"
        cmd=[sys.executable,"-B",str(controller),"--package",str(ext)]
        demo=t/"demo"
        subprocess.run(cmd+["demo",str(demo)],check=True)
        require(checksums(ext,"SHA256SUMS")==files,"offline demo modified immutable extracted package")
        subprocess.run(cmd+["status",str(demo)],check=True)
        for mode in ("qmi-safe","qmi-experimental","transport","machine-safe","machine-experimental","CRC","FIR","RESIDENT"):
            subprocess.run(cmd+["image",mode],check=True)
        require(checksums(ext,"SHA256SUMS")==files,"offline image/status modified immutable extracted package")
        # The exported demo has no stage PASS and cannot claim physical admission.
        rec=read_json(demo/"record.json")
        require(rec["hardware_present"] is False and all(s["status"]=="NOT_RUN" for s in rec["stages"].values()),"demo contaminated physical stages")
        shutil.copy2(demo.with_suffix(".zip"),output/"offline-demonstration.zip")
        write_json(output/"extracted-qualification.json",{"source":src,"tree":tree,"archive":name,
            "sha256":digest(out),"verified_file_count":len(files),"original_resident_files_preserved":len(previous),
            "demo":"PASS_OFFLINE_ONLY","physical":"NOT_RUN","manufacturing_authorized":False})
        (output/(name+".sha256")).write_text(digest(out)+"  "+name+"\n",encoding="ascii")
if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("--repo",type=Path,required=True);p.add_argument("--resident",type=Path,required=True)
    p.add_argument("--cad",type=Path,required=True);p.add_argument("--output",type=Path,required=True)
    a=p.parse_args();make(a.repo.resolve(),a.resident.resolve(),a.cad.resolve(),a.output.resolve())
