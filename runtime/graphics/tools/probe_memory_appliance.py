#!/usr/bin/env python3
"""Later-authorized, finite ESP8266/S3 memory-appliance probe over ESPL v0.

Requires an actual owner lease, exact image/source, challenge, and durable epochs.
No port discovery, reset, firmware upload, flash write or external-memory pin use.
The ESP8266 flash role is read-only; volatile-bank writes are capped at 8 KiB.
"""
from __future__ import annotations
import argparse,hashlib,json,math,pathlib,re,sys,time,zlib
from capture_serial import check_plan,parse_record,record_failure
from probe_accelerator import ConsoleReader,exact_write
from fabric_client import BLOCK,SLOT,Client,ProtocolError,decode

ROLE_FEATURES_FLASH=178
END_TYPES={'GFX_ESP8266_END','GFX_APPLIANCE_RESULT','GFX_APPLIANCE_END'}


def integer(record,key,minimum=0,maximum=0xffffffff):
    value=record.get(key)
    if isinstance(value,bool) or not isinstance(value,int) or not minimum<=value<=maximum:raise ProtocolError('invalid integer field: '+key)
    return value


def flash_reference(binary,catalogue):
    data=binary.read_bytes();raw=catalogue.read_bytes();meta=json.loads(raw)
    if meta.get('schema')!='espluster.graphics.flash-assets.v1' or not 1<=len(data)<=2*1024*1024:
        raise ValueError('not a bounded generated flash catalogue/payload')
    if (meta.get('data_bytes'),meta.get('data_sha256'),meta.get('data_crc32'))!=(len(data),hashlib.sha256(data).hexdigest(),f'{zlib.crc32(data):08x}'):
        raise ValueError('flash catalogue/payload integrity mismatch')
    if (meta.get('width'),meta.get('height'))!=(320,240) or not isinstance(meta.get('frames'),list) or not 1<=len(meta['frames'])<=300:
        raise ValueError('flash catalogue is not a finite native frame population')
    sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/'codecs'))
    from codec_formats import decode as codec_decode,expand_index8
    for frame in meta['frames']:
        offset=integer(frame,'offset');size=integer(frame,'encoded_bytes',1,len(data));length=integer(frame,'decoded_bytes',1,153600)
        if offset>len(data) or size>len(data)-offset:raise ValueError('encoded flash extent outside payload')
        decoded=codec_decode(frame['codec'],data[offset:offset+size],length)
        if f'{zlib.crc32(decoded):08x}'!=frame.get('decoded_crc32'):raise ValueError('flash decoded integrity mismatch')
        if frame.get('format')=='INDEX8':
            if length!=76800:raise ValueError('non-native indexed extent')
            digest=frame['palette_sha256'];palette=meta['palettes'][digest];po=integer(palette,'offset')
            if palette.get('bytes')!=512 or po>len(data)-512:raise ValueError('invalid flash palette extent')
            palette_data=data[po:po+512]
            if hashlib.sha256(palette_data).hexdigest()!=digest:raise ValueError('flash palette integrity mismatch')
            display=expand_index8(decoded,palette_data)
        elif frame.get('format')=='RGB565_BE' and length==153600:display=decoded
        else:raise ValueError('unsupported flash representation')
        if hashlib.sha256(display).hexdigest()!=frame.get('reference_rgb565_sha256'):raise ValueError('flash reference display identity mismatch')
    return data,{'catalogue_sha256':hashlib.sha256(raw).hexdigest(),'payload_sha256':meta['data_sha256'],
                 'payload_bytes':len(data),'clip_id':meta['clip_id'],'frames':len(meta['frames'])}


def validate_identity(record,role,source,token):
    expected='GFX_MEMORY_ID' if role=='s3-appliance' else 'GFX_ESP8266_ID'
    if record.get('type')!=expected or record.get('source')!=source or record.get('token')!=token:raise ProtocolError('memory appliance source/challenge mismatch')
    wanted={'s3-appliance':'appliance','esp8266-sram':'sram_bank','esp8266-flash':'immutable_flash'}[role]
    if record.get('role')!=wanted:raise ProtocolError('wrong appliance role')
    if role.startswith('esp8266') and record.get('native_psram') is not False:raise ProtocolError('ESP8266 identity must explicitly deny native PSRAM')


