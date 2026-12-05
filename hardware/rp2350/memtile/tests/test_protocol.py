"""Compile the same diagnostic command parser as the firmware and test via ctypes."""
import ctypes,pathlib,subprocess,tempfile,unittest,random
ROOT=pathlib.Path(__file__).resolve().parents[0]
SOURCE=ROOT/'diag.c' if (ROOT/'diag.c').exists() else ROOT.parent/'firmware/diag.c'
class Protocol(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp=tempfile.TemporaryDirectory()
        so=pathlib.Path(cls.tmp.name)/'diag.so'
        subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-shared','-fPIC',str(SOURCE),'-o',str(so)],check=True)
        cls.lib=ctypes.CDLL(str(so))
        cls.lib.mt_parse.argtypes=[ctypes.c_char_p,ctypes.c_size_t]
        cls.lib.mt_pattern.argtypes=[ctypes.c_uint32,ctypes.c_uint]
        cls.lib.mt_pattern.restype=ctypes.c_uint32
        cls.lib.mt_span_valid.argtypes=[ctypes.c_uint32,ctypes.c_uint32]
    @classmethod
    def tearDownClass(cls): cls.tmp.cleanup()
    def test_commands(self):
        table={b'STATUS':1,b'INIT':2,b'DESTROY ALL RAM':3,b'STOP':4}
        for key,val in table.items():
            self.assertEqual(self.lib.mt_parse(key,len(key)),val)
            for bad in (key+b' ',key[:-1],key.lower(),b' '+key,key+b'\0'):
                self.assertEqual(self.lib.mt_parse(bad,len(bad)),0)
        rng=random.Random(12345)
        for _ in range(10000):
            p=rng.randbytes(rng.randrange(0,65))
            self.assertEqual(self.lib.mt_parse(p,len(p)),table.get(p,0))
    def test_patterns(self):
        rng=random.Random(45)
        for i in [0,255,256,257,0x1fffff]+[rng.randrange(0x200000) for _ in range(10000)]:
            v=((i*0x9e3779b1)&0xffffffff)^0xa5c3517d
            self.assertEqual(self.lib.mt_pattern(i,0),v)
            self.assertEqual(self.lib.mt_pattern(i,1),v^0xffffffff)
    def test_bounds(self):
        for a,n,expected in [(0,4,1),(0,0x800000,1),(0x7ffffc,4,1),(0x7ffffc,8,0),(0x800000,4,0),(0,0,0),(1,4,0),(4,1,0),(0xffffffff,4,0),(4,0xffffffff,0)]:
            self.assertEqual(self.lib.mt_span_valid(a,n),expected)
        rng=random.Random(11)
        for _ in range(10000):
            a=rng.randrange(0x1000000); n=rng.randrange(0x1000000)
            self.assertEqual(self.lib.mt_span_valid(a,n),int(a<0x800000 and n>0 and a+n<=0x800000 and a%4==0 and n%4==0))
if __name__=='__main__': unittest.main()
