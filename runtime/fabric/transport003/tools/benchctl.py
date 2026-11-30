"""ESPluster TRANSPORT-003 bench controller. No automatic flashing or reset.

Only explicitly selected COM ports are opened. Each run requires a reviewed
fixture, an explicit --arm, verified package hashes, and a new ledger epoch.
A software abort is best effort at an RP slot boundary, NOT an electrical kill.
"""
import argparse,datetime,hashlib,json,os,pathlib,secrets,sys,time,uuid
from evidence import RATES,BLOCKS,MAX_SECONDS,plan,valid_case,expected,hexstr,sha,extract,evaluate
def utc():return datetime.datetime.now(datetime.timezone.utc).isoformat()
def atomic_json(path,data):
    path=pathlib.Path(path);path.parent.mkdir(parents=True,exist_ok=True)
    tmp=path.with_name(path.name+"."+uuid.uuid4().hex+".tmp")
    try:
        with tmp.open("x",encoding="utf-8") as out:
            json.dump(data,out,indent=2,sort_keys=True);out.write("\n");out.flush();os.fsync(out.fileno())
        os.replace(tmp,path)
    finally:
        if tmp.exists():tmp.unlink()
def load(path):return json.loads(pathlib.Path(path).read_text(encoding="utf-8"))
def reserve(ledger,floor,run_id):
    if type(floor) is not int or not 0<=floor<=0xffffffff-2:raise ValueError("invalid epoch floor")
    p=pathlib.Path(ledger);p.parent.mkdir(parents=True,exist_ok=True)
    lock=p.with_name(p.name+".lock")
    try:fd=os.open(lock,os.O_CREAT|os.O_EXCL|os.O_WRONLY)
    except FileExistsError:raise ValueError("epoch ledger locked; verify owner/process before manual recovery")
    try:
        with os.fdopen(fd,"w",encoding="utf-8") as out:out.write(run_id+" "+utc()+"\n");out.flush();os.fsync(out.fileno())
        old=load(p) if p.exists() else {"schema":1,"last":0}
        if old.get("schema")!=1 or type(old.get("last")) is not int or not 0<=old["last"]<=0xffffffff:
            raise ValueError("invalid epoch ledger; do not reset it silently")
        n=max(floor,old["last"])
        if n>0xffffffff-2:raise ValueError("epoch namespace exhausted")
        atomic_json(p,{"schema":1,"last":n+2,"last_run":run_id,"reserved_utc":utc()})
        return n+1,n+2
    finally:lock.unlink()
def package(directory,board):
    p=pathlib.Path(directory).resolve()
    src=(p/"source.txt").read_text(encoding="utf-8").splitlines()
    if len(src)!=2 or not all(hexstr(x,40) for x in src):raise ValueError(f"{p}: invalid source/tree")
    required={"pico2":{"fabric_transport003_rp.uf2","fabric_transport003_rp.elf","fabric_transport003_rp.bin"},
              "pico":{"fabric_transport003_rp.uf2","fabric_transport003_rp.elf","fabric_transport003_rp.bin"},
              "esp32s3":{"espl_transport003_s3.elf","espl_transport003_s3.bin","espl_transport003_s3.map",
                  "bootloader/bootloader.bin","partition_table/partition-table.bin","flash_args","flasher_args.json"}}[board]
    files={}
    for line in (p/"SHA256SUMS").read_text(encoding="utf-8").splitlines():
        fields=line.split(maxsplit=1)
        if len(fields)!=2 or not hexstr(fields[0],64):raise ValueError("invalid SHA256SUMS")
        name=fields[1].removeprefix("*")
        rel=pathlib.PurePosixPath(name)
        if rel.is_absolute() or ".." in rel.parts or "\\" in name or ":" in name or name in files:
            raise ValueError("invalid/duplicate package path")
        file=(p/name).resolve()
        if p not in file.parents or not file.is_file() or sha(file)!=fields[0]:raise ValueError(f"package hash mismatch {name}")
        files[name]=fields[0]
    if not required<=files.keys():raise ValueError(f"{board}: package missing {sorted(required-files.keys())}")
    identity=load(p/"package.json")
    if identity!={"schema":3,"board":board,"source":src[0],"tree":src[1]}:raise ValueError("package board/source mismatch")
    # Canonical package fingerprint includes board, source/tree and all exact file hashes.
    doc={"identity":identity,"files":files}
    digest=hashlib.sha256(json.dumps(doc,sort_keys=True,separators=(",",":")).encode()).hexdigest()
    return {"directory":str(p),"source":src[0],"tree":src[1],"board":board,"fingerprint":digest,"files":files}
