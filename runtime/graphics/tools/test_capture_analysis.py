#!/usr/bin/env python3
"""Finite host-only fixtures. No serial module, device, lease authority or port access."""
import copy,datetime,json,unittest
from capture_serial import check_plan,identity_matches,parse_record,record_failure,validate_terminal,workload_plan
from aggregate_results import analyse,quantiles
from probe_accelerator import (ConsoleReader,SerialLink,await_terminal,exact_write,
                               validate_done,validate_identity,validate_ready)
from fabric_client import ProtocolError,SLOT,encode

SOURCE='a'*40
TOKEN='0123456789abcdef'


def display_records(instrument=True):
    config={'type':'gfx_config','source_sha':SOURCE,'run_id':1,'instrument':instrument,
            'duration_s':1,'fps_target':20,'verify_each_frame':True}
    identity=dict(config,run_id=0,_capture_workload_sent=False)
    origin={'type':'gfx_timing_origin','run_id':1,'epoch_us':1000000,'deadline_semantics':'final_dma_retirement'}
    first={'type':'gfx_frame','source_sha':SOURCE,'run_id':1,'frame_index':0,'content_crc32':'12345678',
           'timestamp_us':1050000,'first_submit_us':1000010,'last_retire_us':1000020,'display_transfer_us':10,
           'preparation_us':2,'decode_us':1,'frame_total_us':13,'transmitted_pixels':76800,'changed_pixels':76800,
           'regions':15,'repeated':False,'deadline_missed':False,'dropped':0}
    same=dict(first,frame_index=1,timestamp_us=1100000,first_submit_us=0,last_retire_us=0,display_transfer_us=0,
              transmitted_pixels=0,changed_pixels=0,regions=0,repeated=True,frame_total_us=3)
    summary={'type':'gfx_summary','source_sha':SOURCE,'run_id':1,'status':'COMPLETE_TRANSFER_ONLY','elapsed_us':1100000,
             'completed_transfers':1,'completed_full_frames':1,'distinct_frames':1,'repeated_frames':1,
             'missed_deadlines':0,'dropped_frames':0,'failed_frames':0,'transmitted_pixels':76800,
             'last_completed_retire_us':1000020,'log_drop_count':0,'timeouts':0,'uart_input_overflow':0}
    return [identity,config,origin]+([first,same] if instrument else [])+[summary]


def receipt_for(records,commands=None,aggregate_only=False):
    commands=commands or ['status','instrument 0' if aggregate_only else 'instrument 1','run']
    identification=next(r for r in records if r['type'] in ('gfx_config','GFX_MEMORY_ID','GFX_ID'))
    terminals=[r for r in records if r['type'] in ('gfx_summary','GFX_MEMORY_END','GFX_BENCH_DONE') and r.get('_capture_workload_sent') is not False]
    result={'schema':'espluster.graphics.serial-capture.v1','measurement_class':'physical-board-capture',
            'complete_capture':True,'source_observed':True,'failures':[],
            'lease_id':'HOST-FIXTURE-NO-DEVICE','lease_sha256':'c'*64,'image_sha256':'b'*64,
            'image_source':SOURCE,'records':len(records),'commands_requested':commands,
            'commands_sent':[{'command':c} for c in commands],'aggregate_only':aggregate_only,
            'identification':copy.deepcopy(identification),'terminal_records':copy.deepcopy(terminals)}
    if commands[-1]=='run':result['display_run_id']=1
    return result


def memory_records():
    return [{'type':'GFX_MEMORY_ID','source':SOURCE,'token':TOKEN},
            {'type':'GFX_MEMORY_SAMPLE','token':TOKEN,'memory':'internal_sram','operation':'memcpy','bytes':4096,
             'offset_alignment':0,'repeat':0,'elapsed_us':24,'checksum':123,'ok':True},
            {'type':'GFX_MEMORY_END','token':TOKEN,'ok':True,'physical_admission':False}]


def kernel_records(repeats=1):
    records=[{'type':'GFX_ID','source':SOURCE,'token':TOKEN},{'type':'GFX_SELFTEST','cases':1024,'exact':True}]
    for op in range(6):
        for candidate in (0,1):
            for n in (1,7,16,64,240,320,1024,4096):
                for repeat in range(repeats):
                    records.append({'type':'GFX_SAMPLE','kind':'kernel','op':op,'candidate':candidate,'pixels':n,
                                    'repeat':repeat,'calls':32,'elapsed_us':17,'exact':True})
    records.append({'type':'GFX_BENCH_DONE','dropped_telemetry':0});return records


