#!/usr/bin/env python3
"""Finite explicit DevRig capture; no discovery, flashing, reset or lease creation.

--validate-only validates an owner-supplied plan without importing pyserial.
One workload is admitted per capture. Display runs require explicit instrument1
unless --aggregate-only and an explicit instrument0 command are both selected.
"""
from __future__ import annotations
import argparse,datetime,hashlib,json,math,pathlib,re,time

VERBS={'help','clips','clip','fps','duration','strip','buffers','transfer','update','address','storage','clock',
       'instrument','verify','check','run','stop','status','export','clear','IDENT','BENCH','STOP','IDENTG','BENCHG'}
IDENTITY_TYPES={'gfx_config','GFX_MEMORY_ID','GFX_ID','GFX_ESP8266_ID'}
WORKLOADS={'run':'gfx_summary','BENCH':'GFX_MEMORY_END','BENCHG':'GFX_BENCH_DONE'}

def _json_pairs(pairs):
    result={}
    for key,value in pairs:
        if key in result:raise ValueError('duplicate JSON key: '+key)
        result[key]=value
    return result

def parse_record(line):
    """Parse known console framing. Malformed structured telemetry is an error."""
    line=line.strip()
    if not line:return None
    where=line.find('{');prefix=line.split(' ',1)[0]
    if where<0:
        return {'type':prefix,'message':line} if prefix.startswith(('GFX_','gfx_')) else None
    structured=line.startswith('{') or line[:where].strip().startswith(('GFX_','gfx_'))
    if not structured:return None
    try:
        value=json.loads(line[where:],object_pairs_hook=_json_pairs,
                         parse_constant=lambda value:(_ for _ in ()).throw(ValueError('nonfinite JSON constant')))
    except (ValueError,UnicodeError) as error:raise ValueError('malformed structured telemetry') from error
    if not isinstance(value,dict):raise ValueError('telemetry must be an object')
    prefix=line[:where].strip()
    if prefix:
        if 'type' in value and value['type']!=prefix:raise ValueError('contradictory telemetry type')
        value['type']=prefix
    if not isinstance(value.get('type'),str) or not value['type']:raise ValueError('missing telemetry type')
    return value

def record_failure(record):
    kind=record.get('type','').upper()
    if any(word in kind for word in ('FAULT','FAILED','FAILURE','INCONCLUSIVE','QUARANTINE','REFUSED','CORRUPTION')):
        return 'device fault/refusal record: '+record['type']
    if kind=='GFX_MEMORY_STOP':return 'memory campaign stopped before completion'
    if record.get('status') in ('FAIL','FAULT_HOLD','LOG_LOSS_INVALID'):return 'device status failure'
    if any(record.get(key) is False for key in ('ok','exact','accepted')):return 'device integrity, exactness or admission failure'
    if any(record.get(key,0) for key in ('log_drop_count','dropped_telemetry','timeouts','uart_input_overflow','slot_timeouts','invalid_slots','tx_failed')):
        return 'telemetry loss, timeout or input overflow'
    return None

def workload_plan(commands):
    if not isinstance(commands,list) or any(not isinstance(c,str) or not c.split() for c in commands):raise ValueError('malformed command list')
    chosen=[(i,c) for i,c in enumerate(commands) if c.split()[0] in WORKLOADS]
    if len(chosen)>1:raise ValueError('use one finite workload per capture')
    if not chosen:return None
    index,command=chosen[0];parts=command.split()
    return {'command':command,'command_index':index,'verb':parts[0],
            'terminal_type':WORKLOADS[parts[0]],'token':parts[1] if parts[0]!='run' else None}

def identity_matches(record,command,source):
    verb=command.split()[0];expected={'status':'gfx_config','IDENT':'GFX_MEMORY_ID','IDENTG':'GFX_ID'}[verb]
    if record.get('type')!=expected:return False
    if record.get('source_sha',record.get('source'))!=source:raise ValueError('running source differs from admitted image')
    if verb!='status' and record.get('token')!=command.split()[1]:raise ValueError('identity token mismatch')
    return True

