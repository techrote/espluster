"""Independent report oracle and bounded sweep planning. No device access."""
import hashlib,json,math,pathlib,re,struct,zlib
MIB=1024*1024
RATES=(1000000,2000000,5000000,10000000)
BLOCKS=(64,256,512,960)
MAX_BYTES=1024*MIB
MAX_CYCLES=65536
MAX_SECONDS=21600
PREFIX="FABRIC3_RESULT "
def sha(path):
    h=hashlib.sha256()
    with pathlib.Path(path).open("rb") as stream:
        for block in iter(lambda:stream.read(1024*1024),b""):h.update(block)
    return h.hexdigest()
def hexstr(value,length):
    return isinstance(value,str) and re.fullmatch(f"[0-9a-f]{{{length}}}",value) is not None
def expected(c):
    n=c["block_bytes"]*c["blocks"]*c["cycles"]
    ops=c["cycles"]*(2*c["blocks"]+4)
    slots=2+2*ops+3*c["fault"]
    return n,ops,slots
def valid_case(c):
    if not isinstance(c,dict):return False
    keys=("hz","block_bytes","blocks","cycles","fault","max_seconds","min_seconds","target_bytes")
    if any(type(c.get(k)) is not int for k in keys):return False
    if not (c.get("mode") in ("A","B") and c["hz"] in RATES and c["block_bytes"] in BLOCKS and
            1<=c["blocks"]<=64 and 1<=c["cycles"]<=MAX_CYCLES and c["fault"] in (0,1) and
            1<=c["max_seconds"]<=MAX_SECONDS and 0<=c["min_seconds"]<c["max_seconds"]):return False
    n,_,slots=expected(c)
    return 1<=c["target_bytes"]<=n<=MAX_BYTES and slots*8192<c["max_seconds"]*c["hz"]
