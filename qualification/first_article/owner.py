"""Windows-first offline first article session instrument. No I/O to real targets."""
from __future__ import annotations
import argparse, datetime, hashlib, json, math, os, re, shutil, struct, subprocess, sys, tempfile, uuid, zipfile
from pathlib import Path
sys.dont_write_bytecode=True
from preflight import checksums, digest, inventory, read_json, require, safe_name, write_json

KINDS=("qmi-safe","qmi-experimental","transport","machine-safe","machine-experimental","CRC","FIR","RESIDENT")
STAGES=tuple("P"+str(i) for i in range(8))
def package_root():
    # The source tree inside the resident archive contains this script.
    return Path(__file__).resolve().parents[3]
def setup(pkg):
    pkg=pkg.resolve()
    manifest=read_json(pkg/"MANIFEST.json")
    require(isinstance(manifest.get("source"),str) and isinstance(manifest.get("tree"),str),"package identity missing")
    hashes=checksums(pkg,"SHA256SUMS")
    sys.path.insert(0,str(pkg/"source/runtime/compute/tools"))
    import qualification_capture as qc
    return manifest, hashes, qc
def atomic(path,data):
    tmp=path.with_name(path.name+"."+uuid.uuid4().hex+".tmp")
    try:
        with tmp.open("x",encoding="utf-8") as f:
            json.dump(data,f,indent=2,allow_nan=False);f.write("\n");f.flush();os.fsync(f.fileno())
        os.replace(tmp,path)
    finally:
        if tmp.exists(): tmp.unlink()
def image_dir(pkg,kind):
    require(kind in KINDS,"unknown image")
    return pkg/"targets"/(("compute-esp32s3-" if kind in ("CRC","FIR","RESIDENT") else "compute-rp2350-")+kind+"-build-only")
def verify_image(pkg,manifest,kind):
    d=image_dir(pkg,kind)
    require((d/"source.txt").read_text(encoding="utf-8").splitlines()==[manifest["source"],manifest["tree"]],"target source/tree mismatch")
    h=checksums(d,"SHA256SUMS")
    candidates=[n for n in h if n.endswith(".elf")]
    require(len(candidates)==1,"need exactly one ELF in target package")
    return d,candidates[0],h
def new_session(root, manifest,qc,pop,operator,board,kind):
    require(pop in ("A-SAFE","A-MEM"),"invalid population")
    require(operator.strip() and board.strip(),"operator and board ID required")
    root.mkdir(parents=True,exist_ok=False);(root/"evidence").mkdir()
    record=qc.record_template(manifest["source"])
    record["session"].update({"id":uuid.uuid4().hex,"operator":operator,"started_utc":datetime.datetime.now(datetime.timezone.utc).isoformat(),
                              "population_ref":pop,"board_serials":[board+"/M0",board+"/M1"]})
    meta={"schema":1,"kind":kind,"physical_admission":False,"source":manifest["source"],"tree":manifest["tree"],
          "revision":"Rev-A-ISO005B","population":pop,"board":board,"debugger":"","M0_endpoint":"","M1_endpoint":"",
          "serial_endpoints":{},"status":"DRAFT_HOLD"}
    atomic(root/"session.json",meta);atomic(root/"record.json",record)
def session(root, manifest,qc):
    meta=read_json(root/"session.json");rec=read_json(root/"record.json")
    require(meta["source"]==manifest["source"]==rec["source_sha"] and meta["tree"]==manifest["tree"],"session source mismatch")
    require(meta["revision"]=="Rev-A-ISO005B" and meta["population"] in ("A-SAFE","A-MEM")
            and rec["session"]["population_ref"]==meta["population"],"session board/population mismatch")
    require(rec["session"]["board_serials"]==[meta["board"]+"/M0",meta["board"]+"/M1"],"session tile identity mismatch")
    require(meta["kind"] in ("OFFLINE_DEMO","OWNER_OBSERVATION") and meta["physical_admission"] is False,"unrecognized evidence category")
    if meta["kind"]=="OFFLINE_DEMO":
        require(rec["hardware_present"] is False and all(s["status"]!="PASS" for s in rec["stages"].values()),"synthetic record cannot claim physical PASS")
    if meta["population"]=="A-SAFE":
        require(all(rec["stages"][s]["status"]!="PASS" for s in STAGES[2:]),"A-SAFE cannot enter A-MEM PSRAM chain")
    report=qc.validate(rec,root)
    # Evidence must be bundled, not an external absolute path.
    def traverse(x):
        if isinstance(x,dict):
            if {"path","sha256","bytes"}<=x.keys():
                n=x["path"]; safe_name(n);f=root/n
                require(f.is_file() and not f.is_symlink() and f.resolve().is_relative_to(root.resolve())
                        and digest(f)==x["sha256"] and f.stat().st_size==x["bytes"],"unbundled/corrupt evidence "+n)
            for v in x.values():traverse(v)
        elif isinstance(x,list):
            for v in x:traverse(v)
    traverse(rec)
    return meta,rec,report
