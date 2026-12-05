import csv,json,pathlib,unittest
ROOT=pathlib.Path(__file__).resolve().parents[1]
G=json.loads((ROOT/'tile.json').read_text())
C={c['ref']:c for c in G['components']}
def net(ref,pin):
    return next(p['net'] for p in C[ref]['pins'] if p['n']==pin)
class Tile(unittest.TestCase):
    def test_complete_pin_graph(self):
        self.assertEqual(len(C),len(G['components']))
        for c in C.values():
            ids=[p['n'] for p in c['pins']]
            self.assertEqual(ids,list(range(1,len(ids)+1)))
            self.assertTrue(c['fp'])
        self.assertEqual(len(C['U1']['pins']),61)
        self.assertEqual(len(C['U2']['pins']),8)
        self.assertEqual(len(C['U3']['pins']),20)
        with (ROOT/'pins.csv').open() as f:
            rows=list(csv.DictReader(f))
        self.assertEqual(len(rows),sum(len(c['pins']) for c in C.values()))
        for row in rows:
            self.assertEqual(row['net'],net(row['ref'],int(row['pin'])) or 'NC')
    def test_power(self):
        for p in (1,11,20,30,38,45,44,49,53): self.assertEqual(net('U1',p),'V3V3')
        for p in (6,23,39,50): self.assertEqual(net('U1',p),'V1V1')
        self.assertEqual(net('U1',54),'V1V8')
        self.assertEqual(net('U2',8),'V1V8')
        self.assertEqual(net('U1',61),'GND')
        self.assertEqual(net('U1',47),'GND')
        self.assertEqual(net('U5',5),'V1V8')
    def test_native_qmi(self):
        for i,(a,b,s) in enumerate(zip((60,59,58,57,56,55),(1,2,3,5,6,7),('CS','D1','D2','D0','CLK','D3'))):
            self.assertEqual(net('U1',a),'Q_'+s)
            self.assertEqual(net('U2',b),'M_'+s)
            self.assertEqual(net('U3',2+i),'Q_'+s)
            self.assertEqual(net('U3',18-i),'M_'+s)
        self.assertEqual(net('U3',19),'BUS_OE_N')
        self.assertEqual(net('U4',4),'BUS_OE_N')
        self.assertEqual([net('U4',i) for i in (1,3,6)],['RUN','ARM','QMI_ENABLE'])
        self.assertEqual(net('U1',4),'QMI_ENABLE')
        self.assertEqual(net('U1',5),'ARM')
        self.assertEqual([net('R3',1),net('R3',2)],['M_CS','V1V8'])
        for i,s in enumerate(('CLK','D0','D1','D2','D3')):
            self.assertEqual([net('R'+str(i+4),1),net('R'+str(i+4),2)],['M_'+s,'GND'])
        for ref in ('R9','R10'):
            self.assertEqual(net(ref,2),'GND')
        self.assertEqual(net('R11',2),'V3V3')
    def test_timing_bound(self):
        for sys in range(120_000_000,150_000_001,100_000):
            div=(sys+24_999_999)//25_000_000
            f=sys/div
            bound=(256+84*div+16)/sys
            self.assertLessEqual(f,25e6)
            self.assertLess(bound,8e-6)
            self.assertGreaterEqual((8+(div+1)//2)/sys,18e-9)
    def test_hierarchy(self):
        root=(ROOT/'memtile-carrier.sch').read_text()
        child=(ROOT/'memtile.sch').read_text()
        for p in G['ports']:
            self.assertIn('"'+p+'" B L',root)
            self.assertIn('BiDi ~ 0\n'+p+'\n',child)
        for c in C.values():
            target=child if c['section']=='tile' else root
            self.assertIn('L MemTile:'+c['symbol']+' '+c['ref']+'\n',target)
if __name__=='__main__': unittest.main()
