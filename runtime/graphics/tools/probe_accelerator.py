#!/usr/bin/env python3
"""Finite later-authorized S3 UART RG01 probe; no scan, flash, reset or lease creation.

A timeout never establishes remote retirement. After any attempted ARMG command
this client stops binary submissions on failure and listens, within the admitted
finite interval, for the actual firmware's GFX_BINARY_DONE record.
"""
from __future__ import annotations
import argparse,hashlib,json,math,pathlib,re,time
from capture_serial import check_plan,parse_record,record_failure
from fabric_client import Client,ProtocolError,SLOT,decode,expand_frame

IDENT_TIMEOUT=5.0
ADMISSION_TIMEOUT=5.0
RETIRE_MARGIN=5.0


def exact_write(connection,data):
    written=connection.write(data)
    if written!=len(data):raise ProtocolError('partial serial write; outcome unknown, no new request permitted')


def positive_integer(record,key,maximum=0xffffffff):
    value=record.get(key)
    if isinstance(value,bool) or not isinstance(value,int) or not 0<value<=maximum:
        raise ProtocolError('missing/invalid positive integer: '+key)
    return value


def validate_identity(record,source,token):
    if record.get('type')!='GFX_ID' or record.get('source')!=source or record.get('token')!=token:
        raise ProtocolError('running identity differs from admitted source/token')
    if record.get('chip')!='esp32s3' or record.get('console_baud')!=115200:
        raise ProtocolError('incompatible accelerator identity/console')
    capacity=positive_integer(record,'bank_bytes_requested',8388608)
    if capacity%256:raise ProtocolError('unaligned advertised bank capacity')
    return capacity


def validate_ready(record,owner,bank,client_epoch,bank_epoch,run_ms,capacity):
    if record.get('type')!='GFX_BINARY_READY':raise ProtocolError('missing binary admission')
    keys=('slot_bytes','owner','bank','client_epoch','bank_epoch','run_ms','bank_bytes')
    expected=(SLOT,owner,bank,client_epoch,bank_epoch,run_ms,capacity)
    if any(isinstance(record.get(k),bool) or not isinstance(record.get(k),int) for k in keys):
        raise ProtocolError('invalid binary admission field types')
    if tuple(record.get(k) for k in keys)!=expected:raise ProtocolError('armed identity, framing or capacity mismatch')


def validate_done(record,expected_requests=None):
    if record.get('type')!='GFX_BINARY_DONE':raise ProtocolError('missing finite session retirement')
    for key in ('requests','invalid_slots','slot_timeouts','dropped_telemetry'):
        value=record.get(key)
        if isinstance(value,bool) or not isinstance(value,int) or value<0:raise ProtocolError('missing/invalid terminal counter: '+key)
    if not isinstance(record.get('tx_failed'),bool):raise ProtocolError('missing/invalid terminal TX status')
    if any(record[k] for k in ('invalid_slots','slot_timeouts','tx_failed','dropped_telemetry')):
        raise ProtocolError('firmware session ended with faults')
    if expected_requests is not None and record['requests']!=expected_requests:
        raise ProtocolError('terminal request count differs from complete transmitted slots')


class SerialLink:
    """Preserve partial replies across per-request timeouts; bound the whole session.

    Invalid framing is retained for read-only terminal recovery. A full slot is
    released only after the existing ESPL decoder validates its frame integrity.
    """
    def __init__(self,connection,session_deadline,clock=time.monotonic,rx_sink=None,tx_sink=None):
        self.connection=connection;self.tx=0;self.rx=0;self.partial=bytearray()
        self.session_deadline=session_deadline;self.clock=clock;self.rx_sink=rx_sink;self.tx_sink=tx_sink
    def send(self,data):
        if len(data)!=SLOT:raise ProtocolError('invalid slot')
        if self.clock()>=self.session_deadline:raise ProtocolError('finite binary submission deadline expired; listen for retirement')
        written=self.connection.write(data)
        if isinstance(written,int) and written>0 and self.tx_sink:self.tx_sink(data[:written])
        if written!=len(data):raise ProtocolError('partial serial slot; outcome unknown')
        self.tx+=len(data)
    def receive(self,timeout):
        if isinstance(timeout,bool) or not isinstance(timeout,(int,float)) or not math.isfinite(timeout) or timeout<=0:raise ValueError('positive receive timeout required')
        deadline=min(self.clock()+timeout,self.session_deadline)
        while len(self.partial)<SLOT:
            if self.partial and not b'ESPL'.startswith(bytes(self.partial[:4])):
                raise ProtocolError('binary stream ended or lost framing; retain bytes for retirement recovery')
            if self.clock()>=deadline:raise TimeoutError('bounded serial slot deadline; partial reply retained')
            block=self.connection.read(SLOT-len(self.partial))
            if block:
                if self.rx_sink:self.rx_sink(block)
                self.partial.extend(block);self.rx+=len(block)
        out=bytes(self.partial)
        decode(out)  # Leave invalid complete bytes available to terminal recovery.
        self.partial.clear();return out
    def close(self):self.connection.close()


