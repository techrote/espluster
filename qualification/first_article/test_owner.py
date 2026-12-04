import tempfile, unittest, struct
from pathlib import Path
from owner import qmi_snapshot, new_session, session
from preflight import read_json,write_json
class OwnerTests(unittest.TestCase):
    def test_snapshot(self):
        with tempfile.TemporaryDirectory() as t:
            p=Path(t)/"mailbox.bin"; words=[0]*31;words[8]=words[-1]=8;words[22]=0xabcdef
            p.write_bytes(struct.pack("<31I",*words))
            self.assertEqual(qmi_snapshot(p)["id"],[0xabcdef,0])
            words[-1]=10;p.write_bytes(struct.pack("<31I",*words))
            with self.assertRaises(ValueError):qmi_snapshot(p)
            p.write_bytes(b"short")
            with self.assertRaises(ValueError):qmi_snapshot(p)
    def test_synthetic_stage_and_source_refusal(self):
        import sys
        sys.path.insert(0,str(Path(__file__).resolve().parents[2]/"runtime/compute/tools"))
        import qualification_capture as qc
        manifest={"source":"a"*40,"tree":"b"*40}
        with tempfile.TemporaryDirectory() as t:
            d=Path(t)/"demo";new_session(d,manifest,qc,"A-MEM","test","test","OFFLINE_DEMO")
            self.assertTrue(session(d,manifest,qc)[2]["schema_valid"])
            r=read_json(d/"record.json");r["stages"]["P1"]["status"]="PASS";write_json(d/"record.json",r)
            with self.assertRaises(ValueError):session(d,manifest,qc)
            r["stages"]["P1"]["status"]="NOT_RUN";r["source_sha"]="c"*40;write_json(d/"record.json",r)
            with self.assertRaises(ValueError):session(d,manifest,qc)
if __name__=="__main__":unittest.main()