def validate_fixture(f,c):
    if not isinstance(f,dict):raise ValueError("fixture review required")
    for k in ("operator","rp_revision","s3_revision","fixture_revision"):
        if not isinstance(f.get(k),str) or not f[k].strip():raise ValueError("fixture missing "+k)
    for k in ("approved_for_run","logic_3v3_verified","isolation_reviewed","no_hotplug","scope_planned"):
        if f.get(k) is not True:raise ValueError("fixture review missing "+k)
    rates=f.get("admitted_rates_hz")
    if not isinstance(rates,list) or any(type(x) is not int or x not in RATES for x in rates) or c["hz"] not in rates:
        raise ValueError("requested rate not approved by operator for this fixture")
    return {k:f[k] for k in ("operator","rp_revision","s3_revision","fixture_revision","admitted_rates_hz",
                  "approved_for_run","logic_3v3_verified","isolation_reviewed","no_hotplug","scope_planned")}
def case_from(path,case_id):
    p=load(path)
    if p.get("schema")!=3 or p.get("physical_admission") is not False or not isinstance(p.get("cases"),list):raise ValueError("invalid plan")
    matches=[c for c in p["cases"] if isinstance(c,dict) and c.get("id")==case_id]
    if len(matches)!=1 or not valid_case(matches[0]):raise ValueError("invalid or ambiguous case")
    return matches[0]
class Endpoint:
    def __init__(self,port,serial,raw,events,tag):
        self.port=port;self.serial=serial;self.raw=raw;self.events=events;self.tag=tag
        self.buffer=bytearray();self.records=[];self.total=0
    def event(self,kind,**fields):
        self.events.write(json.dumps({"utc":utc(),"monotonic_ns":time.monotonic_ns(),"endpoint":self.tag,"kind":kind,**fields})+"\n");self.events.flush()
    def send(self,line):
        data=(line+"\n").encode("ascii")
        self.event("tx",line=line)
        if self.serial.write(data)!=len(data):raise IOError("short serial write")
    def poll(self):
        data=self.serial.read(min(max(self.serial.in_waiting,1),65536))
        if not data:return
        self.raw.write(data);self.raw.flush()
        self.event("rx",offset=self.total,bytes=len(data));self.total+=len(data)
        self.buffer.extend(data)
        while b"\n" in self.buffer:
            i=self.buffer.index(b"\n");line=bytes(self.buffer[:i]).rstrip(b"\r");del self.buffer[:i+1]
            if len(line)>16384:raise ValueError("oversized serial line")
            for kind in ("ID","ARMED","RESULT"):
                prefix=("FABRIC3_"+kind+" ").encode()
                if line.startswith(prefix):
                    record=json.loads(line[len(prefix):].decode("utf-8"))
                    if not isinstance(record,dict):raise ValueError("malformed firmware record")
                    if len(self.records)>=32:raise ValueError("too many control records")
                    self.records.append((kind,record));self.event("record",record_type=kind,record=record);break
        if len(self.buffer)>16384:raise ValueError("unterminated oversized serial line")
    def take(self,kind):
        matches=[i for i,(k,_) in enumerate(self.records) if k==kind]
        if len(matches)>1:raise ValueError("duplicate "+kind)
        return self.records.pop(matches[0])[1] if matches else None
def await_record(endpoints,ep,kind,deadline,clock=time.monotonic,sleep=time.sleep):
    while clock()<deadline:
        for e in endpoints:e.poll()
        value=ep.take(kind)
        if value is not None:return value
        if kind!="RESULT" and any(k=="RESULT" for e in endpoints for k,_ in e.records):raise ValueError("premature terminal report")
        sleep(.01)
    raise TimeoutError(ep.tag+" "+kind+" timeout")
def check_identity(record,board,source,token):
    if record!={"schema":3,"board":board,"source":source,"token":token,"state":"WAIT_ARM","arena":65536}:
        raise ValueError("unexpected firmware identity; no arming permitted")