class ConsoleReader:
    def __init__(self,connection,clock=time.monotonic,rx_sink=None):
        self.connection=connection;self.clock=clock;self.rx_sink=rx_sink;self.pending=bytearray()
    def line_until(self,deadline,maximum=8192):
        while self.clock()<deadline:
            if b'\n' in self.pending:
                line,_,rest=self.pending.partition(b'\n');self.pending=bytearray(rest)
                return bytes(line).decode('utf-8',errors='strict').strip()
            if len(self.pending)>maximum:raise ProtocolError('oversized console record')
            block=self.connection.read(1)
            if block:
                if self.rx_sink:self.rx_sink(block)
                self.pending.extend(block)
        raise TimeoutError('console deadline; partial line retained')


def await_terminal(connection,deadline,pending=b'',clock=time.monotonic,rx_sink=None,console=None):
    """Read-only bounded drain, allowing an interrupted binary slot before DONE.

    Firmware prefixes DONE with a newline. Arbitrary binary residue is counted,
    not interpreted as UTF-8. This proves only the observed finite-session end;
    it does not retroactively prove a timed-out mutation succeeded.
    """
    buffer=bytearray(pending);received=len(buffer);discarded=0
    while clock()<deadline:
        while b'\n' in buffer:
            line,_,rest=buffer.partition(b'\n');buffer=bytearray(rest)
            if line.startswith(b'GFX_BINARY_DONE '):
                record=parse_record(bytes(line).decode('ascii',errors='strict'))
                if console is not None:console.append(bytes(line).decode('ascii'))
                return record,{'discarded_binary_or_other_bytes':discarded,'terminal_buffer_tail_bytes':len(buffer)}
            discarded+=len(line)+1
        if len(buffer)>16384 or received>65536:raise ProtocolError('bounded terminal drain exceeded record/byte budget')
        block=connection.read(1)
        if block:
            if rx_sink:rx_sink(block)
            buffer.extend(block);received+=len(block)
    raise TimeoutError('finite session retirement unobserved; remote ownership remains unproven')


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--port',required=True);p.add_argument('--board-alias',required=True);p.add_argument('--source',required=True)
    p.add_argument('--lease',type=pathlib.Path,required=True);p.add_argument('--client-epoch',type=int,required=True);p.add_argument('--bank-epoch',type=int,required=True)
    p.add_argument('--owner',type=int,default=1);p.add_argument('--bank',type=int,default=101);p.add_argument('--run-ms',type=int,default=15000)
    p.add_argument('--pixels',type=int,choices=[256,4096,76800],default=256);p.add_argument('--token',required=True)
    p.add_argument('--strip-pixels',type=int,default=4096,help='0 requests a whole resident frame; admitted capacity must fit it')
    p.add_argument('--manifest',type=pathlib.Path);p.add_argument('--clip');p.add_argument('--frame',type=int,default=0)
    p.add_argument('--output',type=pathlib.Path,required=True);p.add_argument('--validate-only',action='store_true');a=p.parse_args()
    if not re.fullmatch('[0-9a-f]{16}',a.token):p.error('token must be 16 lower-case hex digits')
    if not 0<=a.strip_pixels<=76800:p.error('strip-pixels must be 0..76800')
    if not(0<a.owner<=65535 and 0<a.bank<=65535 and a.owner!=a.bank and 0<a.client_epoch<2**32 and 0<a.bank_epoch<2**32 and 1000<=a.run_ms<=600000):p.error('invalid identities or finite duration')
    if a.pixels==76800 and a.run_ms<120000:p.error('native diagnostic transfer needs a 120-second admitted session at 115200 baud')
    corpus_identity=None
    if a.manifest:
        manifest_path=a.manifest.resolve();m=json.loads(manifest_path.read_text());clip=next(c for c in m['clips'] if c['clip_id']==a.clip)
        if not 0<=a.frame<len(clip['frames']):p.error('frame out of range')
        frame=clip['frames'][a.frame]
        def read_asset(key):
            asset=(manifest_path.parent/frame[key]).resolve()
            if not asset.is_relative_to(manifest_path.parent):raise ValueError('corpus asset escapes manifest directory')
            return asset.read_bytes()
        indices=read_asset('index8_path');palette=read_asset('palette_path');expected=read_asset('rgb565_be_path')
        if len(indices)!=a.pixels or len(palette)!=512 or len(expected)!=a.pixels*2 or hashlib.sha256(expected).hexdigest()!=frame['sha256'] or hashlib.sha256(palette).hexdigest()!=frame['palette_sha256']:
            p.error('corpus extent or integrity mismatch')
        if b''.join(palette[2*i:2*i+2] for i in indices)!=expected:p.error('corpus palette expansion is not exact')
        corpus_identity={'manifest_sha256':hashlib.sha256(manifest_path.read_bytes()).hexdigest(),'clip_id':a.clip,'frame_index':a.frame,'sha256_rgb565':frame['sha256']}
    else:
        palette=b''.join(bytes((i,255-i)) for i in range(256));indices=bytes((i*17+3)&255 for i in range(a.pixels))
        expected=b''.join(palette[2*i:2*i+2] for i in indices)
    raw_lease=a.lease.read_bytes();lease=json.loads(raw_lease)
    ident=f'IDENTG {a.token}';arm=f'ARMG {a.token} {a.owner} {a.bank} {a.client_epoch} {a.bank_epoch} {a.run_ms}'
    total_seconds=IDENT_TIMEOUT+ADMISSION_TIMEOUT+a.run_ms/1000+RETIRE_MARGIN
    check_plan(lease,a.port,a.board_alias,a.source,total_seconds,[ident])
    if arm not in lease.get('allowed_commands',[]):p.error('the exact ARMG command is absent from the actual lease')
    if (lease.get('client_epoch'),lease.get('bank_epoch'))!=(a.client_epoch,a.bank_epoch):p.error('epochs must come from the external durable lease authority')
    if a.validate_only:print(json.dumps({'plan_valid':True,'hardware_opened':False,'commands':[ident,arm],'pixels':a.pixels,'maximum_session_seconds':total_seconds}));return
    import serial
    a.output.mkdir(parents=True,exist_ok=False)
    receipt={'schema':'espluster.graphics.accelerator-probe.v1','measurement_class':'physical-board-probe',
       'owner_attested_board_alias':a.board_alias,'source_commit':a.source,'image_sha256':lease['image_sha256'],
       'lease_id':lease['lease_id'],'lease_sha256':hashlib.sha256(raw_lease).hexdigest(),
       'client_epoch':a.client_epoch,'bank_epoch':a.bank_epoch,'pixels':a.pixels,'corpus':corpus_identity,
       'strip_pixels':a.strip_pixels,'passed':False,'optical_verified':False,'physical_admission':False,'console':[],
       'remote_session_retired':False,'lease_release_requires_owner_procedure':True,
       'terminal_source_binding':'exact IDENTG source/token followed by this single finite ARMG; DONE has no independent source field'}
    connection=None;client=None;link=None;reader=None;arm_attempted=False;arm_refused=False;job_verified=False
    began=time.monotonic();hard_deadline=began+total_seconds;retirement_deadline=hard_deadline
    raw_path=a.output/'uart-rx.bin';tx_path=a.output/'uart-binary-tx.bin'
    with raw_path.open('xb') as raw,tx_path.open('xb') as tx:
        try:
            connection=serial.Serial(port=None,baudrate=115200,timeout=.02,write_timeout=.25,rtscts=False,dsrdtr=False)
            connection.dtr=False;connection.rts=False;connection.port=a.port;connection.open()
            reader=ConsoleReader(connection,rx_sink=raw.write)
            exact_write(connection,(ident+'\n').encode('ascii'));deadline=time.monotonic()+IDENT_TIMEOUT;identified=False
            while time.monotonic()<deadline:
                line=reader.line_until(deadline);receipt['console'].append(line);record=parse_record(line)
                if record and record.get('type')=='GFX_ID':
                    capacity=validate_identity(record,a.source,a.token)
                    if lease.get('firmware_profile') is not None and record.get('board_profile')!=lease['firmware_profile']:raise ProtocolError('firmware profile differs from lease')
                    receipt['identification']=record;identified=True;break
                if record and record_failure(record):raise ProtocolError(record_failure(record))
            if not identified:raise ProtocolError('missing identity')
            arm_attempted=True;receipt['arm_attempted']=True
            exact_write(connection,(arm+'\n').encode('ascii'));deadline=time.monotonic()+ADMISSION_TIMEOUT;armed=False
            retirement_deadline=min(hard_deadline,deadline+a.run_ms/1000+RETIRE_MARGIN)
            while time.monotonic()<deadline:
                line=reader.line_until(deadline);receipt['console'].append(line);record=parse_record(line)
                if record and record.get('source') is not None and record['source']!=a.source:raise ProtocolError('source changed during admission')
                if record and record.get('type')=='GFX_BINARY_READY':
                    validate_ready(record,a.owner,a.bank,a.client_epoch,a.bank_epoch,a.run_ms,capacity)
                    receipt['armed']=record;armed=True;break
                if record and record_failure(record):
                    arm_refused=record.get('type')=='GFX_REFUSED';raise ProtocolError(record_failure(record))
            if not armed:raise ProtocolError('missing binary admission')
            # Reserve half a second to avoid deliberately starting a slot at the
            # known session boundary. No request is sent after this host limit.
            link=SerialLink(connection,min(hard_deadline,time.monotonic()+a.run_ms/1000-.5),rx_sink=raw.write,tx_sink=tx.write)
            client=Client(link,a.owner,a.bank,a.client_epoch,a.bank_epoch,timeout=2)
            if client.hello()!=capacity:raise ProtocolError('HELLO capacity differs from admitted bank')
            client.negotiate();started=time.perf_counter_ns()
            result,jobs=expand_frame(client,indices,palette,expected,strip_pixels=min(a.strip_pixels,a.pixels))
            receipt['verified_job_elapsed_ns']=time.perf_counter_ns()-started
            if result!=expected:raise ProtocolError('host result differs from exact reference')
            receipt.update({'sha256_rgb565':hashlib.sha256(result).hexdigest(),'jobs':jobs});job_verified=True
        except BaseException as error:receipt['error']=type(error).__name__+': '+str(error)
        finally:
            if client is not None:
                receipt.update({'calls':client.calls,'wire_tx_bytes':client.wire_tx_bytes,'wire_rx_bytes':client.wire_rx_bytes,
                                'retries':client.retries,'request_outcome_pending':client.pending is not None})
            if arm_attempted and not arm_refused and connection is not None:
                # Never retransmit, reset, free remotely or invent retirement
                # after a failure. Only listen for the firmware's finite end.
                try:
                    pending=(bytes(link.partial) if link else b'')+(bytes(reader.pending) if reader else b'')
                    terminal,drain=await_terminal(connection,retirement_deadline,pending,rx_sink=raw.write,console=receipt['console'])
                    receipt['terminal']=terminal;receipt['terminal_drain']=drain
                    # Strictly present counters establish a well-formed final
                    # record; nonzero faults still fail the overall experiment.
                    try:validate_done(terminal,link.tx//SLOT if link else None)
                    except ProtocolError as error:receipt['terminal_validation_error']=str(error)
                    # A structured DONE is emitted after cancellation/free even
                    # when the firmware reports failed TX or invalid slots.
                    shape=all(isinstance(terminal.get(k),int) and not isinstance(terminal[k],bool) and terminal[k]>=0 for k in ('requests','invalid_slots','slot_timeouts','dropped_telemetry')) and isinstance(terminal.get('tx_failed'),bool)
                    receipt['remote_session_retired']=shape
                except BaseException as error:receipt['retirement_error']=type(error).__name__+': '+str(error)
            elif not arm_attempted or arm_refused:receipt['remote_session_not_armed']=True
            if connection is not None:
                try:connection.close()
                except Exception as error:receipt['close_error']=str(error)
    receipt['passed']=job_verified and receipt['remote_session_retired'] and not any(k in receipt for k in ('error','terminal_validation_error','retirement_error','close_error'))
    receipt['host_elapsed_seconds']=time.monotonic()-began
    receipt['raw_uart_rx_sha256']=hashlib.sha256(raw_path.read_bytes()).hexdigest();receipt['raw_binary_tx_sha256']=hashlib.sha256(tx_path.read_bytes()).hexdigest()
    (a.output/'probe-receipt.json').write_text(json.dumps(receipt,indent=2)+'\n')
    print(json.dumps(receipt,indent=2));raise SystemExit(0 if receipt['passed'] else 2)
if __name__=='__main__':main()
