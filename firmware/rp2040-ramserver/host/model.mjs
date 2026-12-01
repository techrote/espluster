function crc32(bytes){let c=0xffffffff;for(const b of bytes){c^=b;for(let i=0;i<8;i++)c=(c>>>1)^((c&1)?0xedb88320:0);}return (c^0xffffffff)>>>0;}

function must(c,msg){if(!c)throw Error(msg);}

function integer(n,min,max){return Number.isSafeInteger(n)&&n>=min&&n<=max;}

function frame(h,p){must(p instanceof Uint8Array&&p.length<=984,"payload");for(const k of ["src","dst","credit"])must(integer(h[k],0,65535),k);for(const k of ["epoch","seq","ack","job"])must(integer(h[k],0,0xffffffff),k);must(h.type===0x40||h.type===0x41,"type");must(h.credit<=1&&h.src!==h.dst&&h.epoch>0&&h.seq>0,"header");let b=new Uint8Array(1024),d=new DataView(b.buffer);d.setUint32(0,0x4c505345,true);b[6]=h.type;d.setUint16(8,h.src,true);d.setUint16(10,h.dst,true);d.setUint32(12,h.epoch,true);d.setUint32(16,h.seq,true);d.setUint32(20,h.ack,true);d.setUint16(24,h.credit,true);d.setUint16(26,p.length,true);d.setUint32(28,h.job,true);d.setUint16(34,1,true);b.set(p,40);let c=new Uint8Array(36+p.length);c.set(b.subarray(0,36));c.set(p,36);d.setUint32(36,crc32(c),true);return b;}

function unframe(b){must(b instanceof Uint8Array&&b.length===1024,"slot");let d=new DataView(b.buffer,b.byteOffset,b.byteLength),n=d.getUint16(26,true);must(d.getUint32(0,true)===0x4c505345&&b[4]===0&&b[5]===0&&b[7]===0,"header");must((b[6]===0x40||b[6]===0x41)&&d.getUint16(8,true)!==d.getUint16(10,true)&&d.getUint32(12,true)>0&&d.getUint32(16,true)>0,"identity");must(n<=984&&d.getUint16(24,true)<=1&&d.getUint16(32,true)===0&&d.getUint16(34,true)===1,"limits");must(b.subarray(40+n).every(x=>x===0),"padding");let p=b.slice(40,40+n),c=new Uint8Array(36+n);c.set(b.subarray(0,36));c.set(p,36);must(d.getUint32(36,true)===crc32(c),"CRC");return {type:b[6],src:d.getUint16(8,true),dst:d.getUint16(10,true),epoch:d.getUint32(12,true),seq:d.getUint32(16,true),ack:d.getUint32(20,true),credit:d.getUint16(24,true),job:d.getUint32(28,true),payload:p};}

function burstPlan(bank,off,len,limit=96){must(integer(bank,0,3)&&integer(off,0,8388608)&&integer(len,0,8388608-off)&&integer(limit,1,1024),"bounds");let r=[];while(len){let n=Math.min(len,limit,1024-(off%1024));r.push({bank,off,len:n});off+=n;len-=n;}return r;}

class Server{
 constructor(size=8388608){must(integer(size,1,8388608),"size");this.size=size;this.mem=Array.from({length:4},()=>new Uint8Array(size));this.allocs=new Map();this.sessions=new Map();this.next=1;this.stats={requests:0,read:0,written:0,replays:0};}
 open(port,epoch){must(integer(port,0,1)&&integer(epoch,1,0xffffffff),"session");const old=this.sessions.get(port);must(!old||epoch>old.epoch,"stale epoch");for(const [id,a] of this.allocs)if(a.port===port)this.allocs.delete(id);this.sessions.set(port,{epoch,last:0,key:null,reply:null});}
 region(port,epoch,id,off,len,write=false){const a=this.allocs.get(id);must(a&&a.port===port&&a.epoch===epoch,"handle");must(integer(off,0,a.len)&&integer(len,0,a.len-off),"bounds");must(!write||!a.sealed,"sealed");return {a,view:this.mem[a.bank].subarray(a.start+off,a.start+off+len)};}
 execute(port,epoch,seq,q){const s=this.sessions.get(port);must(s&&s.epoch===epoch,"epoch");must(integer(seq,1,0xffffffff),"seq");must(q&&typeof q.op==="string","op");const key=JSON.stringify(q);if(seq===s.last){must(key===s.key,"changed replay");this.stats.replays++;return JSON.parse(s.reply);}must(seq===s.last+1,"order");let v=this.perform(port,epoch,q);s.last=seq;s.key=key;s.reply=JSON.stringify(v);this.stats.requests++;return JSON.parse(s.reply);}
 perform(port,epoch,q){const op=q.op;if(op==="GET_CAPABILITIES")return {banks:4,bankBytes:this.size,version:0,maxBlock:65536,maxHandles:128,prefetch:false,shared:false};
 if(op==="GET_STATS")return {...this.stats,handles:this.allocs.size};
 if(op==="ALLOC"){must(integer(q.len,1,this.size)&&integer(q.bank,0,3),"alloc");must(this.allocs.size<128&&this.next<=0xffffffff,"capacity");let p=0;const sorted=[...this.allocs.values()].filter(a=>a.bank===q.bank).sort((a,b)=>a.start-b.start);for(const a of sorted){if(a.start-p>=q.len)break;p=a.start+a.len;}must(q.len<=this.size-p,"no space");let id=this.next++;this.mem[q.bank].fill(0,p,p+q.len);this.allocs.set(id,{port,epoch,bank:q.bank,start:p,len:q.len,sealed:false,version:0});return {id,bank:q.bank,len:q.len};}
 let a=this.region(port,epoch,q.id,0,0).a;
 if(op==="FREE"){this.allocs.delete(q.id);return {ok:true};}
 if(op==="PUBLISH"){a.sealed=true;return {version:a.version,sealed:true};}
 if(op==="PREFETCH"){this.region(port,epoch,q.id,q.off,q.len);return {supported:false};}
 if(op==="WRITE"){must(Array.isArray(q.data)&&q.data.length<=65536&&q.data.every(x=>integer(x,0,255)),"bytes");const r=this.region(port,epoch,q.id,q.off,q.data.length,true);r.view.set(q.data);r.a.version++;this.stats.written+=q.data.length;return {version:r.a.version};}
 must(integer(q.len,0,65536),"block");const r=this.region(port,epoch,q.id,q.off,q.len,op==="FILL"||op==="COPY");
 if(op==="READ"){this.stats.read+=q.len;return {data:Array.from(r.view),version:a.version};}
 if(op==="CRC")return {crc:crc32(r.view),version:a.version};
 if(op==="FILL"){must(integer(q.value,0,255),"fill");r.view.fill(q.value);a.version++;this.stats.written+=q.len;return {version:a.version};}
 if(op==="COPY"){const src=this.region(port,epoch,q.src,q.srcOff,q.len);r.view.set(src.view.slice());a.version++;this.stats.read+=q.len;this.stats.written+=q.len;return {version:a.version};}
 throw Error("unknown op");}
}
export {crc32,frame,unframe,burstPlan,Server};