def check_armed(record,board,token,c,client,bank):
    want={"board":board,"token":token,"mode":c["mode"],"client_epoch":client,"bank_epoch":bank,
          **{k:c[k] for k in ("hz","block_bytes","blocks","cycles","fault","max_seconds")}}
    if record!=want:raise ValueError("ARM acknowledgement mismatch")
def coordinate(rp,s3,c,source,board,token,client,bank,clock=time.monotonic,sleep=time.sleep,progress=None):
    endpoints=(rp,s3);rp_attempted=False
    try:
        for e in endpoints:e.send("IDENT3 "+token)
        deadline=clock()+10
        check_identity(await_record(endpoints,rp,"ID",deadline,clock,sleep),board,source,token)
        check_identity(await_record(endpoints,s3,"ID",deadline,clock,sleep),"esp32s3",source,token)
        arm=f"ARM3 {token} {c['mode']} {client} {bank} {c['hz']} {c['block_bytes']} {c['blocks']} {c['cycles']} {c['fault']} {c['max_seconds']}"
        s3.send(arm)
        check_armed(await_record(endpoints,s3,"ARMED",clock()+10,clock,sleep),"esp32s3",token,c,client,bank)
        rp_attempted=True;rp.send(arm)
        check_armed(await_record(endpoints,rp,"ARMED",clock()+10,clock,sleep),board,token,c,client,bank)
        started=clock();deadline=started+c["max_seconds"]+45;last=started;results={}
        while clock()<deadline:
            for e in endpoints:
                e.poll();r=e.take("RESULT")
                if r is not None:
                    if e.tag in results:raise ValueError("duplicate terminal report")
                    results[e.tag]=r
                    if r.get("result")!="PASS_CANDIDATE":
                        raise RuntimeError(e.tag+" terminal failure")
            if len(results)==2:return results
            if progress and clock()-last>=30:progress(clock()-started);last=clock()
            sleep(.01)
        raise TimeoutError("run deadline; terminal reports incomplete")
    except (Exception,KeyboardInterrupt):
        # No new operation, reset or rearm. A best-effort request to the RP
        # master only. The independent external inhibit remains mandatory.
        if rp_attempted:
            try:rp.send("ABORT3 "+token)
            except Exception:pass
        raise
def ports():
    from serial.tools import list_ports
    return [{"device":p.device,"description":p.description,"vid":p.vid,"pid":p.pid,
             "serial_number":p.serial_number,"location":p.location} for p in list_ports.comports()]
def open_selected(port):
    import serial
    # DTR/RTS false before open; OS/driver may still toggle lines.
    s=serial.Serial(port=None,baudrate=115200,timeout=0,write_timeout=1,
                    xonxoff=False,rtscts=False,dsrdtr=False)
    s.dtr=False;s.rts=False;s.port=port
    try:s.open()
    except Exception:s.close();raise
    return s