def validate_armed(record,role,token,owner,bank,client_epoch,bank_epoch,payload_bytes,bank_bytes):
    expected='GFX_APPLIANCE_ARMED' if role=='s3-appliance' else 'GFX_ESP8266_ARMED'
    if record.get('type')!=expected or record.get('token')!=token:raise ProtocolError('wrong armed record/challenge')
    if integer(record,'max_block')!=BLOCK or integer(record,'duration_limit_s')!=600:raise ProtocolError('incompatible block/session limits')
    capacity=integer(record,'capacity',256,8388608)
    if capacity%256:raise ProtocolError('unaligned capacity')
    if role=='s3-appliance':
        if tuple(integer(record,k) for k in ('client','bank','client_epoch','bank_epoch'))!=(owner,bank,client_epoch,bank_epoch):raise ProtocolError('armed endpoint/epoch mismatch')
        if capacity!=bank_bytes or record.get('role_features')!=255 or record.get('transport')!='console_hex_espl_v0':raise ProtocolError('incompatible volatile S3 role')
    elif role=='esp8266-sram':
        if capacity!=8192 or record.get('write_permitted') is not True or record.get('role_features')!=255:raise ProtocolError('incompatible volatile ESP8266 role')
    else:
        if record.get('write_permitted') is not False or record.get('role_features')!=ROLE_FEATURES_FLASH:raise ProtocolError('immutable flash capabilities missing')
        if record.get('flash_object_bytes')!=payload_bytes or capacity!=(payload_bytes+255)//256*256:raise ProtocolError('immutable flash extent mismatch')
        handle=record.get('flash_handle')
        if not isinstance(handle,list) or len(handle)!=2 or any(type(x) is not int for x in handle) or not 1<=handle[0]<=32 or not 1<=handle[1]<=0xffffffff:raise ProtocolError('invalid immutable flash handle')
    if role.startswith('esp8266') and record.get('transport')!='uart115200_hex_espl_v0':raise ProtocolError('unsupported ESP8266 transport')
    return capacity


class HexSerialLink:
    """Unchanged 1024-byte ESPL frames in the existing X/Y hex envelope."""
    def __init__(self,connection,reader,deadline,events,clock=time.monotonic,tx_sink=None):
        self.connection=connection;self.reader=reader;self.deadline=deadline;self.clock=clock;self.events=events
        self.tx=0;self.rx=0;self.tx_sink=tx_sink
    def send(self,data):
        if len(data)!=SLOT or self.clock()>=self.deadline:raise ProtocolError('invalid slot or finite probe deadline expired')
        wire=b'X '+data.hex().encode('ascii')+b'\n';written=self.connection.write(wire)
        if isinstance(written,int) and written>0 and self.tx_sink:self.tx_sink(wire[:written])
        if written!=len(wire):raise ProtocolError('partial hex slot; outcome unknown')
        self.tx+=SLOT
    def receive(self,timeout):
        if isinstance(timeout,bool) or not isinstance(timeout,(int,float)) or not math.isfinite(timeout) or timeout<=0:raise ValueError('invalid receive deadline')
        deadline=min(self.clock()+timeout,self.deadline)
        while self.clock()<deadline:
            line=self.reader.line_until(deadline)
            if line.startswith('Y '):
                if len(line)!=2+SLOT*2 or not re.fullmatch('[0-9a-f]{2048}',line[2:]):raise ProtocolError('malformed reply envelope')
                value=bytes.fromhex(line[2:]);decode(value);self.rx+=SLOT;return value
            record=parse_record(line)
            if record:
                self.events.append(record)
                if record.get('type') in END_TYPES or record_failure(record):raise ProtocolError('appliance ended/refused while request outcome was pending')
        raise TimeoutError('finite hex reply deadline; partial line retained')
    def close(self):self.connection.close()


def validate_end(records,role,token,exchanges,expected_read,expected_write):
    end_type='GFX_APPLIANCE_END' if role=='s3-appliance' else 'GFX_ESP8266_END'
    ends=[r for r in records if r.get('type')==end_type]
    if len(ends)!=1 or ends[0].get('token')!=token:raise ProtocolError('exactly one matching complete END is required')
    end=ends[0]
    if role=='s3-appliance':
        results=[r for r in records if r.get('type')=='GFX_APPLIANCE_RESULT']
        if len(results)!=1 or results[0].get('token')!=token or results[0].get('ok') is not True or end.get('ok') is not True:raise ProtocolError('S3 result/end is absent or failed')
        final=results[0];integer(final,'replayed')
    else:
        final=end
        if end.get('reason')!='owner_stop' or end.get('telemetry_ok') is not True:raise ProtocolError('ESP8266 session did not end with a clean explicit STOP')
    if tuple(integer(final,k) for k in ('exchanges','rejected','read_bytes','write_bytes'))!=(exchanges,0,expected_read,expected_write):
        raise ProtocolError('terminal operation/byte counters do not reconcile')
    return end