class CaptureAnalysis(unittest.TestCase):
    def setUp(self):
        self.now=datetime.datetime(2026,12,12,tzinfo=datetime.timezone.utc)
        self.commands=['status','instrument 1','run']
        self.lease={'schema':'espluster.devrig.lease.v1','owner_authorized':True,'lease_id':'HOST-FIXTURE-NO-DEVICE',
          'confirmed_no_reset_on_open':True,'port':'NOT-A-REAL-PORT','board_alias':'MODEL-NO-HARDWARE',
          'image_source':SOURCE,'image_sha256':'b'*64,'expires_utc':'2026-12-12T01:00:00Z',
          'allowed_commands':self.commands+['instrument 0','export','stop',f'IDENT {TOKEN}',f'BENCH {TOKEN} 3 4096',
                                       f'IDENTG {TOKEN}',f'BENCHG {TOKEN} 1']}
    def plan(self,commands=None,lease=None,aggregate_only=False):
        return check_plan(lease or self.lease,'NOT-A-REAL-PORT','MODEL-NO-HARDWARE',SOURCE,75,
                          self.commands if commands is None else commands,self.now,aggregate_only)
    def test_actual_lease_identity_and_expiry_required(self):
        self.assertTrue(self.plan())
        for changes in ({'owner_authorized':False},{'owner_authorized':'true'},{'image_source':'c'*40},
                        {'expires_utc':'2026-12-11T00:00:00Z'},{'expires_utc':'2026-12-12T00:00:20Z'},
                        {'expires_utc':3},{'confirmed_no_reset_on_open':False},{'confirmed_no_reset_on_open':'true'},
                        {'port':'OTHER'},{'lease_id':''},{'image_sha256':'b'*63}):
            with self.subTest(changes=changes),self.assertRaises(ValueError):self.plan(lease=dict(self.lease,**changes))
    def test_commands_require_exact_admission_and_identity_first(self):
        for commands in ([],['run'],['status','flash'],['status','reset'],['status','scan'],['status','efuse'],
                         ['status','run'],['status','instrument 1','run','export'],['status','instrument 1','run','run'],[' ']):
            with self.subTest(commands=commands),self.assertRaises(ValueError):self.plan(commands)
    def test_aggregate_only_is_explicit_in_both_directions(self):
        self.assertTrue(self.plan(['status','instrument 0','run'],aggregate_only=True))
        for commands,flag in ((['status','instrument 0','run'],False),(self.commands,True),(['status'],True)):
            with self.assertRaises(ValueError):self.plan(commands,aggregate_only=flag)
    def test_benchmark_token_and_bounded_parameters(self):
        self.assertTrue(self.plan([f'IDENT {TOKEN}',f'BENCH {TOKEN} 3 4096']))
        self.assertTrue(self.plan([f'IDENTG {TOKEN}',f'BENCHG {TOKEN} 1']))
        commands=[f'IDENTG {TOKEN}',f'BENCH {TOKEN} 3 4096']
        with self.assertRaises(ValueError):self.plan(commands)
    def test_identity_type_and_challenge_must_match(self):
        self.assertFalse(identity_matches({'type':'GFX_MEMORY_ID','source':SOURCE,'token':TOKEN},f'IDENTG {TOKEN}',SOURCE))
        self.assertTrue(identity_matches({'type':'GFX_ID','source':SOURCE,'token':TOKEN},f'IDENTG {TOKEN}',SOURCE))
        for changes in ({'source':'f'*40},{'token':'0'*16}):
            with self.assertRaises(ValueError):identity_matches(dict(type='GFX_ID',source=SOURCE,token=TOKEN,**{})|changes,f'IDENTG {TOKEN}',SOURCE)
    def test_parser_is_strict_about_structured_evidence(self):
        self.assertEqual(parse_record('GFX_MEMORY_SAMPLE {"elapsed_us":4}')['type'],'GFX_MEMORY_SAMPLE')
        self.assertIsNone(parse_record('ordinary startup output'))
        self.assertIsNone(parse_record('bad {'))
        self.assertEqual(parse_record('GFX_MEMORY_STOP campaign_deadline')['type'],'GFX_MEMORY_STOP')
        for line in ('GFX_SAMPLE {','{"type":"gfx_frame","x":NaN}',
                     '{"type":"gfx_frame","x":1,"x":2}','GFX_SAMPLE {"type":"OTHER"}','{"x":3}'):
            with self.subTest(line=line),self.assertRaises(ValueError):parse_record(line)
    def test_quantiles_keep_slowest_samples(self):
        self.assertEqual(quantiles([1,2,3,4,100])['p99'],100)
        self.assertEqual(quantiles([1,2,3,4,100])['max'],100)
        self.assertIsNone(quantiles([]))
        for v in (float('nan'),float('inf'),-1,True,'1'):
            with self.assertRaises(ValueError):quantiles([1,v])
    def test_zero_region_positions_are_not_completed_transfers(self):
        records=display_records();result=analyse(records)
        self.assertEqual(result['problems'],[]);self.assertEqual(result['admission'],'UNATTESTED')
        run=result['runs'][0]
        self.assertEqual(run['raw_frame_positions'],2);self.assertEqual(run['zero_transfer_positions'],1)
        self.assertEqual(run['display_transfer_us']['samples'],1);self.assertEqual(run['frame_total_us']['samples'],2)
        records[-1]['completed_transfers']=2
        self.assertTrue(analyse(records)['problems'])
    def test_full_partial_and_zero_transfer_populations_remain_separate(self):
        records=display_records();partial=dict(records[3],frame_index=2,content_crc32='abcdef12',timestamp_us=1150000,
            first_submit_us=1150010,last_retire_us=1150020,changed_pixels=400,transmitted_pixels=1200,regions=1,deadline_missed=True)
        records.insert(-1,partial);records[-1].update(completed_transfers=2,distinct_frames=2,missed_deadlines=1,
                                                   transmitted_pixels=78000,last_completed_retire_us=1150020)
        result=analyse(records);self.assertEqual(result['problems'],[])
        self.assertGreater(result['runs'][0]['completed_partial_transfers_per_second'],0)
        self.assertEqual(result['runs'][0]['display_transfer_us']['samples'],2)
    def test_display_missing_raw_samples_cannot_false_pass(self):
        records=display_records();records=records[:3]+records[-1:]
        self.assertIn('instrumented run missing raw frame samples',analyse(records)['problems'])
    def test_explicit_aggregate_only_has_no_invented_latency(self):
        records=display_records(False);receipt=receipt_for(records,aggregate_only=True)
        result=analyse(records,receipt)
        self.assertEqual(result['problems'],[]);self.assertEqual(result['admission'],'CAPTURE_VALID_AGGREGATE_ONLY')
        self.assertIsNone(result['runs'][0]['display_transfer_us']);self.assertIsNone(result['runs'][0]['frame_total_us'])
        receipt['aggregate_only']=False
        self.assertTrue(analyse(records,receipt)['problems'])
    def test_attested_capture_requires_matching_identity_and_terminal(self):
        records=display_records();receipt=receipt_for(records)
        self.assertEqual(analyse(records,receipt)['problems'],[])
        for changes in ({'identification':{}},{'terminal_records':[]},{'records':1},{'complete_capture':False},
                        {'source_observed':False},{'commands_sent':[]},{'display_run_id':2}):
            with self.subTest(changes=changes):self.assertTrue(analyse(records,dict(receipt,**changes))['problems'])
    def test_final_record_loss_and_counter_negative_controls(self):
        records=display_records()
        candidates=[records[:-1],records+[copy.deepcopy(records[-1])],records[:4]+records[3:],
                    records[:3]+list(reversed(records[3:5]))+records[-1:]]
        for change in ({'log_drop_count':1},{'status':'FAULT_HOLD'},{'failed_frames':1},{'elapsed_us':100},
                       {'last_completed_retire_us':1000021},{'transmitted_pixels':76801},{'repeated_frames':0}):
            altered=copy.deepcopy(records);altered[-1].update(change);candidates.append(altered)
        for candidate in candidates:self.assertTrue(analyse(candidate)['problems'])
        self.assertFalse(analyse(records)['physical_display_observation'])
    def test_coverage_crc_and_chronology_negative_controls(self):
        for index,change in ((3,{'content_crc32':'oops'}),(3,{'first_submit_us':999999}),
                             (3,{'changed_pixels':76801}),(3,{'deadline_missed':True}),
                             (3,{'timestamp_us':0}),(4,{'repeated':False}),(4,{'changed_pixels':1}),
                             (4,{'content_crc32':'11223344'}),(4,{'frame_index':3})):
            records=display_records();records[index].update(change)
            with self.subTest(change=change):self.assertTrue(analyse(records)['problems'])
    def test_status_snapshot_cannot_substitute_for_new_workload_final(self):
        records=display_records();records[-1]['_capture_workload_sent']=False
        self.assertTrue(analyse(records)['problems'])
        records=display_records();receipt=receipt_for(records,['status'])
        self.assertTrue(analyse(records,receipt)['problems'])
    def test_memory_corruption_or_missing_terminal_does_not_pass(self):
        records=memory_records();commands=[f'IDENT {TOKEN}',f'BENCH {TOKEN} 3 4096']
        self.assertEqual(analyse(records,receipt_for(records,commands))['problems'],[])
        for bad in ({'type':'GFX_MEMORY_CORRUPTION','mismatches':1},{'type':'GFX_MEMORY_STOP','message':'campaign_deadline'}):
            self.assertTrue(analyse(records+[bad])['problems'])
        for candidate in (records[:-1],records[::2],records+[records[1]],records[:-1]+[dict(records[-1],ok=False)],
                          records[:-1]+[dict(records[-1],token='0'*16)]):self.assertTrue(analyse(candidate)['problems'])
    def test_kernel_full_matrix_and_integrity_required(self):
        records=kernel_records(2);commands=[f'IDENTG {TOKEN}',f'BENCHG {TOKEN} 2']
        self.assertEqual(analyse(records,receipt_for(records,commands))['problems'],[])
        for mutate in ('lost_sample','duplicate','missing_end','missing_counter','bad_exact','missing_selftest'):
            candidate=copy.deepcopy(records)
            if mutate=='lost_sample':candidate.pop(5)
            elif mutate=='duplicate':candidate.insert(5,copy.deepcopy(candidate[5]))
            elif mutate=='missing_end':candidate.pop()
            elif mutate=='missing_counter':candidate[-1].pop('dropped_telemetry')
            elif mutate=='bad_exact':candidate[4]['exact']=False
            else:candidate.pop(1)
            with self.subTest(mutate=mutate):self.assertTrue(analyse(candidate,receipt_for(candidate,commands))['problems'])
    def test_terminal_token_and_presence_are_not_optional(self):
        plan=workload_plan([f'IDENT {TOKEN}',f'BENCH {TOKEN} 3 4096'])
        self.assertTrue(validate_terminal({'type':'GFX_MEMORY_END','token':TOKEN,'ok':True},plan))
        with self.assertRaises(ValueError):validate_terminal({'type':'GFX_MEMORY_END','token':'0'*16,'ok':True},plan)
        plan=workload_plan([f'IDENTG {TOKEN}',f'BENCHG {TOKEN} 1'])
        with self.assertRaises(ValueError):validate_terminal({'type':'GFX_BENCH_DONE'},plan)
    def test_fault_record_variants(self):
        for value in ({'type':'GFX_FAILED'},{'type':'gfx_refused'},{'type':'GFX_MEMORY_CORRUPTION'},
                      {'type':'GFX_SAMPLE','exact':False},{'type':'gfx_frame','log_drop_count':1},
                      {'type':'GFX_MEMORY_STOP'},{'type':'GFX_BINARY_DONE','tx_failed':True}):
            self.assertIsNotNone(record_failure(value))


