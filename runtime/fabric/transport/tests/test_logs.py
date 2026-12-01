import pathlib,sys,unittest,copy
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/"tools"))
from check_logs import evaluate,digest
def fixture(mode,fault):
    blocks=2;ops=2*blocks+4;n=blocks*960
    common={"schema":1,"evidence_kind":"firmware_report_unverified","physical_admission":False,"source":"a"*40,
        "mode":mode,"client_epoch":1,"bank_epoch":2,"requested_hz":1000000,"blocks":blocks,"fault":fault,
        "result":"PASS_CANDIDATE","reason":"complete","slots":2+2*ops+3*fault,"elapsed_us":300000,"bad_slots":0,
        "operations":ops,"replays":0,"retry_sends":0,"injected_drop":0,"write_bytes":n,"read_bytes":n,
        "live_objects":0,"used_pages":0,"rejected":0,"digest":digest(blocks),"p50_us":10000,"p95_us":20000,"p99_us":20000,"max_us":20000}
    rp={**common,"board":"pico2","actual_hz":1000000,"wire_us":200000}
    s3={**common,"board":"esp32s3","actual_hz":0,"wire_us":0}
    c,b=(rp,s3) if mode=="A" else (s3,rp)
    c.update(role="client",retry_sends=fault,injected_drop=fault)
    b.update(role="bank",read_bytes=n+960,replays=fault,digest="811c9dc5",p50_us=0,p95_us=0,p99_us=0,max_us=0)
    m={"evidence_kind":"synthetic","operator":"test","rp_revision":"synthetic","s3_revision":"synthetic","fixture_revision":"synthetic",
       "source_commit":"a"*40,"scope_trace_sha256":"b"*64,"rp_binary_sha256":"c"*64,"s3_binary_sha256":"d"*64}
    return rp,s3,m
class Reports(unittest.TestCase):
    def test_valid_synthetic(self):
        for mode in "AB":
            for fault in (0,1):
                r=evaluate(*fixture(mode,fault))
                self.assertEqual(r["verdict"],"REPORTS_MATCH_NOT_PHYSICAL_ADMISSION",r)
                self.assertFalse(r["physical_admission"])
    def test_faults(self):
        for key,value in (("digest","00000000"),("bad_slots",1),("slots",123),("source","b"*40),
                          ("operations",0),("client_epoch",4),("elapsed_us",0),("retry_sends",99),
                          ("role","bank"),("physical_admission",True),("read_bytes",-1),("result","FAIL")):
            rp,s3,m=fixture("A",0);rp[key]=value
            self.assertEqual(evaluate(rp,s3,m)["verdict"],"REJECTED",key)
        rp,s3,m=fixture("B",1);m["scope_trace_sha256"]=""
        self.assertEqual(evaluate(rp,s3,m)["verdict"],"REJECTED")
if __name__=="__main__":unittest.main()