def attach(root,path,qc):
    require(path.is_file() and path.stat().st_size>0,"nonempty evidence file required")
    name=uuid.uuid4().hex+"-"+path.name
    safe_name(name);d=root/"evidence"/name;shutil.copyfile(path,d)
    item=qc.file_record(d);item["path"]=d.relative_to(root).as_posix()
    return item
def qmi_snapshot(path):
    # Decode the exact 31-word mailbox layout in mailbox.h, little endian.
    fields=("command_seq command arm_key population_key requested_hz test_bytes seed abort_requested "
            "snapshot_begin result state experimental completed_seq nominal_hz system_hz verified_bytes "
            "first_bad_address expected observed errors timeouts aborts id0 id1 read_bytes_low read_bytes_high "
            "write_bytes_low write_bytes_high transactions_low transactions_high snapshot_end").split()
    b=path.read_bytes();require(len(b)==4*len(fields),"incorrect QMI mailbox dump length")
    d=dict(zip(fields,struct.unpack("<"+"I"*len(fields),b)))
    require(d["snapshot_begin"]==d["snapshot_end"] and not d["snapshot_begin"]%2,"incoherent mailbox snapshot")
    d["id"]=[d.pop("id0"),d.pop("id1")]
    return d
def isolation_snapshot(path):
    """Separate 005B diagnostic object; no analogue or physical claim."""
    fields="begin magic version state reason request fixture pg gate dwell_us requests build_enable fault cycle window selected completed grade_ce_ns profile_hz done end".split()
    b=path.read_bytes();require(len(b)==84,"incorrect ISO005B diagnostic dump length")
    d=dict(zip(fields,struct.unpack("<21I",b)))
    require(d["magic"]==0x49303542 and d["version"]==3,"ISO005B identity mismatch")
    require(d["begin"]==d["end"] and d["begin"]!=0 and not d["begin"]%2,"incoherent 005B snapshot")
    require(d["state"]<=6 and d["reason"]<=7,"invalid diagnostic enum")
    require(all(d[k] in (0,1) for k in ("request","fixture","pg","gate","build_enable","fault","cycle","window","selected","done")),"invalid digital observation")
    require(d["grade_ce_ns"]==8000 and d["profile_hz"]==15000000 and d["completed"]<=d["requests"],"invalid standard-grade profile or ticket counts")
    return d