def check_plan(lease,port,board,source,seconds,commands,now=None,aggregate_only=False):
    now=now or datetime.datetime.now(datetime.timezone.utc)
    if not isinstance(lease,dict) or lease.get('schema')!='espluster.devrig.lease.v1' or lease.get('owner_authorized') is not True:
        raise ValueError('an actual owner-authorized DevRig lease is required')
    if not isinstance(lease.get('lease_id'),str) or not lease['lease_id'].strip() or lease.get('confirmed_no_reset_on_open') is not True:
        raise ValueError('lease and independently checked non-resetting connector behavior are required')
    if (lease.get('port'),lease.get('board_alias'),lease.get('image_source'))!=(port,board,source):raise ValueError('port/board/source do not match lease')
    if not isinstance(source,str) or not re.fullmatch('[0-9a-f]{40}',source) or not isinstance(lease.get('image_sha256'),str) or not re.fullmatch('[0-9a-f]{64}',lease['image_sha256']):
        raise ValueError('exact source and image identities required')
    if isinstance(seconds,bool) or not isinstance(seconds,(int,float)) or not math.isfinite(seconds) or not 1<=seconds<=3600:
        raise ValueError('finite capture duration must be1..3600 seconds')
    try:expiry=datetime.datetime.fromisoformat(lease['expires_utc'].replace('Z','+00:00'))
    except (KeyError,TypeError,ValueError,AttributeError) as error:raise ValueError('invalid lease expiry') from error
    if expiry.tzinfo is None or expiry<now+datetime.timedelta(seconds=seconds+5):raise ValueError('lease does not cover the complete finite capture')
    if not isinstance(commands,list) or not commands or len(commands)>128:raise ValueError('an identity-first finite command plan is required')
    admitted=lease.get('allowed_commands')
    if not isinstance(admitted,list) or any(not isinstance(c,str) for c in admitted):raise ValueError('lease must enumerate exact allowed commands')
    for command in commands:
        if not isinstance(command,str) or not command.strip() or len(command)>256 or any(ord(x)<32 or ord(x)>126 for x in command):raise ValueError('invalid console command')
        if command.split()[0] not in VERBS or command not in admitted:raise ValueError('command not admitted by both application and lease: '+command)
    first=commands[0]
    if first!='status' and not re.fullmatch(r'IDENTG? [0-9a-f]{16}',first):raise ValueError('first command must request source identity before any workload')
    if any(c.split()[0] in ('IDENT','IDENTG') for c in commands[1:]):raise ValueError('identity/token must remain fixed during a capture')
    plan=workload_plan(commands)
    if plan:
        command=plan['command'];index=plan['command_index']
        if plan['verb']=='run':
            if first!='status':raise ValueError('display run requires display identity')
            mode='instrument 0' if aggregate_only else 'instrument 1'
            settings=[c for c in commands[:index] if c.startswith('instrument ')]
            if not settings or settings[-1]!=mode:raise ValueError('display capture requires explicit '+mode)
            # Firmware status/export prints a summary while still running; it is
            # not an independent final record. Do not manufacture that ambiguity.
            if any(c.split()[0] in ('status','export') for c in commands[index+1:]):raise ValueError('status/export after run cannot establish final retirement')
        else:
            if aggregate_only:raise ValueError('aggregate-only applies only to display runs')
            token=plan['token'];parts=command.split()
            if first!=('IDENT ' if plan['verb']=='BENCH' else 'IDENTG ')+token:raise ValueError('workload identity/token mismatch')
            try:values=[int(x) for x in parts[2:]]
            except ValueError as error:raise ValueError('invalid benchmark parameters') from error
            if plan['verb']=='BENCH' and not(len(values)==2 and 1<=values[0]<=5 and 4096<=values[1]<=4194304):raise ValueError('invalid bounded memory parameters')
            if plan['verb']=='BENCHG' and not(len(values)==1 and 1<=values[0]<=100):raise ValueError('invalid bounded kernel parameters')
    elif aggregate_only:raise ValueError('aggregate-only requires an explicit display run')
    return True

