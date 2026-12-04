import json, tempfile, unittest, hashlib, zipfile
from pathlib import Path
from preflight import *
class NegativeTests(unittest.TestCase):
    def setUp(self):
        self.t=tempfile.TemporaryDirectory(); self.root=Path(self.t.name)
    def tearDown(self): self.t.cleanup()
    def put(self,n,s): (self.root/n).write_text(s,encoding="utf-8")
    def test_hash_complete_then_corruption(self):
        self.put("x","abc"); self.put("checksums.sha256",digest(self.root/"x")+"  x\n")
        self.assertEqual(len(checksums(self.root)),1)
        self.put("x","abd")
        with self.assertRaises(ValueError): checksums(self.root)
    def test_unhashed_payload(self):
        self.put("x","abc"); self.put("checksums.sha256",digest(self.root/"x")+"  x\n"); self.put("y","hidden")
        with self.assertRaises(ValueError): checksums(self.root)
    def test_traversal_and_duplicate(self):
        for name in ("../a","/a","C:/a","a\\b","a//b"):
            with self.subTest(name=name), self.assertRaises(ValueError): safe_name(name)
        with self.assertRaises(ValueError): reference_rows([{"r":"U1 U2"},{"r":"U2"}],"r")
    def test_false_drc_report(self):
        p=self.root/"drc.json"
        for obj in ({"kicad_version":"9.0","violations":[]},
                    {"kicad_version":"9.0","violations":[],"unconnected_items":[{}],"schematic_parity":[]}):
            write_json(p,obj)
            with self.assertRaises(ValueError): rule_report(p,"drc")
        write_json(p,{"kicad_version":"9.0","violations":[],"unconnected_items":[],"schematic_parity":[]})
        rule_report(p,"drc")
    def test_reference_and_pin(self):
        self.put("n.xml",'<export><components><comp ref="U1"><footprint>Lib:QFN</footprint></comp></components><nets><net name="GND"><node ref="U1" pin="1"/></net></nets></export>')
        p=self.root/"n.xml"
        compare_graph(p,{"U1":"Lib:QFN"},{("U1","1"):"GND"},{"U1"})
        for a,b in (({},{}),({"U1":"Lib:QFN"},{("U1","1"):"VCC"}),({"U1":"Wrong"},{("U1","1"):"GND"})):
            with self.assertRaises(ValueError): compare_graph(p,a,b,{"U1"})
    def test_assembly_dispositions(self):
        from convergence_audit import classify
        self.assertEqual(classify("J401",{"Population":"DNP"},"A-MEM"),"DNP")
        self.assertEqual(classify("U2",{"Population":"A-MEM"},"A-SAFE"),"DNP")
        self.assertEqual(classify("J101",{"Population":"A-SAFE A-MEM"},"A-SAFE"),"MANUAL_THT_CANDIDATE")
        self.assertEqual(classify("U2",{"Population":"A-MEM"},"A-MEM"),"SMT_CANDIDATE_NOT_ORDERABLE")
        with self.assertRaises(ValueError): classify("U2",{"Population":"A-MEM"},"A-PG")
    def test_fabrication_outputs(self):
        funcs=["Copper,L1,Top","Copper,L2,Inr","Copper,L3,Inr","Copper,L4,Bot",
               "Soldermask,Top","Soldermask,Bot","Legend,Top","Legend,Bot","Profile,NP"]
        items=[(str(i)+".gbr",("%FSLAX46Y46*%\n%MOMM*%\n%TF.FileFunction,"+k+"*%\nM02*\n").encode()) for i,k in enumerate(funcs)]
        drill=("d.drl",b"M48\nMETRIC\nT01C0.3\n%\nT01\nX1Y2\nM30\n")
        fab_signatures(items+[drill])
        for bad in (items,items[1:]+[drill],items+[("bad.drl",b"fake")]):
            with self.assertRaises(ValueError): fab_signatures(bad)
    def test_zip_duplicate(self):
        p=self.root/"x.zip"
        with zipfile.ZipFile(p,"w") as z: z.writestr("a.gbr","x");z.writestr("A.gbr","y")
        with self.assertRaises(ValueError): zip_items(p)
    def test_population(self):
        self.put("population-matrix.csv","variant,implemented,RP0,PSRAM0,STATIC18_0,SWITCH18_0,RP1,PSRAM1,STATIC18_1,SWITCH18_1\nA-SAFE,yes,POP,DNP,POP,ABSENT,POP,DNP,POP,ABSENT\nA-MEM,yes,POP,POP,POP,ABSENT,POP,POP,POP,ABSENT\nA-PG,no,UNIMPLEMENTED,UNIMPLEMENTED,UNIMPLEMENTED,UNIMPLEMENTED,UNIMPLEMENTED,UNIMPLEMENTED,UNIMPLEMENTED,UNIMPLEMENTED\n")
        self.put("bom-engineering.csv","Designator,MPN,Population\nU1 U11,RP2350A,A-SAFE A-MEM\nU2 U12,APS6404L-SQN-SN,A-MEM\n")
        self.assertEqual(set(ledger(self.root,"A-SAFE")[1]),{"U1","U11"})
        self.assertEqual(set(ledger(self.root,"A-MEM")[1]),{"U1","U2","U11","U12"})
        with self.assertRaises(ValueError): ledger(self.root,"A-PG")
        self.put("bom-engineering.csv","Designator,MPN,Population\nU1 U11,RP2350A,A-SAFE A-MEM\nU2 U12,APS6404L-SQN-SN,A-SAFE A-MEM\n")
        with self.assertRaises(ValueError): ledger(self.root,"A-SAFE")
if __name__=="__main__": unittest.main()
