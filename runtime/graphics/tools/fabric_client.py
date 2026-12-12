#!/usr/bin/env python3
"""Independent Python client for existing ESPL v0 frames and RG01 operations.

Default transport is an actual isolated native C worker process. This is host
execution, not MCU emulation, and never opens a physical serial device.
"""
from __future__ import annotations
import dataclasses, hashlib, pathlib, queue, struct, subprocess, threading, time, zlib

SLOT=1024; HEADER=40; BLOCK=960; SELECTOR=0x31304752
HELLO=0x80; ALLOC=0x81; FREE=0x82; READ=0x83; WRITE=0x84
CAPS=0x89; SUBMIT=0x8a; POLL=0x8b; CANCEL=0x8c; RELEASE=0x8d

class ProtocolError(RuntimeError): pass
class RemoteError(ProtocolError):
    def __init__(self,status): super().__init__(f"remote status {status}");self.status=status

def encode(kind,src,dst,epoch,seq,ack,job,payload):
    if not (0x80<=kind<=0x8f and 0<src<=65535 and 0<dst<=65535 and src!=dst and
            0<epoch<=0xffffffff and 0<=seq<=0xffffffff and 0<=ack<=0xffffffff and
            0<=job<=0xffffffff and len(payload)<=984): raise ProtocolError("invalid frame argument")
    out=bytearray(SLOT);out[:4]=b"ESPL";out[6]=kind
    struct.pack_into("<HHIIIHHIHH",out,8,src,dst,epoch,seq,ack,1,len(payload),job,0,1)
    out[HEADER:HEADER+len(payload)]=payload
    struct.pack_into("<I",out,36,zlib.crc32(out[:36]+payload));return bytes(out)

def decode(raw):
    if len(raw)!=SLOT or raw[:4]!=b"ESPL" or raw[4:6]!=b"\0\0" or raw[7]:
        raise ProtocolError("invalid frame length/magic/version/flags")
    src,dst,epoch,seq,ack,credit,n,job,frag,frags=struct.unpack_from("<HHIIIHHIHH",raw,8)
    if raw[6]<0x80 or raw[6]>0x8f or not src or not dst or src==dst or not epoch or credit>1 or n>984 or frag or frags!=1:
        raise ProtocolError("invalid frame fields")
    payload=raw[HEADER:HEADER+n]
    if any(raw[HEADER+n:]) or struct.unpack_from("<I",raw,36)[0]!=zlib.crc32(raw[:36]+payload):
        raise ProtocolError("frame CRC/padding mismatch")
    return dict(kind=raw[6],src=src,dst=dst,epoch=epoch,seq=seq,ack=ack,credit=credit,job=job,payload=payload)

class ProcessLink:
    """One-slot stop-and-wait with a bounded reply queue and watchdog timeout."""
    def __init__(self,executable,owner=1,bank=101,client_epoch=1,bank_epoch=1,capacity=2097152):
        self.process=subprocess.Popen([str(executable),"--owner-id",str(owner),"--bank-id",str(bank),
            "--client-epoch",str(client_epoch),"--bank-epoch",str(bank_epoch),"--capacity",str(capacity)],
            stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE,bufsize=0)
        self.incoming=queue.Queue(maxsize=8);self.dead=False;self.diagnostics=""
        def reader():
            try:
                while True:
                    buf=bytearray()
                    while len(buf)<SLOT:
                        block=self.process.stdout.read(SLOT-len(buf))
                        if not block: raise EOFError(f"worker ended with {len(buf)} partial bytes")
                        buf.extend(block)
                    self.incoming.put(bytes(buf),timeout=2)
            except BaseException as error:
                try:self.incoming.put(error,timeout=.1)
                except queue.Full:pass
        self.reader=threading.Thread(target=reader,daemon=True);self.reader.start()
    def send(self,raw):
        if self.dead or len(raw)!=SLOT:raise ProtocolError("closed link or invalid slot")
        try:
            written=self.process.stdin.write(raw)
            if written!=len(raw):raise ProtocolError("partial worker request; outcome unknown")
            self.process.stdin.flush()
        except OSError as error:
            # Windows may report EINVAL after worker termination; POSIX usually
            # reports EPIPE. Both retain the identical unresolved request.
            raise ProtocolError("worker request pipe failed; outcome unknown") from error
    def receive(self,timeout):
        try: value=self.incoming.get(timeout=timeout)
        except queue.Empty:raise TimeoutError("worker reply deadline") from None
        if isinstance(value,BaseException):raise ProtocolError(str(value)) from value
        return value
    def close(self):
        if self.dead:return
        self.dead=True
        try:self.process.stdin.close()
        except (BrokenPipeError,OSError):pass
        try:self.process.wait(timeout=2)
        except subprocess.TimeoutExpired:self.process.kill();self.process.wait(timeout=2)
        self.reader.join(timeout=2)
        self.diagnostics=self.process.stderr.read().decode("utf-8",errors="replace")
        self.process.stdout.close();self.process.stderr.close()