def run(args):
    if not args.arm:raise ValueError("explicit --arm required; no automatic arming")
    if args.rp.casefold()==args.s3.casefold():raise ValueError("select distinct RP and S3 ports")
    c=case_from(args.plan,args.case);fixture=validate_fixture(load(args.fixture),c)
    rp_pkg=package(args.rp_package,args.rp_board);s3_pkg=package(args.s3_package,"esp32s3")
    if (rp_pkg["source"],rp_pkg["tree"])!=(s3_pkg["source"],s3_pkg["tree"]):raise ValueError("firmware packages differ in source/tree")
    d=pathlib.Path(args.out);d.mkdir(parents=True,exist_ok=False)
    run_id=uuid.uuid4().hex;token=secrets.token_hex(8)
    manifest={"schema":3,"state":"PREPARING","physical_admission":False,"evidence_kind":"physical_operator_report",
        "run_id":run_id,"token":token,"created_utc":utc(),"case":c,"rp_board":args.rp_board,
        "source_commit":rp_pkg["source"],"source_tree":rp_pkg["tree"],"rp_package_sha256":rp_pkg["fingerprint"],
        "s3_package_sha256":s3_pkg["fingerprint"],"packages":{"rp":rp_pkg,"s3":s3_pkg},"ports":{"rp":args.rp,"s3":args.s3},
        **fixture}
    atomic_json(d/"manifest.json",manifest)
    ep=[];serials=[]
    with (d/"rp.log").open("xb") as rawrp,(d/"s3.log").open("xb") as raws3,(d/"events.jsonl").open("x",encoding="utf-8") as events:
        try:
            client,bank=reserve(args.ledger,args.epoch_floor,run_id)
            manifest.update(client_epoch=client,bank_epoch=bank,state="EPOCH_RESERVED");atomic_json(d/"manifest.json",manifest)
            # Only explicit ports, no probe across all enumerated ports.
            srp=open_selected(args.rp);serials.append(srp)
            ss3=open_selected(args.s3);serials.append(ss3)
            ep=[Endpoint(args.rp,srp,rawrp,events,"rp"),Endpoint(args.s3,ss3,raws3,events,"s3")]
            manifest["state"]="RUNNING";atomic_json(d/"manifest.json",manifest)
            results=coordinate(*ep,c,rp_pkg["source"],args.rp_board,token,client,bank,
                progress=lambda t:print(f"Run in progress: {t:.0f}s elapsed; verified bytes pending terminal reports",flush=True))
            atomic_json(d/"terminal.json",results)
            manifest["state"]="CAPTURED_NEEDS_SCOPE_REVIEW"
        except (Exception,KeyboardInterrupt) as e:
            manifest.update(state="FAILED_OR_INTERRUPTED",error=type(e).__name__+": "+str(e))
            # Collect late terminal messages briefly; do not arm or reset.
            until=time.monotonic()+3
            while ep and time.monotonic()<until:
                try:
                    for x in ep:x.poll()
                except Exception:break
                time.sleep(.02)
            print("Run failed/interrupted. Use reviewed fixture to inhibit/isolate, then coordinated reset before any next case.",file=sys.stderr)
        finally:
            for s in serials:
                try:s.close()
                except Exception:pass
            for log in (rawrp,raws3,events):
                log.flush();os.fsync(log.fileno())
            manifest.update(finished_utc=utc(),raw_sha256={x:sha(d/x) for x in ("rp.log","s3.log","events.jsonl")})
            atomic_json(d/"manifest.json",manifest)
    print(json.dumps({"run_dir":str(d),"state":manifest["state"],"physical_admission":False},indent=2))
    return 0 if manifest["state"]=="CAPTURED_NEEDS_SCOPE_REVIEW" else 1
def verify(args):
    d=pathlib.Path(args.run);m=load(d/"manifest.json")
    if m.get("state")!="CAPTURED_NEEDS_SCOPE_REVIEW":raise ValueError("run not captured successfully; retain failure evidence")
    for name in ("rp.log","s3.log","events.jsonl"):
        if sha(d/name)!=m["raw_sha256"][name]:raise ValueError("raw evidence altered "+name)
    for role in ("rp","s3"):
        pkg=m["packages"][role]
        now=package(pkg["directory"],pkg["board"])
        if now["fingerprint"]!=pkg["fingerprint"]:raise ValueError("package altered "+role)
    scope=pathlib.Path(args.scope)
    if not scope.is_file() or not scope.stat().st_size:raise ValueError("nonempty original scope capture required")
    m["scope_trace_sha256"]=sha(scope)
    m["scope_trace_path"]=str(scope.resolve())
    result=evaluate(extract(d/"rp.log"),extract(d/"s3.log"),m)
    result.update(run_id=m["run_id"],source_commit=m["source_commit"],token=m["token"],
        client_epoch=m["client_epoch"],bank_epoch=m["bank_epoch"],raw_sha256=m["raw_sha256"],
        scope_trace_sha256=m["scope_trace_sha256"],scope_trace_path=m["scope_trace_path"],
        rp_package_sha256=m["rp_package_sha256"],s3_package_sha256=m["s3_package_sha256"])
    atomic_json(d/"comparison.json",result)
    print(json.dumps(result,indent=2))
    return 0 if result["verdict"]=="REPORTS_MATCH_NOT_PHYSICAL_ADMISSION" else 1