def mailbox_snapshot(kind,path,source,repeat=None):
    """Decode externally captured idle SRAM bytes; never connect to a probe."""
    if kind=="qmi":return qmi_snapshot(path)
    b=path.read_bytes()
    if kind=="machine":
        fields=("magic version command_sequence command arm_key population_key tile bank_epoch client_epoch:2 "
                "worker_mask requested_hz psram_requested_hz verify_bytes verify_seed abort_requested "
                "snapshot_begin result state experimental completed_sequence bank_id bank_capacity psram_state "
                "verified_bytes psram_errors port_state:2 port_actual_hz:2 port_completed:2 port_faults:2 "
                "bank_live_objects bank_used_pages job_submitted job_completed job_failed kernel_steps "
                "kernel_time_us_low kernel_time_us_high wire_bytes_low:2 wire_bytes_high:2 snapshot_end").split()
        n=sum(int(f.split(":")[1]) if ":" in f else 1 for f in fields)
        require(len(b)==4*n+48,"incorrect machine mailbox dump length")
        w=struct.unpack("<"+"I"*n,b[:4*n]);d={};i=0
        for f in fields:
            if ":" in f:
                key,k=f.split(":");k=int(k);d[key]=list(w[i:i+k]);i+=k
            else:d[f]=w[i];i+=1
        require(d["magic"]==0x434d4d31 and d["version"]==1,"machine mailbox identity mismatch")
        require(d["snapshot_begin"]==d["snapshot_end"] and not d["snapshot_begin"]%2,"incoherent mailbox snapshot")
        tail=b[4*n:]
    elif kind=="transport":
        fields=("magic version command command_sequence acknowledged role requested_hz local_epoch remote_epoch "
                "response phase actual_hz wire_tx_bytes wire_rx_bytes descriptor_generation transport_faults").split()
        require(len(b)==64+2048+48,"incorrect transport mailbox dump length")
        require(repeat is not None and repeat.read_bytes()==b,"transport needs two identical idle dumps (no seqlock)")
        d=dict(zip(fields,struct.unpack("<16I",b[:64])))
        require(d["magic"]==0x434d5431 and d["version"]==1,"transport mailbox identity mismatch")
        require(d["command_sequence"]==d["acknowledged"] and d["phase"] in (0,1,7),"transport dump not acknowledged idle/terminal")
        d["tx"]=list(b[64:1088]);d["rx"]=list(b[1088:2112]);tail=b[2112:]
    else:raise ValueError("unknown mailbox kind")
    d["source"]=tail.split(b"\0",1)[0].decode("ascii")
    require(re.fullmatch(r"[0-9a-f]{40}",d["source"]) is not None and d["source"]==source,"mailbox source mismatch")
    return d
def editable_stage(meta,rec,stage):
    require(meta["kind"]=="OWNER_OBSERVATION","demo cannot record physical observations")
    require(rec["stages"][stage]["status"]!="PASS","stage already reviewed; retain evidence and start a new session")
    return rec["stages"][stage]
def rail_record(node,minimum,maximum,measured,limit_ref,instrument_ref):
    require(all(math.isfinite(v) and -1000<v<1000 for v in (minimum,maximum,measured)) and minimum<=maximum,"invalid rail values/limits")
    require(all(x.strip() for x in (node,limit_ref,instrument_ref)),"rail provenance required")
    return {"node":node,"minimum_v":minimum,"maximum_v":maximum,"measured_v":measured,"limit_authority_ref":limit_ref,"instrument_ref":instrument_ref,
            "within_recorded_limits":minimum<=measured<=maximum}
def export_session(root,out,manifest,qc):
    meta,rec,report=session(root,manifest,qc)
    require(report["schema_valid"],"inconsistent record; inspect status")
    require(not out.exists() and not out.resolve().is_relative_to(root.resolve()),"output must be new and outside session")
    with tempfile.TemporaryDirectory() as td:
        stage=Path(td)/"session";shutil.copytree(root,stage)
        write_json(stage/"validation.json",report)
        h=inventory(stage)
        (stage/"SHA256SUMS").write_text("".join(f"{v}  {k}\n" for k,v in h.items()),encoding="utf-8")
        with zipfile.ZipFile(out,"x",zipfile.ZIP_DEFLATED) as z:
            for n in sorted(inventory(stage)):z.write(stage/n,n)
        with zipfile.ZipFile(out) as z:
            require(z.testzip() is None,"evidence archive corruption")
            for n,v in h.items():require(hashlib.sha256(z.read(n)).hexdigest()==v,"exported evidence changed")
    return {"archive":str(out),"sha256":digest(out),"evidence_kind":meta["kind"],"physical_admission":False}