class FakeClock:
    def __init__(self):self.value=0.
    def __call__(self):return self.value


class FakeConnection:
    def __init__(self,clock,chunks=(),step=.02):self.clock=clock;self.chunks=list(chunks);self.step=step;self.writes=[];self.partial_write=False
    def read(self,n):
        self.clock.value+=self.step
        if not self.chunks:return b''
        value=self.chunks.pop(0)
        if len(value)>n:self.chunks.insert(0,value[n:]);value=value[:n]
        return value
    def write(self,data):self.writes.append(bytes(data));return len(data)-1 if self.partial_write else len(data)
    def close(self):pass


class ProbeRecovery(unittest.TestCase):
    def frame(self):return encode(0x8f,101,1,123,1,1,1,b'\0'*4)
    def done(self,**changes):
        return dict({'type':'GFX_BINARY_DONE','requests':1,'invalid_slots':0,'slot_timeouts':0,
                     'tx_failed':False,'dropped_telemetry':0},**changes)
    def test_partial_reply_survives_timeout(self):
        clock=FakeClock();frame=self.frame();connection=FakeConnection(clock,[frame[:137]])
        link=SerialLink(connection,10,clock)
        with self.assertRaises(TimeoutError):link.receive(.05)
        self.assertEqual(bytes(link.partial),frame[:137]);connection.chunks.append(frame[137:])
        self.assertEqual(link.receive(1),frame);self.assertEqual(link.partial,b'');self.assertEqual(link.rx,SLOT)
    def test_session_deadline_prevents_more_mutations(self):
        clock=FakeClock();connection=FakeConnection(clock);link=SerialLink(connection,.1,clock)
        link.send(self.frame());clock.value=.1
        with self.assertRaises(ProtocolError):link.send(self.frame())
        self.assertEqual(len(connection.writes),1)
        with self.assertRaises(TimeoutError):link.receive(100)
        for bad in (float('nan'),float('inf'),True,0,-1):
            with self.assertRaises(ValueError):link.receive(bad)
    def test_partial_write_is_unknown_and_not_retried(self):
        clock=FakeClock();connection=FakeConnection(clock);connection.partial_write=True
        with self.assertRaises(ProtocolError):exact_write(connection,b'IDENTG token\n')
        link=SerialLink(connection,1,clock)
        with self.assertRaises(ProtocolError):link.send(self.frame())
        self.assertEqual(link.tx,0);self.assertEqual(len(connection.writes),2)
    def test_invalid_binary_slot_is_preserved(self):
        clock=FakeClock();broken=bytearray(self.frame());broken[36]^=1
        link=SerialLink(FakeConnection(clock,[bytes(broken)]),1,clock)
        with self.assertRaises(ProtocolError):link.receive(.5)
        self.assertEqual(bytes(link.partial),bytes(broken))
    def test_terminal_after_partial_binary_recovers_without_transmission(self):
        clock=FakeClock();terminal=self.done();wire=b'\nGFX_BINARY_DONE '+json.dumps({k:v for k,v in terminal.items() if k!='type'}).encode()+b'\n'
        connection=FakeConnection(clock,[wire],step=.001)
        result,details=await_terminal(connection,1,b'ESPL\0\x81\xffPARTIAL',clock)
        validate_done(result,1);self.assertEqual(details['discarded_binary_or_other_bytes'],len(b'ESPL\0\x81\xffPARTIAL')+1)
        self.assertEqual(connection.writes,[])
    def test_ascii_end_detected_while_waiting_for_binary(self):
        clock=FakeClock();wire=b'\nGFX_BINARY_DONE '+json.dumps({k:v for k,v in self.done().items() if k!='type'}).encode()+b'\n'
        connection=FakeConnection(clock,[wire]);link=SerialLink(connection,10,clock)
        with self.assertRaises(ProtocolError):link.receive(1)
        result,_=await_terminal(connection,2,bytes(link.partial),clock)
        validate_done(result,1);self.assertEqual(connection.writes,[])
    def test_missing_or_truncated_terminal_is_finite_and_unproven(self):
        for wire in (b'',b'GFX_BINARY_DONE {"requests":1'):
            clock=FakeClock();connection=FakeConnection(clock,[wire])
            with self.assertRaises(TimeoutError):await_terminal(connection,.1,clock=clock)
            self.assertLessEqual(clock.value,.12);self.assertEqual(connection.writes,[])
    def test_console_partial_line_is_preserved(self):
        clock=FakeClock();connection=FakeConnection(clock,[b'GFX_'],step=.01);reader=ConsoleReader(connection,clock)
        with self.assertRaises(TimeoutError):reader.line_until(.06)
        self.assertEqual(reader.pending,b'GFX_');connection.chunks.append(b'ID {}\n')
        self.assertEqual(reader.line_until(1),'GFX_ID {}')
    def test_identity_ready_capacity_and_terminal_counters_are_strict(self):
        identity={'type':'GFX_ID','source':SOURCE,'token':TOKEN,'chip':'esp32s3','console_baud':115200,'bank_bytes_requested':65536}
        self.assertEqual(validate_identity(identity,SOURCE,TOKEN),65536)
        ready={'type':'GFX_BINARY_READY','slot_bytes':1024,'owner':1,'bank':101,'client_epoch':123,
               'bank_epoch':456,'run_ms':15000,'bank_bytes':65536}
        validate_ready(ready,1,101,123,456,15000,65536)
        for change in ({'slot_bytes':512},{'bank_bytes':32768},{'owner':True},{'bank_epoch':123}):
            with self.assertRaises(ProtocolError):validate_ready(dict(ready,**change),1,101,123,456,15000,65536)
        for change in ({'source':'b'*40},{'token':'0'*16},{'bank_bytes_requested':True},{'console_baud':921600}):
            with self.assertRaises(ProtocolError):validate_identity(dict(identity,**change),SOURCE,TOKEN)
        validate_done(self.done(),1)
        for change in ({'requests':2},{'requests':True},{'invalid_slots':1},{'slot_timeouts':1},{'tx_failed':True},
                       {'tx_failed':0},{'dropped_telemetry':1}):
            with self.assertRaises(ProtocolError):validate_done(self.done(**change),1)
        for key in ('requests','invalid_slots','slot_timeouts','tx_failed','dropped_telemetry'):
            result=self.done();result.pop(key)
            with self.assertRaises(ProtocolError):validate_done(result,1)


if __name__=='__main__':unittest.main(verbosity=2)
