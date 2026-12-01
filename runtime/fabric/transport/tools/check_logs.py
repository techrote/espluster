"""Compare two firmware terminal reports, independent expected payload oracle.
This produces a candidate evidence verdict, NEVER physical admission.
No serial writes/flash. Raw logs are retained and hashed. """
import argparse, hashlib, json, pathlib, re, sys
PREFIX="FABRIC_RESULT "
def extract(path):
    lines=pathlib.Path(path).read_text(encoding="utf-8",errors="strict").splitlines()
    matches=[l.split(PREFIX,1)[1] for l in lines if PREFIX in l]
    if len(matches)!=1:raise ValueError(f"{path}: expected exactly one terminal report, got {len(matches)}")
    return json.loads(matches[0])
def digest(blocks):
    h=2166136261
    for b in range(blocks):
        for j in range(960):
            k=b*960+j
            v=((k*37+(k>>8)*13+0x51)^((k>>5)+b*7))&255
            h=((h^v)*16777619)&0xffffffff
    return f"{h:08x}"
def evaluate(rp,s3,meta):
    errors=[]
    def need(c,message):
        if not c:errors.append(message)
    for k in ("operator","rp_revision","s3_revision","fixture_revision","scope_trace_sha256",
              "rp_binary_sha256","s3_binary_sha256","source_commit"):
        need(isinstance(meta.get(k),str) and bool(meta[k].strip()),"missing metadata "+k)
    for k in ("scope_trace_sha256","rp_binary_sha256","s3_binary_sha256","source_commit"):
        need(bool(re.fullmatch("[0-9a-f]{40}" if k=="source_commit" else "[0-9a-f]{64}",str(meta.get(k,"")))),"invalid metadata "+k)
    need(meta.get("evidence_kind") in ("physical_operator_report","synthetic"),"invalid evidence kind")
    need(rp.get("board") in ("pico","pico2") and s3.get("board")=="esp32s3","wrong endpoints")
    for key in ("source","mode","client_epoch","bank_epoch","requested_hz","blocks","fault","slots"):
        need(rp.get(key)==s3.get(key),"endpoint mismatch "+key)
    need(rp.get("source")==meta.get("source_commit"),"source mismatch")
    for r in (rp,s3):
        need(r.get("schema")==1 and r.get("evidence_kind")=="firmware_report_unverified" and r.get("physical_admission") is False,"invalid report identity")
        need(r.get("result")=="PASS_CANDIDATE" and r.get("reason")=="complete","endpoint failed")
        for k in ("client_epoch","bank_epoch","blocks","requested_hz","actual_hz","fault","slots","elapsed_us","wire_us","operations","replays","retry_sends","injected_drop","write_bytes","read_bytes","live_objects","used_pages","rejected","bad_slots","p50_us","p95_us","p99_us","max_us"):
            need(type(r.get(k)) is int and r[k]>=0,"invalid integer "+k)
    if errors:return {"verdict":"REJECTED","errors":errors,"physical_admission":False}
    mode=rp["mode"];blocks=rp["blocks"];fault=rp["fault"];hz=rp["requested_hz"]
    need(mode in ("A","B"),"invalid mode")
    need(1<=blocks<=64 and fault in (0,1) and hz in (1000000,2000000,5000000,10000000),"invalid test parameters")
    need(0<rp["client_epoch"]<=0xffffffff and 0<rp["bank_epoch"]<=0xffffffff and rp["client_epoch"]!=rp["bank_epoch"],"invalid epochs")
    need(0<rp["actual_hz"]<=hz and s3["actual_hz"]==0,"invalid clock witness")
    need(0<rp["wire_us"]<=rp["elapsed_us"] and s3["wire_us"]==0 and s3["elapsed_us"]>0,"invalid time witness")
    if errors:return {"verdict":"REJECTED","errors":errors,"physical_admission":False}
    c,b=(rp,s3) if mode=="A" else (s3,rp)
    need(c["role"]=="client" and b["role"]=="bank","wrong logical roles")
    n=blocks*960;ops=2*blocks+4
    for r in (c,b):
        need(r["operations"]==ops,"wrong operation count")
        need(r["bad_slots"]==r["rejected"]==r["live_objects"]==r["used_pages"]==0,"bad slot/reject/leak")
        need(r["write_bytes"]==n,"wrong write count")
    need(c["read_bytes"]==n and b["read_bytes"]==n+960,"wrong read/CRC count")
    need(c["digest"]==digest(blocks),"independent payload digest mismatch")
    need(c["injected_drop"]==c["retry_sends"]==b["replays"]==fault,"replay/injection mismatch")
    need(rp["slots"]==2+2*ops+3*fault,"unexpected slot count (strict clean/injected run)")
    need(0<c["p50_us"]<=c["p95_us"]<=c["p99_us"]<=c["max_us"]<=c["elapsed_us"],"invalid client latency quantiles")
    return {"verdict":"REJECTED" if errors else "REPORTS_MATCH_NOT_PHYSICAL_ADMISSION",
            "evidence_kind":meta["evidence_kind"],"physical_admission":False,"errors":errors,
            "unique_payload_bytes":2*n,"client_reported_goodput_MB_s":None if errors else 2*n/c["elapsed_us"],
            "note":"Firmware reports and operator-supplied hashes do not independently verify scope, physical safety, binary or epoch provenance. Review original evidence."}
def sha(path):return hashlib.sha256(pathlib.Path(path).read_bytes()).hexdigest()
def main():
    p=argparse.ArgumentParser();p.add_argument("rp_log");p.add_argument("s3_log");p.add_argument("metadata");p.add_argument("--out");a=p.parse_args()
    try:
        out=evaluate(extract(a.rp_log),extract(a.s3_log),json.loads(pathlib.Path(a.metadata).read_text()))
        out["rp_log_sha256"]=sha(a.rp_log);out["s3_log_sha256"]=sha(a.s3_log)
    except (ValueError,KeyError,TypeError,OSError) as e:out={"verdict":"REJECTED","physical_admission":False,"errors":[str(e)]}
    data=json.dumps(out,indent=2)+"\n"
    if a.out:pathlib.Path(a.out).write_text(data,encoding="utf-8")
    print(data,end="");return 0 if out["verdict"]=="REPORTS_MATCH_NOT_PHYSICAL_ADMISSION" else 1
if __name__=="__main__":sys.exit(main())
