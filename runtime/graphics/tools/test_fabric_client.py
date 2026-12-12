#!/usr/bin/env python3
"""Real independent-process RG01 integration and intentional negative controls."""
import argparse, json, pathlib, struct, sys, unittest, zlib
from fabric_client import *

WORKER=None
class NativeProtocol(unittest.TestCase):
    def setUp(self):
        self.link=ProcessLink(WORKER);self.client=Client(self.link,timeout=.2)
        self.client.hello();self.client.negotiate()
    def tearDown(self):self.client.close()
    def test_exact_whole_frame_and_awkward_strips(self):
        pal=b''.join(bytes((i,255-i)) for i in range(256))
        for n,strip in [(1,0),(17,0),(769,127),(76800,0)]:
            idx=bytes((i*17+3)&255 for i in range(n));ref=b''.join(pal[2*i:2*i+2] for i in idx)
            result,jobs=expand_frame(self.client,idx,pal,ref,strip)
            self.assertEqual(result,ref);self.assertEqual(jobs,(n+strip-1)//strip if strip else 1)
    def test_lost_reply_replays_exact_mutation_once(self):
        self.client.discard_next_reply=True;handle=self.client.alloc(257)
        self.assertEqual(handle[0],1);self.assertEqual(self.client.retries,1)
        second=self.client.alloc(256);self.assertEqual(second[0],2)
        self.client.free(handle);self.client.free(second)
    def test_immutable_publish_and_stale_generation(self):
        h=self.client.alloc(8);data=b'graphics';self.client.write(h,data)
        self.client.publish(h,len(data),zlib.crc32(data))
        with self.assertRaises(RemoteError):self.client.write(h,b'corrupt!')
        self.assertEqual(self.client.read(h,8),data);self.client.free(h)
        newer=self.client.alloc(8);self.assertNotEqual(newer,h)
        with self.assertRaises(RemoteError):self.client.read(h,8)
        self.client.free(newer)
    def test_corrupt_publish_is_not_success(self):
        h=self.client.alloc(8);self.client.write(h,b'graphics')
        with self.assertRaises(ProtocolError):self.client.publish(h,8,0xdeadbeef)
        self.client.free(h)
    def test_output_verifier_negative_control(self):
        pal=b'\x00\x00'*256;idx=b'\x01'*16
        with self.assertRaises(ProtocolError):expand_frame(self.client,idx,pal,b'\xff'*32)
    def test_worker_loss_leaves_unknown_request(self):
        self.link.process.kill();self.link.process.wait(timeout=2)
        with self.assertRaises((ProtocolError,BrokenPipeError)):self.client.alloc(256)
        self.assertIsNotNone(self.client.pending)
        with self.assertRaises(ProtocolError):self.client.alloc(256)
    def test_wire_fault_negative_controls(self):
        raw=encode(HELLO,1,101,1,0,0,0,b'\0'*4)
        for offset in (0,4,7,8,36,40,1023):
            damaged=bytearray(raw);damaged[offset]^=128
            with self.assertRaises(ProtocolError):decode(bytes(damaged))
        with self.assertRaises(ProtocolError):decode(raw[:-1])
        with self.assertRaises(ProtocolError):encode(HELLO,1,1,1,0,0,0,b'')

def main():
    global WORKER
    p=argparse.ArgumentParser();p.add_argument('--worker',type=pathlib.Path,required=True);p.add_argument('--receipt',type=pathlib.Path)
    args=p.parse_args();WORKER=args.worker.resolve()
    suite=unittest.defaultTestLoader.loadTestsFromTestCase(NativeProtocol)
    result=unittest.TextTestRunner(verbosity=2).run(suite)
    record={'measurement_class':'host-functional','physical_measurements':False,'worker':str(WORKER),
            'worker_sha256':hashlib.sha256(WORKER.read_bytes()).hexdigest(),'tests':result.testsRun,
            'failures':len(result.failures),'errors':len(result.errors),'passed':result.wasSuccessful()}
    if args.receipt:args.receipt.parent.mkdir(parents=True,exist_ok=True);args.receipt.write_text(json.dumps(record,indent=2)+'\n')
    print(json.dumps(record));return 0 if result.wasSuccessful() else 1
if __name__=='__main__':sys.exit(main())
