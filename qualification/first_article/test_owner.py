import tempfile, unittest, struct
from pathlib import Path
from owner import isolation_snapshot, qmi_snapshot, mailbox_snapshot, rail_record, new_session, session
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
    def test_iso005_snapshot(self):
        with tempfile.TemporaryDirectory() as t:
            p=Path(t)/"iso.bin";w=[8,0x49303542,3,2,0,1,1,1,0,1000,1,1,0,1,1,0,1,8000,15000000,1,8]
            p.write_bytes(struct.pack("<21I",*w))
            self.assertEqual(isolation_snapshot(p)["dwell_us"],1000)
            for i,bad in ((20,10),(1,0),(2,2),(6,2),(3,7),(4,8),(19,2),(17,3000),(18,5000000),(16,2)):
                v=w.copy();v[i]=bad;p.write_bytes(struct.pack("<21I",*v))
                with self.assertRaises(ValueError):isolation_snapshot(p)
            p.write_bytes(struct.pack("<13I",*([0]*13)))
            with self.assertRaises(ValueError):isolation_snapshot(p)
            p.write_bytes(b"short")
            with self.assertRaises(ValueError):isolation_snapshot(p)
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
    def test_machine_and_transport_dump(self):
        with tempfile.TemporaryDirectory() as t:
            p=Path(t)/"dump";repeat=Path(t)/"repeat";source="a"*40
            # 47 words in the C machine ABI, including seven 2-word arrays.
            words=[0]*47;words[0]=0x434d4d31;words[1]=1
            p.write_bytes(struct.pack("<47I",*words)+source.encode()+bytes(8))
            d=mailbox_snapshot("machine",p,source)
            self.assertEqual(d["client_epoch"],[0,0])
            with self.assertRaises(ValueError):mailbox_snapshot("machine",p,"b"*40)
            words[-1]=1;p.write_bytes(struct.pack("<47I",*words)+source.encode()+bytes(8))
            with self.assertRaises(ValueError):mailbox_snapshot("machine",p,source)
            words=[0]*16;words[0]=0x434d5431;words[1]=1;words[10]=1
            b=struct.pack("<16I",*words)+bytes(2048)+source.encode()+bytes(8)
            p.write_bytes(b);repeat.write_bytes(b)
            self.assertEqual(len(mailbox_snapshot("transport",p,source,repeat)["rx"]),1024)
            repeat.write_bytes(b[:-1]+b"\1")
            with self.assertRaises(ValueError):mailbox_snapshot("transport",p,source,repeat)
    def test_rail_limits_not_invented(self):
        self.assertTrue(rail_record("VDD",1.7,1.9,1.8,"approved","meter")["within_recorded_limits"])
        self.assertFalse(rail_record("VDD",1.7,1.9,2.0,"approved","meter")["within_recorded_limits"])
        with self.assertRaises(ValueError):rail_record("VDD",1.9,1.7,1.8,"approved","meter")
        with self.assertRaises(ValueError):rail_record("VDD",1.7,1.9,float("nan"),"approved","meter")
    def test_board_population_refusal(self):
        import sys
        sys.path.insert(0,str(Path(__file__).resolve().parents[2]/"runtime/compute/tools"))
        import qualification_capture as qc
        manifest={"source":"a"*40,"tree":"b"*40}
        with tempfile.TemporaryDirectory() as t:
            d=Path(t)/"board";new_session(d,manifest,qc,"A-SAFE","test","board","OWNER_OBSERVATION")
            r=read_json(d/"record.json");r["session"]["board_serials"][1]="another-board/M1";write_json(d/"record.json",r)
            with self.assertRaises(ValueError):session(d,manifest,qc)
            r["session"]["board_serials"][1]="board/M1";r["session"]["population_ref"]="A-MEM";write_json(d/"record.json",r)
            with self.assertRaises(ValueError):session(d,manifest,qc)
if __name__=="__main__":unittest.main()