def make_case(mode,hz,block_bytes,blocks,target_bytes,min_seconds,max_seconds,fault=0):
    if block_bytes not in BLOCKS or not 1<=blocks<=64 or hz not in RATES:raise ValueError("unsupported rate or block geometry")
    if type(target_bytes) is not int or target_bytes<=0 or type(min_seconds) is not int or min_seconds<0:raise ValueError("invalid target")
    cycles=max(1,(target_bytes+block_bytes*blocks-1)//(block_bytes*blocks))
    # Requested clock is an upper bound on real SCK. Enough raw clocks alone
    # to satisfy the requested minimum elapsed time, excluding all overhead.
    if min_seconds:
        needed=(min_seconds*hz+8191)//8192
        denom=2*(2*blocks+4)
        cycles=max(cycles,(max(0,needed-2-3*fault)+denom-1)//denom)
    c={"mode":mode,"hz":hz,"block_bytes":block_bytes,"blocks":blocks,"cycles":cycles,
       "fault":fault,"max_seconds":max_seconds,"min_seconds":min_seconds,"target_bytes":target_bytes}
    if not valid_case(c):raise ValueError("case exceeds bounded firmware budget or minimum possible wire duration")
    return c
def plan(kind,modes,rates,max_seconds=7200):
    cases=[]
    for mode in modes:
        for hz in rates:
            if kind=="smoke":
                variants=[(960,1,960,0,0),(960,1,960,0,1)]
            elif kind=="sweep":
                variants=[(b,16,b*16*4,0,0) for b in BLOCKS]
            elif kind=="sustained":
                variants=[(960,64,100*MIB,0,0)]
            elif kind=="soak":
                variants=[(960,64,100*MIB,1800,0)]
            else:raise ValueError("unknown plan")
            for b,n,target,minimum,fault in variants:
                c=make_case(mode,hz,b,n,target,minimum,max_seconds,fault)
                c["id"]=f"{kind}-{mode}-{hz}-{b}-{fault}"
                c["bytes_each"]=expected(c)[0]
                c["ideal_wire_seconds"]=expected(c)[2]*8192/hz
                cases.append(c)
    return {"schema":3,"physical_admission":False,"kind":kind,"cases":cases,
            "note":"Planning only. Each case needs explicit owner-reviewed fixture, fresh epochs and manual coordinated reset."}
def digest(c):
    # Python oracle independent of C; suffix precomputed once per block.
    # Cycle tag is 32-bit, not a repeating modulo-256 pattern.
    h=2166136261
    size=c["block_bytes"]
    suffix=[]
    for b in range(c["blocks"]):
        payload=bytes((((b*size+j)*37+((b*size+j)>>8)*13+0x51)^(((b*size+j)>>5)+b*7))&255 for j in range(8,size))
        suffix.append(struct.pack("<I",b)+payload)
    for cycle in range(c["cycles"]):
        prefix=struct.pack("<I",cycle)
        for tail in suffix:
            h=((h^zlib.crc32(prefix+tail))*16777619)&0xffffffff
    return f"{h:08x}"
def upper(i):
    if i==0:return 1
    if i>=62:return 0xffffffff
    e=(i+1)//2
    return 1<<e if i&1 else 3<<(e-1)
def quantile(hist,total,p,maximum):
    rank=(total*p+99)//100
    acc=0
    for i,n in enumerate(hist):
        acc+=n
        if acc>=rank:return min(maximum,upper(i))
    return 0
def extract(path):
    # Ignore non-UTF8 boot noise, but require strict UTF8/JSON for a result line.
    matches=[x[len(PREFIX):] for x in pathlib.Path(path).read_bytes().splitlines() if x.startswith(PREFIX.encode())]
    if len(matches)!=1:raise ValueError(f"{path}: expected exactly one terminal report, found {len(matches)}")
    return json.loads(matches[0].decode("utf-8"))
def evaluate(rp,s3,meta):
    errors=[]
    def need(cond,msg):
        if not cond:errors.append(msg)
    def reject():return {"verdict":"REJECTED","physical_admission":False,"errors":errors}
    if not all(isinstance(x,dict) for x in (rp,s3,meta)):return {"verdict":"REJECTED","physical_admission":False,"errors":["invalid evidence objects"]}
    c=meta.get("case")
    if not valid_case(c):return {"verdict":"REJECTED","physical_admission":False,"errors":["invalid planned case"]}
    for k,n in (("source_commit",40),("token",16),("rp_package_sha256",64),("s3_package_sha256",64),("scope_trace_sha256",64)):
        need(hexstr(meta.get(k),n),"invalid metadata "+k)
    for k in ("operator","rp_revision","s3_revision","fixture_revision"):
        need(isinstance(meta.get(k),str) and bool(meta[k].strip()),"missing "+k)
    need(meta.get("evidence_kind") in ("synthetic","physical_operator_report"),"unknown evidence kind")
    need(rp.get("board") in ("pico","pico2") and s3.get("board")=="esp32s3","wrong endpoints")
    if meta.get("rp_board") is not None:need(rp.get("board")==meta["rp_board"],"RP board mismatch")
    for k in ("mode","block_bytes","blocks","cycles","fault","max_seconds"):
        need(rp.get(k)==s3.get(k)==c[k],"case mismatch "+k)
    need(rp.get("requested_hz")==s3.get("requested_hz")==c["hz"],"requested clock mismatch")
    for k in ("source","token","client_epoch","bank_epoch","slots"):
        need(rp.get(k)==s3.get(k),"endpoint mismatch "+k)
    need(rp.get("source")==meta.get("source_commit") and rp.get("token")==meta.get("token"),"source/token mismatch")
    for k in ("client_epoch","bank_epoch"):
        need(type(meta.get(k)) is int and rp.get(k)==meta[k] and 0<meta[k]<=0xffffffff,"epoch mismatch "+k)
    need(meta.get("client_epoch")!=meta.get("bank_epoch"),"equal epochs")
    ints=("client_epoch","bank_epoch","requested_hz","actual_hz","block_bytes","blocks","cycles","fault","max_seconds",
          "elapsed_us","wire_us","service_us","wait_us","slots","bad_slots","operations","replays","retry_sends","injected_drop",
          "write_bytes","read_bytes","live_objects","used_pages","rejected","p50_upper_us","p95_upper_us","p99_upper_us","max_us","lat_sum_us",
          "cpu_window_us","cpu_idle_us")
    for r in (rp,s3):
        need(r.get("schema")==3 and r.get("evidence_kind")=="firmware_report_unverified" and r.get("physical_admission") is False,"invalid report schema")
        need(r.get("result")=="PASS_CANDIDATE" and r.get("reason")=="complete","endpoint failure")
        for k in ints:need(type(r.get(k)) is int and r[k]>=0,"invalid integer "+k)
        h=r.get("lat_hist")
        need(isinstance(h,list) and len(h)==64 and all(type(n) is int and n>=0 for n in h),"invalid histogram")
        u=r.get("cpu_util_permille")
        need(u is None or (type(u) is int and 0<=u<=1000),"invalid CPU metric")
    if errors:return reject()
    n,ops,slots=expected(c)
    need(0<rp["actual_hz"]<=c["hz"] and s3["actual_hz"]==0,"clock witness")
    need(0<rp["wire_us"]<=rp["elapsed_us"] and s3["wire_us"]==0,"wire time")
    # Clocked bits imply this lower bound (small per-slot timer rounding allowance).
    need((rp["wire_us"]+2*slots)*rp["actual_hz"]>=slots*8192*1000000,"wire time impossibly short")
    for r in (rp,s3):
        need(0<r["elapsed_us"]<=((c["max_seconds"]+40)*1000000),"elapsed out of budget")
        need(r["service_us"]+r["wait_us"]+r["wire_us"]<=r["elapsed_us"]+1000,"overlapping or invalid telemetry")
        need(r["operations"]==ops and r["slots"]==slots,"wrong operation or slot count")
        need(r["bad_slots"]==r["rejected"]==r["live_objects"]==r["used_pages"]==0,"bad slot/reject/leak")
        need(r["write_bytes"]==n,"wrong write count")
    client,bank=(rp,s3) if c["mode"]=="A" else (s3,rp)
    need(client.get("role")=="client" and bank.get("role")=="bank","wrong roles")
    need(client["read_bytes"]==n and bank["read_bytes"]==n+c["cycles"]*c["block_bytes"],"wrong read/CRC count")
    need(client["injected_drop"]==client["retry_sends"]==bank["replays"]==c["fault"],"replay mismatch")
    need(client["replays"]==bank["retry_sends"]==bank["injected_drop"]==0,"unexpected replay roles")
    need(client.get("digest")==digest(c),"independent digest mismatch")
    h=client["lat_hist"];need(sum(h)==ops and sum(bank["lat_hist"])==0,"latency sample count")
    need(0<client["max_us"]<=client["elapsed_us"] and 0<client["lat_sum_us"]<=ops*client["max_us"],"latency range")
    for p in (50,95,99):
        need(client[f"p{p}_upper_us"]==quantile(h,ops,p,client["max_us"]),"histogram quantile mismatch")
    need(all(bank[k]==0 for k in ("p50_upper_us","p95_upper_us","p99_upper_us","max_us","lat_sum_us")),"bank latency not null/zero")
    # Require minimum time on both endpoints (not just slave pre-arm wait).
    need(min(rp["elapsed_us"],s3["elapsed_us"])>=c["min_seconds"]*1000000,"soak minimum not met")
    need(rp["cpu_util_permille"] is None and rp["cpu_window_us"]==rp["cpu_idle_us"]==0,"RP CPU metric must be unavailable")
    if s3["cpu_util_permille"] is not None:
        w,idle=s3["cpu_window_us"],s3["cpu_idle_us"]
        need(0<w<=s3["elapsed_us"]+1000 and idle<=w and s3["cpu_util_permille"]==(w-idle)*1000//w,"S3 idle counter mismatch")
    if errors:return reject()
    return {"verdict":"REPORTS_MATCH_NOT_PHYSICAL_ADMISSION","physical_admission":False,"evidence_kind":meta["evidence_kind"],
        "errors":[],"case_id":c.get("id"),"mode":c["mode"],"requested_hz":c["hz"],"actual_hz":rp["actual_hz"],
        "block_bytes":c["block_bytes"],"cycles":c["cycles"],"bytes_each":n,"unique_payload_bytes":2*n,
        "operations":ops,"slots":slots,"replays":bank["replays"],"digest":client["digest"],
        "rp_elapsed_us":rp["elapsed_us"],"s3_elapsed_us":s3["elapsed_us"],
        "client_reported_goodput_MB_s":2*n/client["elapsed_us"],"rp_reported_slot_wire_MB_s":slots*1024/rp["wire_us"],
        "latency_upper_us":{str(p):client[f"p{p}_upper_us"] for p in (50,95,99)},"max_us":client["max_us"],
        "mean_us":client["lat_sum_us"]/ops,"s3_cpu_util_permille":s3["cpu_util_permille"],
        "rp_cpu_util_permille":None,"rp_service_elapsed_fraction":rp["service_us"]/rp["elapsed_us"],
        "s3_service_elapsed_fraction":s3["service_us"]/s3["elapsed_us"],
        "physical_energy_j":None,"physical_thermal":None,
        "note":"Matching firmware reports are candidate evidence only. Physical scope, power, fixture, binaries, epoch provenance and owner acceptance must be reviewed independently."}
