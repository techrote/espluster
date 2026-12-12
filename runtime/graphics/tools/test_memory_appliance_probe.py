#!/usr/bin/env python3
"""Host-only memory appliance framing/identity/reference/retirement controls."""
import hashlib,json,pathlib,tempfile,unittest,zlib
from fabric_client import ProtocolError,SLOT,encode
from probe_accelerator import ConsoleReader
from probe_memory_appliance import (HexSerialLink,flash_reference,validate_identity,validate_armed,validate_end)
from test_capture_analysis import FakeClock,FakeConnection,SOURCE,TOKEN


class MemoryApplianceProbe(unittest.TestCase):
    def frame(self):return encode(0x8f,101,1,456,1,1,1,b'\0'*4)
    def identity(self,role='esp8266-sram'):
        return {'type':'GFX_MEMORY_ID' if role=='s3-appliance' else 'GFX_ESP8266_ID','source':SOURCE,'token':TOKEN,
                'role':{'esp8266-sram':'sram_bank','esp8266-flash':'immutable_flash','s3-appliance':'appliance'}[role],
                'native_psram':False}
    def armed(self,role='esp8266-sram'):
        record={'type':'GFX_APPLIANCE_ARMED' if role=='s3-appliance' else 'GFX_ESP8266_ARMED',
                'token':TOKEN,'max_block':960,'duration_limit_s':600,'capacity':8192,'role_features':255,
                'write_permitted':True,'transport':'console_hex_espl_v0' if role=='s3-appliance' else 'uart115200_hex_espl_v0'}
        if role=='s3-appliance':record.update(client=1,bank=101,client_epoch=123,bank_epoch=456)
        if role=='esp8266-flash':record.update(write_permitted=False,role_features=178,flash_object_bytes=7799,flash_handle=[1,2])
        if role=='esp8266-flash':record['capacity']=(7799+255)//256*256
        return record
    def test_exact_source_challenge_and_role(self):
        for role in ('esp8266-sram','esp8266-flash','s3-appliance'):
            validate_identity(self.identity(role),role,SOURCE,TOKEN)
            for changes in ({'source':'b'*40},{'token':'0'*16},{'role':'wrong'}):
                with self.assertRaises(ProtocolError):validate_identity(dict(self.identity(role),**changes),role,SOURCE,TOKEN)
        with self.assertRaises(ProtocolError):validate_identity(dict(self.identity(),native_psram=True),'esp8266-sram',SOURCE,TOKEN)
    def test_role_capabilities_override_generic_hello_features(self):
        for role in ('esp8266-sram','esp8266-flash','s3-appliance'):
            record=self.armed(role);self.assertGreater(validate_armed(record,role,TOKEN,1,101,123,456,7799,8192),0)
            for changes in ({'capacity':8193},{'token':'0'*16},{'max_block':1024},{'duration_limit_s':0}):
                with self.assertRaises(ProtocolError):validate_armed(dict(record,**changes),role,TOKEN,1,101,123,456,7799,8192)
        for changes in ({'write_permitted':True},{'role_features':255},{'flash_handle':[1,0]},{'flash_object_bytes':7800}):
            with self.assertRaises(ProtocolError):validate_armed(dict(self.armed('esp8266-flash'),**changes),'esp8266-flash',TOKEN,1,101,123,456,7799,8192)
        with self.assertRaises(ProtocolError):validate_armed(dict(self.armed('s3-appliance'),bank_epoch=457),'s3-appliance',TOKEN,1,101,123,456,7799,8192)
    def test_actual_hex_roundtrip_keeps_unchanged_slot(self):
        clock=FakeClock();wire=b'Y '+self.frame().hex().encode()+b'\n';connection=FakeConnection(clock,[wire],step=.00001)
        reader=ConsoleReader(connection,clock);link=HexSerialLink(connection,reader,1,[],clock)
        link.send(self.frame());self.assertEqual(connection.writes,[b'X '+self.frame().hex().encode()+b'\n'])
        self.assertEqual(link.receive(.5),self.frame());self.assertEqual((link.tx,link.rx),(SLOT,SLOT))
    def test_partial_hex_reply_survives_request_timeout(self):
        clock=FakeClock();wire=b'Y '+self.frame().hex().encode()+b'\n';connection=FakeConnection(clock,[wire[:100]],step=.00001)
        reader=ConsoleReader(connection,clock);link=HexSerialLink(connection,reader,1,[],clock)
        with self.assertRaises(TimeoutError):link.receive(.002)
        self.assertEqual(reader.pending,wire[:100]);connection.chunks.append(wire[100:])
        self.assertEqual(link.receive(.5),self.frame())
    def test_partial_slot_write_and_expired_deadline_are_not_retried(self):
        clock=FakeClock();connection=FakeConnection(clock);connection.partial_write=True
        link=HexSerialLink(connection,ConsoleReader(connection,clock),1,[],clock)
        with self.assertRaises(ProtocolError):link.send(self.frame())
        self.assertEqual(link.tx,0);clock.value=1
        with self.assertRaises(ProtocolError):link.send(self.frame())
        self.assertEqual(len(connection.writes),1)
    def test_malformed_or_crc_corrupt_hex_reply_fails(self):
        bad=bytearray(self.frame());bad[36]^=1
        for wire in (b'Y 00\n',b'Y '+b'g'*2048+b'\n',b'Y '+bytes(bad).hex().encode()+b'\n'):
            clock=FakeClock();connection=FakeConnection(clock,[wire],step=.00001)
            link=HexSerialLink(connection,ConsoleReader(connection,clock),1,[],clock)
            with self.assertRaises(ProtocolError):link.receive(.5)
    def test_complete_end_during_pending_reply_is_retained(self):
        record={'type':'GFX_ESP8266_END','token':TOKEN,'reason':'finite_session_complete'}
        wire=b'GFX_ESP8266_END '+json.dumps({k:v for k,v in record.items() if k!='type'}).encode()+b'\n'
        clock=FakeClock();connection=FakeConnection(clock,[wire],step=.00001);events=[]
        link=HexSerialLink(connection,ConsoleReader(connection,clock),1,events,clock)
        with self.assertRaises(ProtocolError):link.receive(.5)
        self.assertEqual(events,[record]);self.assertEqual(connection.writes,[])
    def test_esp_end_needs_stop_integrity_and_reconciled_counters(self):
        record={'type':'GFX_ESP8266_END','token':TOKEN,'reason':'owner_stop','exchanges':21,'rejected':0,
                'read_bytes':8192,'write_bytes':8192,'telemetry_ok':True}
        validate_end([record],'esp8266-sram',TOKEN,21,8192,8192)
        for changes in ({'reason':'truncated_slot_timeout'},{'reason':'finite_session_complete'},{'telemetry_ok':False},
                        {'exchanges':20},{'read_bytes':8191},{'write_bytes':8191},{'rejected':1},{'token':'0'*16}):
            with self.assertRaises(ProtocolError):validate_end([dict(record,**changes)],'esp8266-sram',TOKEN,21,8192,8192)
        with self.assertRaises(ProtocolError):validate_end([record,record],'esp8266-sram',TOKEN,21,8192,8192)
    def test_flash_end_never_accepts_write_bytes(self):
        record={'type':'GFX_ESP8266_END','token':TOKEN,'reason':'owner_stop','exchanges':20,'rejected':0,
                'read_bytes':7799,'write_bytes':0,'telemetry_ok':True}
        validate_end([record],'esp8266-flash',TOKEN,20,7799,0)
        with self.assertRaises(ProtocolError):validate_end([dict(record,write_bytes=1)],'esp8266-flash',TOKEN,20,7799,0)
    def test_s3_result_and_end_are_both_required(self):
        result={'type':'GFX_APPLIANCE_RESULT','token':TOKEN,'exchanges':21,'rejected':0,'read_bytes':8192,'write_bytes':8192,'replayed':0,'ok':True}
        end={'type':'GFX_APPLIANCE_END','token':TOKEN,'ok':True}
        validate_end([result,end],'s3-appliance',TOKEN,21,8192,8192)
        for records in ([end],[result],[result,dict(end,ok=False)],[dict(result,ok=False),end],[result,end,end]):
            with self.assertRaises(ProtocolError):validate_end(records,'s3-appliance',TOKEN,21,8192,8192)
    def test_flash_payload_catalogue_and_decoded_reference_are_all_verified(self):
        data=b'\xf8\x00'*76800
        entry={'format':'RGB565_BE','codec':'raw','offset':0,'encoded_bytes':len(data),'decoded_bytes':len(data),
               'decoded_crc32':f'{zlib.crc32(data):08x}','reference_rgb565_sha256':hashlib.sha256(data).hexdigest()}
        meta={'schema':'espluster.graphics.flash-assets.v1','width':320,'height':240,'clip_id':'HOST-FIXTURE-ONLY',
              'data_bytes':len(data),'data_sha256':hashlib.sha256(data).hexdigest(),'data_crc32':f'{zlib.crc32(data):08x}',
              'frames':[entry],'palettes':{}}
        with tempfile.TemporaryDirectory() as tmp:
            binary=pathlib.Path(tmp)/'flash.bin';catalogue=pathlib.Path(tmp)/'flash.json';binary.write_bytes(data)
            catalogue.write_text(json.dumps(meta));actual,identity=flash_reference(binary,catalogue)
            self.assertEqual(actual,data);self.assertEqual(identity['frames'],1)
            for target,key,value in (('meta','data_sha256','0'*64),('entry','offset',1),('entry','reference_rgb565_sha256','0'*64)):
                changed=json.loads(json.dumps(meta));(changed if target=='meta' else changed['frames'][0])[key]=value
                catalogue.write_text(json.dumps(changed))
                with self.assertRaises((ProtocolError,ValueError)):flash_reference(binary,catalogue)


if __name__=='__main__':unittest.main(verbosity=2)
