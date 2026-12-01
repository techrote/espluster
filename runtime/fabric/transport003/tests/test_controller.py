import pathlib,sys,tempfile,unittest,json,io
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/"tools"))
from benchctl import reserve,package,atomic_json,validate_fixture,coordinate,Endpoint
from evidence import plan,sha,expected,MIB
TOKEN="0123456789abcdef";SOURCE="a"*40
class FakeSerial:
    def __init__(self,tag,case,shared,bad=""):
        self.tag=tag;self.case=case;self.shared=shared;self.bad=bad;self.buf=bytearray();self.sent=[]
    @property
    def in_waiting(self):return len(self.buf)
    def read(self,n):r=bytes(self.buf[:n]);del self.buf[:n];return r
    def push(self,k,record):self.buf.extend(("FABRIC3_"+k+" "+json.dumps(record)+"\r\n").encode())
    def write(self,b):
        s=b.decode().strip();self.sent.append(s);self.shared.append((self.tag,s))
        board="pico2" if self.tag=="rp" else "esp32s3"
        if s.startswith("IDENT3 "):
            self.push("ID",{"schema":3,"board":board,"source":"b"*40 if self.bad=="identity" else SOURCE,
                            "token":s.split()[1],"state":"WAIT_ARM","arena":65536})
        elif s.startswith("ARM3 "):
            self.push("ARMED",{"board":board,"token":TOKEN,"mode":self.case["mode"],"client_epoch":1,"bank_epoch":2,
                **{k:self.case[k] for k in ("hz","block_bytes","blocks","cycles","fault","max_seconds")}})
            if self.tag=="rp":
                self.push("RESULT",{"result":"FAIL" if self.bad=="terminal" else "PASS_CANDIDATE"})
                if self.bad!="terminal":self.peer.push("RESULT",{"result":"PASS_CANDIDATE"})
        return len(b)
class Clock:
    def __init__(self):self.t=0
    def now(self):return self.t
    def sleep(self,n):self.t+=n
class Tests(unittest.TestCase):
    def test_ledger(self):
        with tempfile.TemporaryDirectory() as d:
            p=pathlib.Path(d)/"epochs.json"
            self.assertEqual(reserve(p,1000,"a"),(1001,1002))
            self.assertEqual(reserve(p,0,"b"),(1003,1004))
            self.assertEqual(reserve(p,2000,"c"),(2001,2002))
            p.with_name(p.name+".lock").write_text("other")
            with self.assertRaises(ValueError):reserve(p,0,"d")
            p.with_name(p.name+".lock").unlink()
            atomic_json(p,{"schema":1,"last":0xffffffff})
            with self.assertRaises(ValueError):reserve(p,0,"e")
    def test_package(self):
        with tempfile.TemporaryDirectory() as d:
            p=pathlib.Path(d);names=["fabric_transport003_rp.uf2","fabric_transport003_rp.elf","fabric_transport003_rp.bin"]
            for n in names:(p/n).write_bytes(n.encode())
            (p/"source.txt").write_text(SOURCE+"\n"+"b"*40+"\n")
            atomic_json(p/"package.json",{"schema":3,"board":"pico2","source":SOURCE,"tree":"b"*40})
            (p/"SHA256SUMS").write_text("".join(f"{sha(p/n)}  {n}\n" for n in names))
            self.assertEqual(package(p,"pico2")["source"],SOURCE)
            with self.assertRaises(ValueError):package(p,"pico")
            (p/names[0]).write_text("tampered")
            with self.assertRaises(ValueError):package(p,"pico2")
    def test_plans_fixture(self):
        s=plan("sustained","B",[1000000],7200)["cases"][0]
        self.assertEqual(s["cycles"],1707);self.assertGreaterEqual(expected(s)[0],100*MIB)
        soak=plan("soak","B",[10000000],7200)["cases"][0]
        self.assertGreaterEqual(soak["ideal_wire_seconds"],1800)
        self.assertEqual(len(plan("sweep","AB",list((1000000,2000000,5000000,10000000)))["cases"]),32)
        with self.assertRaises(ValueError):validate_fixture({},s)
    def make(self,bad=""):
        c=plan("smoke","B",[1000000],30)["cases"][0];shared=[]
        r,s=FakeSerial("rp",c,shared,bad),FakeSerial("s3",c,shared)
        r.peer=s;s.peer=r
        rp=Endpoint("COM1",r,io.BytesIO(),io.StringIO(),"rp")
        s3=Endpoint("COM2",s,io.BytesIO(),io.StringIO(),"s3")
        return rp,s3,c,shared
    def test_sequence(self):
        rp,s3,c,shared=self.make();clock=Clock()
        out=coordinate(rp,s3,c,SOURCE,"pico2",TOKEN,1,2,clock.now,clock.sleep)
        self.assertEqual(set(out),{"rp","s3"})
        self.assertEqual([x[0] for x in shared if x[1].startswith("ARM3 ")],["s3","rp"])
        self.assertFalse(any(x[1].startswith("ABORT") for x in shared))
    def test_wrong_identity(self):
        rp,s3,c,shared=self.make("identity");clock=Clock()
        with self.assertRaises(ValueError):coordinate(rp,s3,c,SOURCE,"pico2",TOKEN,1,2,clock.now,clock.sleep)
        self.assertFalse(any(x[1].startswith("ARM") for x in shared))
    def test_terminal_fault(self):
        rp,s3,c,shared=self.make("terminal");clock=Clock()
        with self.assertRaises(RuntimeError):coordinate(rp,s3,c,SOURCE,"pico2",TOKEN,1,2,clock.now,clock.sleep)
        self.assertEqual(shared[-1],("rp","ABORT3 "+TOKEN))
if __name__=="__main__":unittest.main(verbosity=2)