def summarize(dirs):
    rows=[];seen_ids=set();seen_epochs=set();total=0
    for name in dirs:
        d=pathlib.Path(name);m=load(d/"manifest.json")
        rid=m["run_id"]
        if rid in seen_ids:raise ValueError("duplicate run")
        seen_ids.add(rid)
        epochs=(m.get("client_epoch"),m.get("bank_epoch"))
        if any(x is not None and x in seen_epochs for x in epochs):raise ValueError("reused epoch in summary")
        seen_epochs.update(x for x in epochs if x is not None)
        r=load(d/"comparison.json") if (d/"comparison.json").exists() else {}
        verified=(r.get("verdict")=="REPORTS_MATCH_NOT_PHYSICAL_ADMISSION" and r.get("physical_admission") is False and
            r.get("evidence_kind")=="physical_operator_report" and r.get("run_id")==rid and
            r.get("source_commit")==m["source_commit"] and r.get("token")==m["token"] and
            r.get("raw_sha256")==m.get("raw_sha256") and all(sha(d/k)==m["raw_sha256"][k] for k in ("rp.log","s3.log","events.jsonl")) and
            r.get("bytes_each")==expected(m["case"])[0])
        if verified:
            for role in ("rp","s3"):
                pkg=m["packages"][role]
                try:
                    if package(pkg["directory"],pkg["board"])["fingerprint"]!=pkg["fingerprint"]:verified=False
                except (ValueError,OSError,KeyError):verified=False
        if verified:
            # Do not trust a hand-edited comparison file; re-evaluate raw reports.
            mm={**m,"scope_trace_sha256":r.get("scope_trace_sha256")}
            original=pathlib.Path(r.get("scope_trace_path",""))
            if not original.is_file() or sha(original)!=mm["scope_trace_sha256"]:verified=False
            else:
                rebuilt=evaluate(extract(d/"rp.log"),extract(d/"s3.log"),mm)
                verified=rebuilt["verdict"]=="REPORTS_MATCH_NOT_PHYSICAL_ADMISSION"
                if verified:r=rebuilt
        if verified:total+=r["unique_payload_bytes"]
        rows.append({"run":str(d),"case":m["case"]["id"],"state":m["state"],"candidate_reports_match":verified,
            "bytes_each":r.get("bytes_each") if verified else None,
            "goodput_MB_s":r.get("client_reported_goodput_MB_s") if verified else None,
            "latency_upper_us":r.get("latency_upper_us") if verified else None,
            "s3_cpu_util_permille":r.get("s3_cpu_util_permille") if verified else None})
    return {"schema":3,"physical_admission":False,"candidate_unique_payload_bytes":total,"runs":rows}
def main(argv=None):
    p=argparse.ArgumentParser(description=__doc__);sub=p.add_subparsers(dest="command",required=True)
    sub.add_parser("ports",help="list COM metadata without opening devices")
    a=sub.add_parser("plan",help="write planning-only sweep/sustained cases")
    a.add_argument("kind",choices=("smoke","sweep","sustained","soak"));a.add_argument("--modes",choices=("A","B","AB"),default="B")
    a.add_argument("--rates",type=int,nargs="+",choices=RATES,default=[1000000]);a.add_argument("--max-seconds",type=int,default=7200);a.add_argument("--out",required=True)
    a=sub.add_parser("run",help="one explicit run, no automatic reset or flashing")
    for k in ("plan","case","rp","s3","rp-package","s3-package","fixture","ledger","out"):
        a.add_argument("--"+k,required=True)
    a.add_argument("--rp-board",choices=("pico","pico2"),required=True);a.add_argument("--epoch-floor",type=int,required=True)
    a.add_argument("--arm",action="store_true")
    a=sub.add_parser("verify",help="check raw paired logs and original scope capture");a.add_argument("run");a.add_argument("--scope",required=True)
    a=sub.add_parser("summary",help="collate separately captured sweep runs");a.add_argument("runs",nargs="+");a.add_argument("--out")
    args=p.parse_args(argv)
    try:
        if args.command=="ports":print(json.dumps(ports(),indent=2));return 0
        if args.command=="plan":
            if len(set(args.rates))!=len(args.rates):raise ValueError("duplicate rate")
            r=plan(args.kind,args.modes,args.rates,args.max_seconds);atomic_json(args.out,r);print(json.dumps(r,indent=2));return 0
        if args.command=="run":return run(args)
        if args.command=="verify":return verify(args)
        r=summarize(args.runs)
        if args.out:atomic_json(args.out,r)
        print(json.dumps(r,indent=2));return 0
    except (Exception,KeyboardInterrupt) as e:
        print(f"{type(e).__name__}: {e}",file=sys.stderr);return 1
if __name__=="__main__":sys.exit(main())
