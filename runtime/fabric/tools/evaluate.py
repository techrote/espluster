"""Run host-model evaluator twice, preserve deterministic raw JSON and provenance."""
import argparse,hashlib,json,pathlib,platform,subprocess,time
p=argparse.ArgumentParser();p.add_argument("binary");p.add_argument("--out",required=True)
a=p.parse_args();binary=pathlib.Path(a.binary).resolve();out=pathlib.Path(a.out);out.mkdir(parents=True,exist_ok=True)
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
results=[];times=[]
for i in range(2):
    t=time.perf_counter_ns()
    raw=subprocess.check_output([str(binary)],text=True)
    times.append(time.perf_counter_ns()-t)
    (out/f"model-run-{i+1}.json").write_text(raw,encoding="utf-8")
    results.append(json.loads(raw))
assert results[0]==results[1]
r=results[0];assert r["evidence_kind"]=="host_model" and r["physical_admission"] is False
assert all(r[k] is None for k in ("physical_goodput_mb_s","physical_latency_us","physical_energy_j"))
assert len(r["profiles"])==4
for x in r["profiles"]:
    assert x["unique_write_bytes"]==x["unique_read_bytes"]==65536*x["clients"]
    assert x["per_client_min_ops"]==x["per_client_max_ops"] and x["replayed_ops"]>0
    assert x["completion_ticks_p50"]<=x["completion_ticks_p95"]<=x["completion_ticks_p99"]
    # Independent Python reconstruction of deterministic workload digest.
    digest=2166136261
    for off in range(0,65536,960):
        for client in range(x["clients"]):
            for i in range(off,min(off+960,65536)):
                v=((i*37+(i>>8)*13+client*71)^((i>>5)+client))&255
                digest=((digest^v)*16777619)&0xffffffff
    assert x["digest"]==f"{digest:08x}",x
def git(*args):return subprocess.check_output(["git",*args],text=True).strip()
manifest={"evidence_kind":"host_model","physical_admission":False,"source_commit":git("rev-parse","HEAD"),
          "source_tree":git("rev-parse","HEAD^{tree}"),"dirty_worktree":bool(git("status","--porcelain","--untracked-files=no")),
          "binary_sha256":sha(binary),"host":platform.platform(),"python":platform.python_version(),
          "host_process_elapsed_ns":times,"raw_sha256":[sha(out/f"model-run-{i+1}.json") for i in range(2)],
          "model":r,"limitations":["simulation ticks are not microseconds","host elapsed includes launch and evaluation",
                                      "no physical CPU, DMA, rail, thermal or throughput result"]}
(out/"manifest.json").write_text(json.dumps(manifest,indent=2)+"\n",encoding="utf-8")
print(json.dumps(manifest,indent=2))
