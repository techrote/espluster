import unittest
from check_capture import evaluate,SIGNALS
META={"evidence_kind":"synthetic","case":"rail_pulse","source_sha":"a"*40,"raw_sha256":"b"*64,
"sample_rate_hz":500_000_000,"voltage_uncertainty_mv":10,"scope":"synthetic",
"board_revision":"B0","lot":"synthetic","fixture_revision":"synthetic","operator":"test"}
def rows(fault=""):
    # Pure synthetic exact bins: 200us off, 20us linear ramp, 2ms
    # dwell, 500us discharge, then 20ms+ off. No physical assertion.
    t=0
    for i in range(23000):
        active=200<=i<2220
        if i<200:v=0
        elif i<220:v=(i-200)*90
        elif i<2220:v=1800
        elif i<2720:v=max(0,1800-(i-2220)*4)
        else:v=0
        if fault=="off" and i==100:v=200
        if fault=="discharge" and i>2220:v=1800
        if fault=="re-enable" and i==3000:active=True
        r={"start_ns":t,"end_ns":t+1000}
        if fault=="gap" and i==200:r["start_ns"]+=1
        for s in SIGNALS:
            val=v if s in ("vdd_u1","vdd_u2","ce") else (2700 if active and s=="en" else 0)
            if fault=="clock" and i==300 and s=="clk":val=900
            if fault=="ce" and i==210 and s=="ce":val=0
            if fault=="pin" and i==300 and s=="dq0":val=2500
            if fault=="rail" and i==300 and s=="vdd_u1":val=2050
            r[s+"_min_mv"]=r[s+"_max_mv"]=val
        t+=1000
        yield r
class Capture(unittest.TestCase):
    def test_accepted_synthetic_only(self):
        a=evaluate(META,rows());self.assertEqual(a["verdict"],"TRACE_LIMITS_MET_NOT_ADMISSION",a);self.assertFalse(a["physical_admission"])
    def test_faults(self):
        for name in ("off","discharge","re-enable","gap","clock","ce","pin","rail"):
            with self.subTest(name=name):self.assertEqual(evaluate(META,rows(name))["verdict"],"REJECTED")
    def test_incomplete(self):
        from itertools import islice
        self.assertEqual(evaluate(META,islice(rows(),1000))["verdict"],"REJECTED")
        self.assertEqual(evaluate({**META,"sample_rate_hz":1000},rows())["verdict"],"REJECTED")
        self.assertEqual(evaluate({**META,"raw_sha256":""},rows())["verdict"],"REJECTED")
if __name__=="__main__":unittest.main()