class Client:
    def __init__(self,link,owner=1,bank=101,client_epoch=1,bank_epoch=1,timeout=2):
        self.link=link;self.owner=owner;self.bank=bank;self.epoch=client_epoch;self.bank_epoch=bank_epoch
        self.timeout=timeout;self.seq=1;self.last_reply=None;self.pending=None
        self.calls=0;self.wire_tx_bytes=0;self.wire_rx_bytes=0;self.retries=0;self.discard_next_reply=False
    def _roundtrip(self,raw,seq,job):
        self.pending=raw
        for attempt in range(3):
            if attempt:self.retries+=1
            self.link.send(raw);self.wire_tx_bytes+=SLOT;deadline=time.monotonic()+self.timeout
            ignored=0
            while time.monotonic()<deadline:
                try: reply=self.link.receive(max(.001,deadline-time.monotonic()))
                except TimeoutError:break
                self.wire_rx_bytes+=SLOT
                if self.discard_next_reply:self.discard_next_reply=False;break
                r=decode(reply)
                if self.last_reply==reply and r["seq"]==seq-1 and ignored<3:ignored+=1;continue
                if (r["kind"],r["src"],r["dst"],r["epoch"],r["seq"],r["ack"],r["job"],r["credit"])!=(0x8f,self.bank,self.owner,self.bank_epoch,seq,seq,job,1):
                    raise ProtocolError("reply identity/epoch/sequence mismatch")
                p=r["payload"]
                if len(p)<4:raise ProtocolError("short status")
                status,reserved=struct.unpack_from("<HH",p)
                if reserved or status>7 or (status and len(p)!=4):raise ProtocolError("invalid status body")
                self.last_reply=reply;self.pending=None;self.calls+=1
                return status,p[4:]
        raise TimeoutError("request outcome unknown; original sequence remains pending")
    def hello(self):
        raw=encode(HELLO,self.owner,self.bank,self.epoch,0,0,0,b"\0"*4)
        status,p=self._roundtrip(raw,0,0)
        if status or len(p)!=24:raise ProtocolError("invalid HELLO reply")
        version,reserved,features,capacity,block,objects,bank,peers,epoch=struct.unpack("<HHIIHHHHI",p)
        if (version,reserved,features,block,objects,bank,peers,epoch)!=(1,0,255,BLOCK,32,self.bank,8,self.bank_epoch):raise ProtocolError("incompatible ESPL memory service")
        if not capacity or capacity>8388608 or capacity%256:raise ProtocolError("invalid bank capacity")
        self.capacity=capacity;return capacity
    def request(self,kind,body=b"",expect=None,allow_error=False):
        if self.pending is not None:raise ProtocolError("unresolved request must be retired before new sequence")
        if self.seq>0xffffffff:raise ProtocolError("sequence exhausted; fresh authority epoch required")
        seq=self.seq;raw=encode(kind,self.owner,self.bank,self.epoch,seq,seq-1,seq,struct.pack("<I",self.bank_epoch)+body)
        status,data=self._roundtrip(raw,seq,seq);self.seq+=1
        if status:
            if allow_error:return status,data
            raise RemoteError(status)
        if expect is not None and len(data)!=expect:raise ProtocolError("wrong successful reply size")
        return (status,data) if allow_error else data
    def negotiate(self):
        p=self.request(CAPS,struct.pack("<I",SELECTOR),expect=32)
        version,flags,mask=struct.unpack_from("<HHI",p)
        if version!=3 or flags&3!=3 or mask!=(1<<21)-1 or struct.unpack_from("<I",p,16)[0]!=self.bank_epoch or struct.unpack_from("<HH",p,20)!=(self.bank,64):
            raise ProtocolError("RG01 capability mismatch or unarmed/unhealthy worker")
        return dict(version=version,flags=flags,mask=mask,service_bytes=struct.unpack_from("<I",p,24)[0])
    def alloc(self,n):
        p=self.request(ALLOC,struct.pack("<II",n,256),expect=12);handle=struct.unpack_from("<II",p)
        if not 1<=handle[0]<=32 or not handle[1] or struct.unpack_from("<I",p,8)[0]!=n:raise ProtocolError("invalid allocation")
        return handle
    def free(self,h):self.request(FREE,struct.pack("<II",*h),expect=0)
    def write(self,h,data):
        for off in range(0,len(data),BLOCK):
            chunk=data[off:off+BLOCK];self.request(WRITE,struct.pack("<IIII",*h,off,len(chunk))+chunk,expect=0)
    def read(self,h,n):
        out=bytearray()
        for off in range(0,n,BLOCK):
            count=min(BLOCK,n-off);out.extend(self.request(READ,struct.pack("<IIII",*h,off,count),expect=count))
        return bytes(out)
    def submit(self,kernel,source=(0,0),destination=(0,0),state=(0,0),auxiliary=(0,0),count=0,param0=0,param1=0,deadline_us=60000000):
        body=struct.pack("<HH8I7I",kernel,0,*source,*destination,*state,*auxiliary,0,0,0,count,param0,param1,deadline_us)
        return struct.unpack("<II",self.request(SUBMIT,body,expect=8))
    def poll(self,ticket):
        p=self.request(POLL,struct.pack("<II",*ticket),expect=64)
        if struct.unpack_from("<II",p)!=ticket:raise ProtocolError("ticket mismatch")
        state,failure=struct.unpack_from("<HH",p,8);progress,count,result,flags=struct.unpack_from("<IIII",p,12)
        if state not in range(1,6) or progress>count or failure>6:raise ProtocolError("invalid job state")
        return dict(state=state,failure=failure,progress=progress,count=count,result=result,flags=flags,
                    read_bytes=struct.unpack_from("<Q",p,32)[0],write_bytes=struct.unpack_from("<Q",p,40)[0])
    def finish(self,ticket,max_polls=8192):
        for _ in range(max_polls):
            state=self.poll(ticket)
            if state["state"] in (3,4,5):
                self.request(RELEASE,struct.pack("<II",*ticket),expect=0)
                if state["state"]!=3 or state["failure"] or not state["flags"]&1:raise ProtocolError(f"job failed: {state}")
                return state
        raise TimeoutError("job poll budget exceeded; no speculative FREE")
    def publish(self,h,n,crc):return self.finish(self.submit(20,source=h,count=n,param0=crc))
    def close(self):self.link.close()

