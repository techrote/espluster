"use strict";
function runModel(){
 const fail=(s)=>{throw new Error(s)};let assertions=0;
 const check=(b,s)=>{assertions++;if(!b)fail(s)};
 const states=["DISARMED","HOST","HOST_QUIESCE","ISOLATED","RP","RP_QUIESCE","QUARANTINE"];
 function grant(s){return {host:s==="HOST"||s==="HOST_QUIESCE",rp:s==="RP"||s==="RP_QUIESCE"}}
 // Deliberately symbolic: all acknowledgement inputs represent external proof,
 // not software flags that can safely be connected to a real mux.
 function next(s,event,proof={}){
  if(["RESET","POWER_LOSS","TIMEOUT","FAULT","DEBUG_HALT"].includes(event))return "QUARANTINE";
  if(s==="QUARANTINE")return event==="REARM"&&proof.external&&proof.fresh&&proof.bothOff?"DISARMED":s;
  if(s==="DISARMED")return event==="ARM_HOST"&&proof.external&&proof.fresh&&proof.bothOff?"HOST":s;
  if(s==="HOST"&&event==="REQUEST_RP")return "HOST_QUIESCE";
  if(s==="RP"&&event==="REQUEST_HOST")return "RP_QUIESCE";
  if(s==="HOST_QUIESCE"&&event==="RELEASE"&&proof.completed&&proof.cacheSafe&&proof.bothOff)return "ISOLATED";
  if(s==="RP_QUIESCE"&&event==="RELEASE"&&proof.completed&&proof.cacheSafe&&proof.bothOff)return "ISOLATED";
  if(s==="ISOLATED"&&proof.external&&proof.fresh&&proof.bothOff&&proof.deadtime&&proof.cacheSafe){
    if(event==="GRANT_RP")return "RP";
    if(event==="GRANT_HOST")return "HOST";
  }
  return s;
 }
 const events=["RESET","POWER_LOSS","TIMEOUT","FAULT","DEBUG_HALT","REARM","ARM_HOST","REQUEST_RP","REQUEST_HOST","RELEASE","GRANT_RP","GRANT_HOST"];
 const keys=["external","fresh","bothOff","completed","cacheSafe","deadtime"];
 for(const state of states)for(const event of events)for(let m=0;m<64;m++){
  const proof=Object.fromEntries(keys.map((k,i)=>[k,!!(m&(1<<i))]));
  const dest=next(state,event,proof),g=grant(dest),old=grant(state);
  check(!(g.host&&g.rp),"dual grant");
  check(!(old.host&&g.rp)&&!(old.rp&&g.host),"direct cross grant");
  if(["RESET","POWER_LOSS","TIMEOUT","FAULT","DEBUG_HALT"].includes(event))check(dest==="QUARANTINE"&&!g.host&&!g.rp,"fault must revoke");
  if(state==="QUARANTINE"&&dest!=="QUARANTINE")check(event==="REARM"&&proof.external&&proof.fresh&&proof.bothOff,"rearm");
  if(state==="ISOLATED"&&(g.host||g.rp))check(proof.external&&proof.fresh&&proof.bothOff&&proof.deadtime&&proof.cacheSafe,"grant prerequisites");
  if((state==="HOST_QUIESCE"||state==="RP_QUIESCE")&&dest==="ISOLATED")check(proof.completed&&proof.cacheSafe&&proof.bothOff,"release prerequisites");
 }
 const yes=Object.fromEntries(keys.map(k=>[k,true]));
 let s="DISARMED";
 for(const [ev,dest] of [["ARM_HOST","HOST"],["REQUEST_RP","HOST_QUIESCE"],["RELEASE","ISOLATED"],["GRANT_RP","RP"],["REQUEST_HOST","RP_QUIESCE"],["RELEASE","ISOLATED"],["GRANT_HOST","HOST"],["RESET","QUARANTINE"],["REARM","DISARMED"]]){s=next(s,ev,yes);check(s===dest,"round trip "+ev)}
 const spiMHz=[0.1,1,4,10,20,40,80];
 const pio=spiMHz.map(f=>({hostMHz:f,assumedPioMHz:150,cyclesPerClock:150/f,idealFourInstructionLoopFits:150/f>=4,idealSixInstructionLoopFits:150/f>=6,illustrativeSixDummyClocksNs:6000/f,idealQuadPayloadMBps:f/2}));
 const fabric=[];
 for(const mhz of [1,4,10])for(const slotGapUs of [0,100,500]){
   const slotUs=1024*8/mhz+slotGapUs, bytesPerSecond=960*1e6/slotUs;
   for(const handoverUs of [100,1000,10000]){
     // Optimistic one-payload-direction steady-state per slot. No kernel
     // time, queue/retry/control cost, host downtime, or cache work included.
     const breakEvenOneWayBytes=bytesPerSecond*handoverUs/1e6;
     fabric.push({mhz,slotGapUs,slotUs,optimisticPayloadBytesPerSecond:bytesPerSecond,handoverUs,breakEvenOneWayBytes,breakEvenTwoWayEachBytes:breakEvenOneWayBytes/2});
   }
 }
 const workloads=[{name:"stereo PCM 256 frames s16",bytes:1024,deadlineUs:256/48000*1e6},{name:"FFT256 complex float32",bytes:2048},{name:"RGB565 320x240 framebuffer",bytes:153600},{name:"512x512 byte grid",bytes:262144},{name:"1024x1024 byte grid",bytes:1048576}].map(w=>({...w,oneWaySlots:Math.ceil(w.bytes/960),copyRoundTripFloorUsAt10MHz:2*Math.ceil(w.bytes/960)*819.2,residentObservationSlots:1}));
 check(pio.find(x=>x.hostMHz===40).idealFourInstructionLoopFits===false,"40MHz loop");
 check(workloads[0].copyRoundTripFloorUsAt10MHz===3276.8,"PCM floor");
 return {status:"ANALYTICAL_AND_ABSTRACT_MODEL_ONLY",physical:false,transitionCases:states.length*events.length*64,assertions,pio,fabric,workloads,limitations:["ideal symbolic fault revocation, not electrical cutoff","no actual clocks, no DMA, no cache timing","payload floor excludes handshakes beyond assumed gap, protocol control and scheduling","resident observation one-slot is illustrative; workload-specific protocol overhead omitted"]};
}
if(require.main===module)console.log(JSON.stringify(runModel(),null,2));
module.exports={runModel};