def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('port','board-alias','source','token'):p.add_argument('--'+name,required=True)
    p.add_argument('--role',choices=['esp8266-sram','esp8266-flash','s3-appliance'],required=True)
    p.add_argument('--lease',type=pathlib.Path,required=True);p.add_argument('--client-epoch',type=int,required=True);p.add_argument('--bank-epoch',type=int,required=True)
    p.add_argument('--owner',type=int,default=1);p.add_argument('--bank',type=int,default=101)
    p.add_argument('--bytes',type=int,default=8192);p.add_argument('--seconds',type=int,default=300)
    p.add_argument('--flash-bin',type=pathlib.Path);p.add_argument('--flash-catalogue',type=pathlib.Path)
    p.add_argument('--output',type=pathlib.Path,required=True);p.add_argument('--validate-only',action='store_true');a=p.parse_args()
    if not re.fullmatch('[0-9a-f]{16}',a.token):p.error('token must be 16 lower-case hex digits')
    if not(1<=a.owner<=65535 and 1<=a.bank<=65535 and a.owner!=a.bank and 1<=a.client_epoch<2**32 and 1<=a.bank_epoch<2**32):p.error('invalid identities/epochs')
    if not 10<=a.seconds<=580 or not 1<=a.bytes<=8192:p.error('finite 10..580-second campaign and 1..8192 volatile bytes required')
    reference_identity=None
    if a.role=='esp8266-flash':
        if not a.flash_bin or not a.flash_catalogue:p.error('flash mode requires its actual generated payload and catalogue')
        expected,reference_identity=flash_reference(a.flash_bin,a.flash_catalogue)
    else:
        if a.flash_bin or a.flash_catalogue:p.error('flash assets apply only to the immutable flash role')
        expected=bytes(((i*73)^(i//13)^0xa5)&255 for i in range(a.bytes))
    raw_lease=a.lease.read_bytes();lease=json.loads(raw_lease)
    ident=f'IDENT {a.token}';arm=f'ARMM {a.token} {a.owner} {a.bank} {a.client_epoch} {a.bank_epoch}'
    if a.role=='s3-appliance':arm+=' 8192'
    check_plan(lease,a.port,a.board_alias,a.source,a.seconds+20,[ident])
    if arm not in lease['allowed_commands'] or 'STOP' not in lease['allowed_commands']:p.error('exact ARMM and STOP commands must be admitted by the actual lease')
    if (lease.get('client_epoch'),lease.get('bank_epoch'))!=(a.client_epoch,a.bank_epoch):p.error('epochs must come from the external durable lease authority')
    if a.validate_only:print(json.dumps({'plan_valid':True,'hardware_opened':False,'role':a.role,'commands':[ident,arm,'STOP'],'bytes':len(expected),'reference':reference_identity}));return
    import serial
    a.output.mkdir(parents=True,exist_ok=False)
    receipt={'schema':'espluster.graphics.memory-appliance-probe.v1','measurement_class':'physical-board-probe',
        'source_commit':a.source,'image_sha256':lease['image_sha256'],'lease_id':lease['lease_id'],'lease_sha256':hashlib.sha256(raw_lease).hexdigest(),
        'board_alias':a.board_alias,'role':a.role,'client_epoch':a.client_epoch,'bank_epoch':a.bank_epoch,
        'owner':a.owner,'bank':a.bank,'token':a.token,'reference':reference_identity,'reference_sha256':hashlib.sha256(expected).hexdigest(),
        'bytes':len(expected),'passed':False,'physical_admission':False,'optical_verified':False,
        'remote_session_retired':False,'lease_release_requires_owner_procedure':True,'console':[]}
    connection=None;reader=None;link=None;client=None;arm_attempted=False;verified=False;events=[];began=time.monotonic()
    rx_path=a.output/'uart-rx.bin';tx_path=a.output/'uart-hex-tx.bin'
    with rx_path.open('xb') as rx,tx_path.open('xb') as tx:
        try:
            connection=serial.Serial(port=None,baudrate=115200,timeout=.02,write_timeout=.5,rtscts=False,dsrdtr=False)
            connection.dtr=False;connection.rts=False;connection.port=a.port;connection.open();reader=ConsoleReader(connection,rx_sink=rx.write)
            exact_write(connection,(ident+'\n').encode('ascii'));deadline=time.monotonic()+5;identified=False;corpus=None
            while time.monotonic()<deadline:
                line=reader.line_until(deadline);receipt['console'].append(line);record=parse_record(line)
                if not record:continue
                if record.get('type') in ('GFX_MEMORY_ID','GFX_ESP8266_ID'):
                    validate_identity(record,a.role,a.source,a.token);receipt['identification']=record;identified=True
                    if lease.get('firmware_profile') is not None and record.get('profile')!=lease['firmware_profile']:raise ProtocolError('profile differs from lease')
                elif record.get('type')=='GFX_ESP8266_CORPUS':corpus=record
                elif record_failure(record):raise ProtocolError(record_failure(record))
                if identified and (a.role!='esp8266-flash' or corpus is not None):break
            if not identified:raise ProtocolError('missing memory appliance identity')
            if a.role=='esp8266-flash':
                if not corpus or (corpus.get('label'),corpus.get('sha256'),corpus.get('bytes'))!=('generated-native-authentic-sequence',hashlib.sha256(expected).hexdigest(),len(expected)):raise ProtocolError('running flash corpus differs from supplied reference')
                receipt['corpus']=corpus
            arm_attempted=True;exact_write(connection,(arm+'\n').encode('ascii'));deadline=time.monotonic()+5;armed=None
            while time.monotonic()<deadline:
                line=reader.line_until(deadline);receipt['console'].append(line);record=parse_record(line)
                if not record:continue
                events.append(record)
                if record.get('type') in ('GFX_APPLIANCE_ARMED','GFX_ESP8266_ARMED'):
                    capacity=validate_armed(record,a.role,a.token,a.owner,a.bank,a.client_epoch,a.bank_epoch,len(expected),8192);armed=record;break
                if record_failure(record) or record.get('type') in END_TYPES:raise ProtocolError('appliance admission refused or ended')
            if not armed:raise ProtocolError('missing appliance admission')
            receipt['armed']=armed;link=HexSerialLink(connection,reader,time.monotonic()+a.seconds,events,tx_sink=tx.write)
            client=Client(link,a.owner,a.bank,a.client_epoch,a.bank_epoch,timeout=3)
            if client.hello()!=capacity:raise ProtocolError('HELLO disagrees with explicit role capacity')
            started=time.perf_counter_ns()
            if a.role=='esp8266-flash':
                # No ALLOC, WRITE, FILL, COPY, FREE or RG01 call in this branch.
                data=client.read(tuple(armed['flash_handle']),len(expected))
            else:
                handle=client.alloc(len(expected));client.write(handle,expected);data=client.read(handle,len(expected))
                if data!=expected:raise ProtocolError('volatile bank bytes differ from deterministic reference')
                client.free(handle)  # Only after every request and read is acknowledged.
            if data!=expected:raise ProtocolError('immutable flash bytes differ from supplied reference')
            receipt['verified_transfer_ns']=time.perf_counter_ns()-started;receipt['result_sha256']=hashlib.sha256(data).hexdigest();verified=True
        except BaseException as error:receipt['error']=type(error).__name__+': '+str(error)
        finally:
            if client:receipt.update(calls=client.calls,retries=client.retries,wire_tx_bytes=client.wire_tx_bytes,wire_rx_bytes=client.wire_rx_bytes,request_outcome_pending=client.pending is not None)
            if arm_attempted and connection is not None and reader is not None:
                # Newline fences a possibly partial input slot; the resulting
                # refusal remains adverse evidence. STOP is explicitly leased.
                try:
                    exact_write(connection,b'\nSTOP\n');receipt['stop_sent']=True;deadline=time.monotonic()+10
                    end_type='GFX_APPLIANCE_END' if a.role=='s3-appliance' else 'GFX_ESP8266_END'
                    while not any(r.get('type')==end_type for r in events) and time.monotonic()<deadline:
                        line=reader.line_until(deadline);receipt['console'].append(line)
                        if line.startswith('Y '):continue # Retain late reply in raw transcript; never reinterpret it as a new result.
                        record=parse_record(line)
                        if record:events.append(record)
                    matching=[r for r in events if r.get('type')==end_type and r.get('token')==a.token]
                    receipt['remote_session_retired']=len(matching)==1 and ((type(matching[0].get('ok')) is bool) if a.role=='s3-appliance' else type(matching[0].get('telemetry_ok')) is bool)
                    validate_end(events,a.role,a.token,link.tx//SLOT if link else 0,len(expected),0 if a.role=='esp8266-flash' else len(expected))
                    receipt['terminal']=matching[0]
                except BaseException as error:receipt['retirement_error']=type(error).__name__+': '+str(error)
            if connection is not None:
                try:connection.close()
                except Exception as error:receipt['close_error']=str(error)
    receipt['events']=events;receipt['host_elapsed_seconds']=time.monotonic()-began
    receipt['raw_rx_sha256']=hashlib.sha256(rx_path.read_bytes()).hexdigest();receipt['raw_tx_sha256']=hashlib.sha256(tx_path.read_bytes()).hexdigest()
    receipt['passed']=verified and receipt['remote_session_retired'] and receipt.get('stop_sent') is True and not any(k in receipt for k in ('error','retirement_error','close_error'))
    (a.output/'memory-probe-receipt.json').write_text(json.dumps(receipt,indent=2)+'\n');print(json.dumps(receipt,indent=2))
    raise SystemExit(0 if receipt['passed'] else 2)
if __name__=='__main__':main()