def expand_frame(client,indexed,palette,expected,strip_pixels=0):
    """Same RG01 calls work on whole frames or explicitly selected strips."""
    if len(palette)!=512 or len(expected)!=2*len(indexed):raise ValueError("bad frame/palette dimensions")
    limit=strip_pixels or len(indexed);output=bytearray();jobs=0
    palette_handle=client.alloc(512);client.write(palette_handle,palette)
    client.publish(palette_handle,512,zlib.crc32(palette))
    try:
        for off in range(0,len(indexed),limit):
            part=indexed[off:off+limit];src=client.alloc(len(part));dst=client.alloc(2*len(part))
            client.write(src,part);t=client.submit(14,source=src,destination=dst,auxiliary=palette_handle,count=len(part))
            result=client.finish(t);jobs+=1
            reference=expected[off*2:(off+len(part))*2]
            if result["result"]!=zlib.crc32(reference):raise ProtocolError("remote expanded checksum differs from reference")
            client.publish(dst,len(reference),zlib.crc32(reference));data=client.read(dst,len(reference))
            if data!=reference:raise ProtocolError("remote display bytes differ from reference")
            output.extend(data);client.free(src);client.free(dst)
        client.free(palette_handle)
    except BaseException:
        # An unresolved mutation may still own buffers. Close the process/link;
        # never send speculative frees or invent a replacement sequence.
        raise
    return bytes(output),jobs