def validate_terminal(record,plan,display_run=None):
    if record.get('type')!=plan['terminal_type']:return False
    if plan['verb']=='run':return display_run is not None and record.get('run_id')==display_run
    if plan['verb']=='BENCH':
        if record.get('token')!=plan['token'] or record.get('ok') is not True:raise ValueError('memory terminal token/status mismatch')
    elif type(record.get('dropped_telemetry')) is not int or record['dropped_telemetry']!=0:raise ValueError('kernel terminal lacks a clean telemetry counter')
    return True

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--port',required=True);p.add_argument('--baud',type=int,choices=[115200,921600],required=True)
    p.add_argument('--board-alias',required=True);p.add_argument('--source',required=True);p.add_argument('--lease',type=pathlib.Path,required=True)
    p.add_argument('--seconds',type=int,default=75);p.add_argument('--commands',type=pathlib.Path,required=True);p.add_argument('--output',type=pathlib.Path,required=True)
    p.add_argument('--validate-only',action='store_true');p.add_argument('--aggregate-only',action='store_true')
    p.add_argument('--maximum-bytes',type=int,default=64*1024*1024);a=p.parse_args()
    lease_bytes=a.lease.read_bytes();lease=json.loads(lease_bytes)
    commands=[s.strip() for s in a.commands.read_text().splitlines() if s.strip() and not s.lstrip().startswith('#')]
    check_plan(lease,a.port,a.board_alias,a.source,a.seconds,commands,aggregate_only=a.aggregate_only);plan=workload_plan(commands)
    if not 1024<=a.maximum_bytes<=1024*1024*1024:p.error('maximum-bytes must be1KiB..1GiB')
    if a.validate_only:print(json.dumps({'plan_valid':True,'hardware_opened':False,'commands':commands,'aggregate_only':a.aggregate_only}));return
    import serial
    a.output.mkdir(parents=True,exist_ok=False);raw_path=a.output/'serial-raw.bin';decoded_path=a.output/'records.jsonl'
    receipt={'schema':'espluster.graphics.serial-capture.v1','measurement_class':'physical-board-capture',
        'owner_attested_board_alias':a.board_alias,'lease_id':lease['lease_id'],'lease_sha256':hashlib.sha256(lease_bytes).hexdigest(),
        'image_source':a.source,'image_sha256':lease['image_sha256'],'baud_requested':a.baud,'duration_requested_seconds':a.seconds,
        'dtr_requested':False,'rts_requested':False,'no_port_enumeration':True,'commands_requested':commands,'commands_sent':[],
        'aggregate_only':a.aggregate_only,'workload':plan,'source_observed':False,'complete_capture':False,
        'terminal_records':[],'failures':[],'records':0,'bytes':0}
    started=time.monotonic();started_ns=time.monotonic_ns();deadline=started+a.seconds;next_command=started
    command_index=0;pending=bytearray();identity_deadline=None;baseline_run=None;display_run=None;connection=None;workload_sent=False;abort_commands=False
    try:
        connection=serial.Serial(port=None,baudrate=a.baud,timeout=.05,write_timeout=.25,rtscts=False,dsrdtr=False)
        connection.dtr=False;connection.rts=False;connection.port=a.port;connection.open()
        with raw_path.open('xb') as raw,decoded_path.open('x',encoding='utf-8',newline='\n') as decoded:
            while time.monotonic()<deadline:
                current=time.monotonic()
                if identity_deadline and not receipt['source_observed'] and current>=identity_deadline:raise RuntimeError('source identity not observed before workload admission')
                if not abort_commands and command_index<len(commands) and current>=next_command and (command_index==0 or receipt['source_observed']):
                    command=commands[command_index];wire=(command+'\n').encode('ascii')
                    if connection.write(wire)!=len(wire):raise RuntimeError('partial command write; outcome unknown, no retry')
                    receipt['commands_sent'].append({'command':command,'host_elapsed_ns':time.monotonic_ns()-started_ns})
                    if plan and command_index==plan['command_index']:workload_sent=True
                    command_index+=1;next_command=current+.25
                    if command_index==1:identity_deadline=current+5
                remaining=a.maximum_bytes-receipt['bytes']
                if remaining<=0:raise RuntimeError('capture byte limit reached')
                block=connection.read(min(8192,remaining,max(1,connection.in_waiting)))
                if not block:continue
                raw.write(block);receipt['bytes']+=len(block);pending.extend(block)
                while b'\n' in pending:
                    line,_,rest=pending.partition(b'\n');pending=bytearray(rest)
                    if len(line)>16384:raise RuntimeError('oversized serial record')
                    record=parse_record(line.decode('utf-8',errors='strict'))
                    if record is None:continue
                    source=record.get('source_sha',record.get('source'))
                    if source is not None and source!=a.source:raise RuntimeError('running source differs from admitted image')
                    if command_index and not receipt['source_observed'] and identity_matches(record,commands[0],a.source):
                        receipt['source_observed']=True;receipt['identification']=record.copy();baseline_run=record.get('run_id')
                    failure=record_failure(record)
                    if failure:receipt['failures'].append(failure);abort_commands=True
                    if plan and workload_sent:
                        if plan['verb']=='run' and record.get('type')=='gfx_config' and record.get('run_id')!=baseline_run:
                            if display_run is not None and record['run_id']!=display_run:raise RuntimeError('unexpected additional display run')
                            if record.get('instrument') is not (not a.aggregate_only):raise RuntimeError('display instrumentation differs from admitted capture mode')
                            display_run=record['run_id'];receipt['display_run_id']=display_run
                        if validate_terminal(record,plan,display_run):receipt['terminal_records'].append(record.copy())
                    record['_capture_elapsed_ns']=time.monotonic_ns()-started_ns
                    record['_capture_workload_sent']=workload_sent
                    decoded.write(json.dumps(record,sort_keys=True)+'\n');receipt['records']+=1
                if len(pending)>16384:raise RuntimeError('unterminated oversized serial record')
            if pending.strip():receipt['failures'].append('trailing incomplete raw record')
            if command_index!=len(commands):receipt['failures'].append('not all admitted commands sent')
            if not receipt['source_observed']:receipt['failures'].append('source identity was not independently echoed')
            if plan and len(receipt['terminal_records'])!=1:receipt['failures'].append('exactly one matching final workload record is required')
            receipt['complete_capture']=not receipt['failures']
    except BaseException as error:receipt['failures'].append(type(error).__name__+': '+str(error))
    finally:
        if connection is not None:
            try:connection.close()
            except Exception as error:receipt['failures'].append('close: '+str(error));receipt['complete_capture']=False
        receipt['host_elapsed_seconds']=time.monotonic()-started
        for name,path in [('raw',raw_path),('records_file',decoded_path)]:
            if path.exists():receipt[name+'_sha256']=hashlib.sha256(path.read_bytes()).hexdigest()
        (a.output/'capture-receipt.json').write_text(json.dumps(receipt,indent=2)+'\n')
    print(json.dumps(receipt,indent=2));raise SystemExit(0 if receipt['complete_capture'] else 2)
if __name__=='__main__':main()
