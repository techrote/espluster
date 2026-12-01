"""Build a portable controller directory with exact source and SHA256 manifest."""
import argparse,hashlib,pathlib,shutil,subprocess,sys,json,tempfile
root=pathlib.Path(__file__).resolve().parents[1]
def build(out):
    out=pathlib.Path(out)
    out.mkdir(parents=True,exist_ok=False)
    (out/"tools").mkdir()
    for n in ("benchctl.py","benchctl.cmd","evidence.py","requirements.txt"):
        shutil.copyfile(root/"tools"/n,out/"tools"/n)
    for n in ("README.md","BENCH.md","fixture.json","fixture-review.example.json"):
        s=(root/n).read_text(encoding="utf-8")
        s=s.replace("../transport/BENCH.md","BENCH-002.md")
        (out/n).write_text(s,encoding="utf-8")
    shutil.copyfile(root.parent/"transport"/"BENCH.md",out/"BENCH-002.md")
    source=subprocess.check_output(["git","rev-parse","HEAD"],cwd=root,text=True).strip()
    tree=subprocess.check_output(["git","rev-parse","HEAD^{tree}"],cwd=root,text=True).strip()
    (out/"source.txt").write_text(source+"\n"+tree+"\n",encoding="ascii")
    with tempfile.TemporaryDirectory() as d:
        plan=pathlib.Path(d)/"smoke.json"
        subprocess.run([sys.executable,str(out/"tools"/"benchctl.py"),"plan","smoke",
            "--modes","AB","--max-seconds","60","--out",str(plan)],check=True,
            stdout=subprocess.DEVNULL,env={**__import__("os").environ,"PYTHONDONTWRITEBYTECODE":"1"})
        p=json.loads(plan.read_text())
        assert len(p["cases"])==4 and p["physical_admission"] is False
    lines=[]
    for p in sorted(out.rglob("*")):
        if p.is_file():
            lines.append(hashlib.sha256(p.read_bytes()).hexdigest()+"  "+p.relative_to(out).as_posix())
    (out/"SHA256SUMS").write_text("\n".join(lines)+"\n",encoding="ascii")
    print("PASS packaged controller smoke plan and "+str(len(lines))+" exact file hashes")
if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("out");a=p.parse_args();build(a.out)
