import {crc32,frame,unframe,burstPlan,Server} from "./model.mjs";
function must(c,msg){if(!c)throw Error(msg);}
function test(){let count=0;const check=(c,m)=>{must(c,m);count++;};const bad=(fn,m)=>{let ok=false;try{fn();}catch(e){ok=true;}check(ok,m);};
 check(crc32(Uint8Array.from([49,50,51,52,53,54,55,56,57]))===0xcbf43926,"CRC known answer");
 const f=frame({type:0x40,src:1,dst:5,epoch:2,seq:1,ack:0,credit:1,job:9},Uint8Array.from([1,2,3]));
 check(f[0]===69&&f[1]===83&&f[2]===80&&f[3]===76&&unframe(f).payload[2]===3,"ESPL roundtrip");
 let x=f.slice();x[40]^=1;bad(()=>unframe(x),"CRC mutation");x=f.slice();x[1023]=1;bad(()=>unframe(x),"padding");bad(()=>unframe(f.subarray(0,1023)),"short");
 const b=burstPlan(3,1019,200);check(b[0].len===5&&b.reduce((a,r)=>a+r.len,0)===200&&b.every(r=>r.len<=96&&r.off%1024+r.len<=1024),"split");
 bad(()=>burstPlan(3,8388607,2),"end");bad(()=>burstPlan(4,0,1),"bank");bad(()=>burstPlan(0,0,1,0),"limit");
 const s=new Server(1024);s.open(0,1);s.open(1,1);let seq=1;
 const call=q=>{const res=s.execute(0,1,seq,q);seq++;return res;};
 const a=call({op:"ALLOC",bank:0,len:128}).id;
 check(call({op:"READ",id:a,off:0,len:2}).data.join()==="0,0","zero");
 let q={op:"WRITE",id:a,off:0,data:[1,2,3,4]};check(call(q).version===1,"write");
 check(s.execute(0,1,seq-1,q).version===1,"replay");bad(()=>s.execute(0,1,seq-1,{...q,data:[9]}),"changed replay");
 bad(()=>s.execute(1,1,1,{op:"READ",id:a,off:0,len:1}),"owner");
 bad(()=>s.execute(0,1,seq,{op:"WRITE",id:a,off:127,data:[1,2]}),"range");
 const a2=call({op:"ALLOC",bank:1,len:128}).id;call({op:"COPY",id:a2,off:0,src:a,srcOff:0,len:4});check(call({op:"CRC",id:a2,off:0,len:4}).crc===crc32(Uint8Array.from([1,2,3,4])),"copy crc");
 call({op:"COPY",id:a2,off:1,src:a2,srcOff:0,len:3});check(call({op:"READ",id:a2,off:0,len:4}).data.join()==="1,1,2,3","overlap");
 call({op:"FILL",id:a2,off:0,len:8,value:255});check(call({op:"READ",id:a2,off:7,len:1}).data[0]===255,"fill");
 check(!call({op:"PREFETCH",id:a2,off:0,len:8}).supported,"prefetch honest");
 call({op:"PUBLISH",id:a2});bad(()=>s.execute(0,1,seq,{op:"FILL",id:a2,off:0,len:1,value:0}),"sealed");
 call({op:"FREE",id:a});bad(()=>s.execute(0,1,seq,{op:"READ",id:a,off:0,len:1}),"freed");
 check(call({op:"GET_CAPABILITIES"}).banks===4,"caps");check(call({op:"GET_STATS"}).replays===1,"stats");
 s.open(0,2);bad(()=>s.execute(0,1,seq,{op:"GET_STATS"}),"old epoch");bad(()=>s.execute(0,2,1,{op:"READ",id:a2,off:0,len:1}),"old handle");bad(()=>s.open(0,1),"rollback");
 const z=s.execute(0,2,1,{op:"ALLOC",bank:1,len:1024});check(s.execute(0,2,2,{op:"READ",id:z.id,off:0,len:8}).data.every(v=>v===0),"zero reused");
 bad(()=>s.execute(0,2,3,{op:"ALLOC",bank:1,len:1}),"exhausted");
 let seed=17;for(let i=0;i<1000;i++){seed=(Math.imul(seed,1664525)+1013904223)>>>0;let off=seed%8388608,len=Math.min(511,8388608-off);const a=burstPlan(i%4,off,len);check(a.every(r=>r.len>0&&r.len<=96&&r.off%1024+r.len<=1024)&&a.reduce((n,r)=>n+r.len,0)===len,"random splits");}
 return {assertions:count,crc:"CBF43926",status:"PASS host model only"};
}
console.log(JSON.stringify(test()));
