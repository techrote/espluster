import json,pathlib,subprocess,sys,unittest
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/"tools"))
from evidence import evaluate,expected,make_case,plan,digest,MIB
def verify(binary,arg):
    raw=subprocess.check_output([binary,arg],text=True)
    r=[json.loads(l.split("FABRIC3_RESULT ",1)[1]) for l in raw.splitlines() if l.startswith("FABRIC3_RESULT ")]
    assert len(r)==(2 if arg=="--sustained" else 8)
    for i in range(0,len(r),2):
        rp,s3=r[i:i+2]
        c={k:rp[k] for k in ("mode","block_bytes","blocks","cycles","fault","max_seconds")}
        c.update(hz=rp["requested_hz"],target_bytes=rp["block_bytes"]*rp["blocks"]*rp["cycles"],min_seconds=0,id="synthetic")
        meta={"case":c,"source_commit":"a"*40,"token":"0123456789abcdef","client_epoch":1001,"bank_epoch":1002,
              "rp_package_sha256":"b"*64,"s3_package_sha256":"c"*64,"scope_trace_sha256":"d"*64,
              "evidence_kind":"synthetic","operator":"CI","rp_revision":"synthetic","s3_revision":"synthetic","fixture_revision":"synthetic"}
        result=evaluate(rp,s3,meta)
        assert result["verdict"]=="REPORTS_MATCH_NOT_PHYSICAL_ADMISSION",result
        assert result["physical_admission"] is False
        for k,v in (("digest","00000000"),("lat_hist",[0]*64),("slots",0),("service_us",10**15),("injected_drop",9)):
            client=rp if c["mode"]=="A" else s3
            bad={**client,k:v}
            assert evaluate(bad,s3,meta)["verdict"]=="REJECTED" if client is rp else evaluate(rp,bad,meta)["verdict"]=="REJECTED",k
        if arg=="--sustained":
            assert result["bytes_each"]>=100*MIB and result["replays"]==1
            print("PASS 100MiB-each synthetic full actor/digest witness",json.dumps(result,sort_keys=True))
    if arg!="--sustained":print("PASS four actual C report pairs, independent Python oracle and negative tests (synthetic)")
if __name__=="__main__":
    verify(sys.argv[1],sys.argv[2] if len(sys.argv)>2 else "--reports")
    for hz in (1000000,10000000):
        p=plan("soak","B",[hz],21600)
        c=p["cases"][0]
        assert expected(c)[0]>=100*MIB and c["ideal_wire_seconds"]>=1800