def main(argv=None):
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--package",type=Path,default=package_root())
    sub=p.add_subparsers(dest="cmd",required=True)
    a=sub.add_parser("init");a.add_argument("session",type=Path);a.add_argument("--population",choices=("A-SAFE","A-MEM"),required=True)
    a.add_argument("--operator",required=True);a.add_argument("--board",required=True);a.add_argument("--demo",action="store_true")
    for name in ("status","guide"):
        a=sub.add_parser(name);a.add_argument("session",type=Path)
    a=sub.add_parser("image");a.add_argument("kind",choices=KINDS)
    a=sub.add_parser("attach");a.add_argument("session",type=Path);a.add_argument("stage",choices=STAGES);a.add_argument("file",type=Path)
    a=sub.add_parser("qmi-decode");a.add_argument("dump",type=Path)
    a=sub.add_parser("isolation-decode");a.add_argument("dump",type=Path)
    a=sub.add_parser("mailbox-decode");a.add_argument("kind",choices=("qmi","machine","transport"));a.add_argument("dump",type=Path);a.add_argument("--repeat",type=Path)
    a=sub.add_parser("snapshot");a.add_argument("session",type=Path);a.add_argument("stage",choices=STAGES);a.add_argument("capture_id");a.add_argument("position",choices=("before","after"));a.add_argument("dump",type=Path);a.add_argument("--repeat",type=Path)
    a=sub.add_parser("rail");a.add_argument("session",type=Path);a.add_argument("--node",required=True);a.add_argument("--minimum-v",type=float,required=True);a.add_argument("--maximum-v",type=float,required=True);a.add_argument("--measured-v",type=float,required=True);a.add_argument("--limit-ref",required=True);a.add_argument("--instrument-ref",required=True);a.add_argument("--evidence",type=Path,required=True)
    a=sub.add_parser("check");a.add_argument("session",type=Path);a.add_argument("stage",choices=STAGES);a.add_argument("name");a.add_argument("--evidence",type=Path,required=True)
    a=sub.add_parser("interrupt");a.add_argument("session",type=Path);a.add_argument("stage",choices=STAGES);a.add_argument("--reason",required=True);a.add_argument("--evidence",type=Path,required=True)
    a=sub.add_parser("import-s3");a.add_argument("session",type=Path);a.add_argument("stage",choices=("P4","P5","P6","P7"))
    a.add_argument("log",type=Path);a.add_argument("--tile",type=int,choices=(0,1),required=True);a.add_argument("--kind",choices=("CRC","FIR","RESIDENT"),required=True)
    a.add_argument("--capture-id",required=True);a.add_argument("--epoch-session",required=True)
    a=sub.add_parser("configure");a.add_argument("session",type=Path);a.add_argument("--debugger",required=True);a.add_argument("--m0",required=True);a.add_argument("--m1",required=True);a.add_argument("--serial",action="append",default=[]);a.add_argument("--fixture-ref",required=True);a.add_argument("--rail-policy-ref",required=True);a.add_argument("--epoch-authority-ref",required=True);a.add_argument("--hardware-observation-ref")
    a=sub.add_parser("capture-template");a.add_argument("session",type=Path);a.add_argument("stage",choices=STAGES);a.add_argument("--tile",type=int,choices=(0,1),required=True);a.add_argument("--kind",choices=KINDS[:5],required=True);a.add_argument("--capture-id",required=True)
    a=sub.add_parser("review");a.add_argument("session",type=Path);a.add_argument("stage",choices=STAGES);a.add_argument("--status",choices=("HOLD","PASS"),required=True);a.add_argument("--operator-review-ref",required=True)
    a=sub.add_parser("export");a.add_argument("session",type=Path);a.add_argument("archive",type=Path)
    a=sub.add_parser("demo");a.add_argument("session",type=Path)
    args=p.parse_args(argv)
    try:
        pkg=args.package.resolve();manifest,_,qc=setup(pkg)
        if args.cmd=="image":
            d,elf,h=verify_image(pkg,manifest,args.kind)
            print(json.dumps({"path":str(d/elf),"sha256":h[elf],"source":manifest["source"],"tree":manifest["tree"],
                              "build_only":True,"physical_admission":False},indent=2));return 0
        if args.cmd=="qmi-decode":
            print(json.dumps({"snapshot":qmi_snapshot(args.dump),"clock_meaning":"arithmetic estimate; not measured"},indent=2));return 0
        if args.cmd=="isolation-decode":
            print(json.dumps({"snapshot":isolation_snapshot(args.dump),"observation":"sampled digital control only; no analogue or timing proof","physical_admission":False},indent=2));return 0
        if args.cmd=="mailbox-decode":
            print(json.dumps({"snapshot":mailbox_snapshot(args.kind,args.dump,manifest["source"],args.repeat),"clock_meaning":"arithmetic estimate; not measured","physical_admission":False},indent=2));return 0
        root=args.session.resolve()
        require(not root.is_relative_to(pkg),"session must be outside immutable owner archive")
        if args.cmd=="init":
            new_session(root,manifest,qc,args.population,args.operator,args.board,"OFFLINE_DEMO" if args.demo else "OWNER_OBSERVATION")
        elif args.cmd=="demo":
            new_session(root,manifest,qc,"A-MEM","OFFLINE ONLY","SIMULATED","OFFLINE_DEMO")
            with tempfile.TemporaryDirectory() as td:
                d=Path(td)
                qc.fir_fixture(d/"fir",manifest["source"])
                plan=d/"plan.json"
                controller=pkg/"source/runtime/fabric/transport003/tools/benchctl.py"
                subprocess.run([sys.executable,"-B",str(controller),"plan","smoke","--modes","AB","--max-seconds","60","--out",str(plan)],check=True,env={**os.environ,"PYTHONDONTWRITEBYTECODE":"1"})
                (d/"native").mkdir()
                subprocess.run([str(pkg/"bin/resident_lab.exe"),"demo",str(d/"native")],check=True)
                fixture=root/"synthetic-fixtures";fixture.mkdir()
                shutil.copytree(d/"fir",fixture/"fir")
                shutil.copytree(d/"native",fixture/"native")
                shutil.copyfile(plan,fixture/"plan.json")
                fm=read_json(fixture/"fir/manifest.json")
                for name,item in fm["files"].items():item["path"]=name
                write_json(fixture/"fir/manifest.json",fm)
                write_json(fixture/"CLASSIFICATION.json",{"kind":"OFFLINE_DEMO","physical_evidence":False,"native_parallelism":False})
            export_session(root,root.with_suffix(".zip"),manifest,qc)
        else:
            meta,rec,report=session(root,manifest,qc)
            if args.cmd=="attach":
                item=attach(root,args.file,qc);rec["stages"][args.stage]["evidence"].append(item);atomic(root/"record.json",rec)
            elif args.cmd=="snapshot":
                st=editable_stage(meta,rec,args.stage)
                rows=[c for c in st["captures"] if c["id"]==args.capture_id]
                require(len(rows)==1 and rows[0]["kind"] in ("qmi","machine","transport"),"select one existing RP mailbox capture")
                cap=rows[0];d=mailbox_snapshot(cap["kind"],args.dump,manifest["source"],args.repeat)
                require(not any(v is not None and v not in ([],[None,None]) for v in cap[args.position].values()),"snapshot already recorded; preserve it")
                cap[args.position]=d;cap["evidence"].append(attach(root,args.dump,qc))
                if args.repeat:cap["evidence"].append(attach(root,args.repeat,qc))
                atomic(root/"record.json",rec)
            elif args.cmd=="rail":
                st=editable_stage(meta,rec,"P0")
                row=rail_record(args.node,args.minimum_v,args.maximum_v,args.measured_v,args.limit_ref,args.instrument_ref)
                row["raw_evidence"]=attach(root,args.evidence,qc)
                st["measurements"].append(row);st["evidence"].append(row["raw_evidence"])
                atomic(root/"record.json",rec)
                print(json.dumps(row,indent=2))
            elif args.cmd=="check":
                st=editable_stage(meta,rec,args.stage)
                require(args.name in st["checks"],"unknown campaign check")
                st["evidence"].append(attach(root,args.evidence,qc));st["checks"][args.name]=True
                atomic(root/"record.json",rec)
            elif args.cmd=="interrupt":
                require(meta["kind"]=="OWNER_OBSERVATION" and args.reason.strip(),"operator observation/reason required")
                st=rec["stages"][args.stage]
                st["evidence"].append(attach(root,args.evidence,qc))
                st["notes"]+="\nINTERRUPTED: "+args.reason+"; owner review and fresh epoch required before further trials."
                for stage in STAGES[STAGES.index(args.stage):]:
                    if stage==args.stage or rec["stages"][stage]["status"]=="PASS":rec["stages"][stage]["status"]="HOLD"
                atomic(root/"record.json",rec)
            elif args.cmd=="configure":
                require(meta["kind"]=="OWNER_OBSERVATION","demo cannot configure physical hardware")
                require(args.m0!=args.m1,"explicit distinct tile debug selections required")
                meta.update({"debugger":args.debugger,"M0_endpoint":args.m0,"M1_endpoint":args.m1,"serial_endpoints":args.serial})
                rec["session"].update({"fixture_ref":args.fixture_ref,"rail_policy_ref":args.rail_policy_ref,
                                       "epoch_authority_ref":args.epoch_authority_ref})
                if args.hardware_observation_ref:
                    meta["hardware_observation_ref"]=args.hardware_observation_ref
                    rec["hardware_present"]=True
                atomic(root/"session.json",meta);atomic(root/"record.json",rec)
            elif args.cmd=="capture-template":
                editable_stage(meta,rec,args.stage)
                d,elf,h=verify_image(pkg,manifest,args.kind)
                kind="qmi" if args.kind.startswith("qmi") else "machine" if args.kind.startswith("machine") else "transport"
                image=attach(root,d/elf,qc)
                rec["artifacts"][args.kind]={"kind":kind,"source_sha":manifest["source"],"binary":image,
                                             "experimental":int(args.kind.endswith("experimental") or args.kind=="transport")}
                require(all(c["id"]!=args.capture_id for s in rec["stages"].values() for c in s["captures"]),"duplicate capture")
                rec["stages"][args.stage]["captures"].append(qc.capture_template(kind,args.tile,args.kind,args.capture_id))
                atomic(root/"record.json",rec)
            elif args.cmd=="review":
                require(meta["kind"]=="OWNER_OBSERVATION","demo cannot review physical stages")
                require(args.operator_review_ref.strip(),"operator review reference required")
                if args.status=="PASS":
                    require(rec["hardware_present"] is True and meta.get("hardware_observation_ref"),"explicit physical observation required")
                    require(meta["population"]=="A-MEM" or args.stage in ("P0","P1"),"A-SAFE cannot enter A-MEM chain")
                record=rec["stages"][args.stage];record["status"]=args.status
                record["notes"]+="\nOwner review: "+args.operator_review_ref
                reviewed=qc.validate(rec,root)
                require(reviewed["schema_valid"],"stage refused: "+str(reviewed["errors"]))
                atomic(root/"record.json",rec)
            elif args.cmd=="import-s3":
                editable_stage(meta,rec,args.stage)
                d,elf,h=verify_image(pkg,manifest,args.kind)
                image=attach(root,d/elf,qc);log=attach(root,args.log,qc)
                mode={"CRC":"CRC","FIR":"FIR_Q15","RESIDENT":"CA_WORLD"}[args.kind]
                cap=qc.import_s3(root/log["path"],args.tile,args.kind,args.capture_id,args.epoch_session)
                cap["evidence"]=[log]
                require(cap["after"]["source"]==manifest["source"] and cap["after"].get("workload","CRC")==mode,"log/source/image mismatch")
                record_image={"kind":"s3","source_sha":manifest["source"],"experimental":0,"workload":mode,"binary":image}
                if mode=="CRC":record_image["crc_repeats"]=8
                elif mode=="FIR_Q15":record_image["fir_jobs"]=8
                else:record_image["world_jobs"]=2
                require(args.kind not in rec["artifacts"] or rec["artifacts"][args.kind]["binary"]["sha256"]==image["sha256"],"image identity changed")
                require(all(c["id"]!=args.capture_id for s in rec["stages"].values() for c in s["captures"]),"duplicate capture")
                rec["artifacts"][args.kind]=record_image;rec["stages"][args.stage]["captures"].append(cap);atomic(root/"record.json",rec)
            elif args.cmd=="export":
                print(json.dumps(export_session(root,args.archive.resolve(),manifest,qc),indent=2));return 0
            elif args.cmd=="guide":
                print((pkg/"source/docs/dual-rp2350-compute-renaissance-001/FIRST-ARTICLE.md").read_text(encoding="utf-8"))
            else:
                print(json.dumps({"session":meta,"stage_status":{k:v["status"] for k,v in rec["stages"].items()},
                                  "validation":report},indent=2));return 0 if report["schema_valid"] else 1
        print("Recorded locally. Draft/HOLD. No hardware command issued.")
        return 0
    except (ValueError,KeyError,TypeError,OSError,subprocess.SubprocessError,zipfile.BadZipFile) as e:
        print("REFUSED: "+str(e),file=sys.stderr);return 1
if __name__=="__main__":raise SystemExit(main())
