import csv,json,pathlib,subprocess,tempfile,unittest
ROOT=pathlib.Path(__file__).resolve().parents[1]
G=json.loads((ROOT/'tile.json').read_text())
C={c['ref']:c for c in G['components']}
def net(r,n): return next(p['net'] for p in C[r]['pins'] if p['n']==n)
class TilePG(unittest.TestCase):
    def test_direct_native_qmi(self):
        self.assertNotIn('U3',C);self.assertNotIn('U4',C)
        for i,(m,r) in enumerate(zip([60,56,57,59,58,55],[1,6,5,2,3,7])):
            name='Q_'+['CS','CLK','D0','D1','D2','D3'][i]
            self.assertEqual(net('U1',m),name);self.assertEqual(net('U2',r),name)
        self.assertEqual(net('U1',54),'V1V8');self.assertEqual(net('U2',8),'V1V8')
        self.assertEqual(net('U5',5),'V1V8');self.assertEqual(net('U5',1),'V3V3')
        self.assertEqual(net('U1',61),'GND');self.assertEqual(net('U2',4),'GND')
        self.assertEqual([net('R3',1),net('R3',2)],['Q_CS','V1V8'])
        for i,k in enumerate(['CLK','D0','D1','D2','D3']):
            self.assertEqual([net('R'+str(i+4),1),net('R'+str(i+4),2)],['Q_'+k,'GND'])
    def test_enable_and_measurement(self):
        self.assertEqual(net('U1',4),'EN_REQ')
        self.assertEqual([net('R10',1),net('R10',2)],['EN_REQ','EN_REQ_R'])
        self.assertEqual([net('J2',1),net('J2',2)],['EN_REQ_R','RAIL_EN'])
        self.assertEqual(net('U5',3),'RAIL_EN')
        self.assertEqual([net('R9',1),net('R9',2)],['RAIL_EN','GND'])
        self.assertEqual([net('J5',i) for i in (1,2,3)],['GND','RAIL_EN','V1V8'])
        self.assertEqual(net('U1',40),'RAIL_ADC')
        self.assertEqual([net('R14',1),net('R14',2)],['V1V8','RAIL_ADC'])
        self.assertEqual([net('C23',1),net('C23',2)],['RAIL_ADC','GND'])
        self.assertEqual([net('R15',1),net('R15',2)],['V1V8','GND'])
        self.assertEqual([net('C24',1),net('C24',2)],['V1V8','GND'])
        self.assertNotIn('GP26',G['ports']);self.assertIn('GP3',G['ports'])
    def test_graph(self):
        self.assertEqual(len(C),len(G['components']))
        with (ROOT/'pins.csv').open() as f: rows=list(csv.DictReader(f))
        self.assertEqual(len(rows),sum(len(c['pins']) for c in C.values()))
        for r in rows:self.assertEqual(r['net'],net(r['ref'],int(r['pin'])) or 'NC')
        for c in C.values():
            self.assertEqual([p['n'] for p in c['pins']],list(range(1,len(c['pins'])+1)))
        for port in G['ports']:
            self.assertTrue(any(c['section']=='root' and any(p['net']==port for p in c['pins']) for c in C.values()))
            self.assertTrue(any(c['section']=='tile' and any(p['net']==port for p in c['pins']) for c in C.values()))
    def test_host_rail_state_machine(self):
        with tempfile.TemporaryDirectory() as d:
            exe=pathlib.Path(d)/'railtest'
            subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-I',str(ROOT/'firmware'),str(ROOT/'firmware/rail.c'),str(ROOT/'tests/rail_test.c'),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)
if __name__=='__main__':unittest.main()
