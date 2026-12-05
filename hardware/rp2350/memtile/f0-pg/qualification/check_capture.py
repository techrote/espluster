"""Validate aligned extrema bins of a scope-only rail pulse, not hardware admission.

meta.json: {"evidence_kind": "physical"|"synthetic", "case": "rail_pulse",
 "source_sha": "...", "raw_sha256": "...", "sample_rate_hz": 500000000,
 "voltage_uncertainty_mv": 20, "scope": "...", "board_revision": "...",
 "lot": "...", "fixture_revision": "...", "operator": "..."}
CSV: start_ns,end_ns,vdd_u1_min_mv,vdd_u1_max_mv,vdd_u2_min_mv,vdd_u2_max_mv,
en_min_mv,en_max_mv,ce_min_mv,ce_max_mv,clk_min_mv,clk_max_mv,
dq0_min_mv,dq0_max_mv,...,dq3_min_mv,dq3_max_mv.
Bins contiguous <=1us, extrema from synchronized raw sample data. No interpolated
or downsampled point values. Nominal guarded acceptance: off <=100mV, stable
rail 1750–1850mV for >=1ms, startup CE within 200mV (conservative range math),
clock/DQ low <=400mV, no pin outside [-0.4,VDD+0.4] incl uncertainty.
Scope-only test; no QMI commands. Review overshoot on actual raw traces.
"""
import csv,json,math,pathlib,re,sys
SIGNALS=("vdd_u1","vdd_u2","en","ce","clk","dq0","dq1","dq2","dq3")
def evaluate(meta, rows):
    errs=[]
    def fail(s):
        if s not in errs and len(errs)<30: errs.append(s)
    if meta.get("evidence_kind") not in ("physical","synthetic"): fail("evidence kind missing")
    if meta.get("case")!="rail_pulse": fail("wrong case")
    for k in ("source_sha","raw_sha256"):
        if not re.fullmatch("[0-9a-f]{40}" if k=="source_sha" else "[0-9a-f]{64}",str(meta.get(k,""))): fail("invalid "+k)
    for k in ("scope","board_revision","lot","fixture_revision","operator"):
        if not isinstance(meta.get(k),str) or not meta[k].strip(): fail("missing "+k)
    rate=meta.get("sample_rate_hz",0);u=meta.get("voltage_uncertainty_mv")
    if not isinstance(rate,(int,float)) or not math.isfinite(rate) or rate<500_000_000: fail("insufficient raw rate")
    if not isinstance(u,(int,float)) or not math.isfinite(u) or not 0<=u<=25:
        fail("voltage uncertainty missing/excessive");u=25
    if errs:return {"verdict":"REJECTED","errors":errs,"physical_admission":False}
    prior=None;first=None;last=None;on_start=None;off_start=None;phase="pre";stable=0;best=0;after=0;pre=0;count=0
    for row in rows:
        try:
            t=int(row["start_ns"]);end=int(row["end_ns"])
            values={k:(float(row[k+"_min_mv"]),float(row[k+"_max_mv"])) for k in SIGNALS}
            if any(not math.isfinite(lo) or not math.isfinite(hi) or lo>hi for lo,hi in values.values()): raise ValueError
        except (KeyError,ValueError,TypeError): fail("malformed bin");break
        count+=1
        if end<=t or end-t>1000 or (prior is not None and t!=prior): fail("gap, overlap or wide bin")
        dt=end-t;prior=end;first=t if first is None else first;last=end
        rail_lo=min(values["vdd_u1"][0],values["vdd_u2"][0]);rail_hi=max(values["vdd_u1"][1],values["vdd_u2"][1])
        if rail_lo-u< -400 or rail_hi+u>1980: fail("rail beyond conservative envelope")
        if rail_hi-rail_lo+2*u>200: fail("rail pin mismatch/envelope")
        enlo,enhi=values["en"]
        off=enhi+u<=400;on=enlo-u>=1500
        if phase=="pre":
            if off:
                pre+=dt
                if rail_hi+u>100:fail("pre-start rail not off")
            else:
                if pre<150_000:fail("missing off pre-roll")
                phase="on";on_start=t
        if phase=="on":
            if off:
                phase="post";off_start=t
                if best<1_000_000:fail("no 1ms stable dwell")
            elif end-on_start>10_002_000:fail("enable pulse beyond requested bound")
            if on and rail_lo-u>=1750 and rail_hi+u<=1850:
                stable+=dt;best=max(best,stable)
            elif not off:stable=0
        if phase=="post":
            if not off:fail("unexpected re-enable")
            if off_start is not None and end-off_start>=20_000_000:
                after+=dt
                if rail_hi+u>100:fail("discharge exceeds diagnostic limit")
        # Conservative extrema across synchronized bins; no allowed overshoot
        # exception here, any excursion requires raw review instead of auto-pass.
        for k in ("ce","clk","dq0","dq1","dq2","dq3"):
            lo,hi=values[k]
            if lo-u< -400 or hi+u>values["vdd_u2"][0]+400-u:fail("pin absolute envelope "+k)
            if k!="ce" and hi+u>400:fail("non-low clock/data "+k)
        ce_lo,ce_hi=values["ce"];ramlo,ramhi=values["vdd_u2"]
        if max(ramhi-ce_lo,ce_hi-ramlo)+2*u>200:fail("CE does not track VDD")
    if count==0 or phase!="post" or after<=0 or best<1_000_000:fail("incomplete pulse or discharge capture")
    return {"verdict":"REJECTED" if errs else "TRACE_LIMITS_MET_NOT_ADMISSION",
            "evidence_kind":meta.get("evidence_kind"),"bins":count,"max_stable_ns":best,
            "errors":errs,"physical_admission":False,
            "note":"Raw scope, current, reset, lot and vendor review mandatory; synthetic never physical."}
if __name__=="__main__":
    try:
        meta=json.loads(pathlib.Path(sys.argv[1]).read_text())
        with pathlib.Path(sys.argv[2]).open(newline="") as f: out=evaluate(meta,csv.DictReader(f))
    except (OSError,IndexError,ValueError,TypeError) as e:
        out={"verdict":"REJECTED","errors":[str(e)],"physical_admission":False}
    print(json.dumps(out,indent=2))
    sys.exit(0 if out["verdict"]=="TRACE_LIMITS_MET_NOT_ADMISSION" else 1)
