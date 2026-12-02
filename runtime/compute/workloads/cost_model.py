#!/usr/bin/env python3
"""Transparent ESPL sensitivity model: arithmetic, never a measured benchmark."""
from __future__ import annotations
import argparse, copy, hashlib, json, math
from pathlib import Path
SLOT, BLOCK, DMA_PAIRS, JOB_SLOTS = 1024, 960, 2, 4
SOURCE_REF="f6a86ba6070b74a13deaf4f1ce83435d98ea34f7"
DEFAULTS=dict(worker_bit_rate=5e6,peer_bit_rate=5e6,local_units_s=20e6,rp_units_s=20e6,
 psram_bytes_s=4e6,sram_copy_bytes_s=100e6,extra_copy_passes=1.0,turnaround_us=50.0,
 frame_cpu_us=25.0,dispatch_us=25.0,poll_lag_us=0.0,extra_polls=0,fifo_ahead=0,
 fifo_release_budget_us=50.0,rr_other_jobs=0,rr_quantum_budget_us=100.0,
 peer_sync_ops_per_step=1,teardown=False,halo_scheme="local_read_remote_write")
def require(ok,message):
    if not ok: raise ValueError(message)
def ceildiv(n,d=BLOCK):
    require(type(n) is int and n>=0 and type(d) is int and d>0,"invalid division")
    return (n+d-1)//d
def params(changes=None):
    p=copy.deepcopy(DEFAULTS)
    if changes:
        require(not(set(changes)-set(p)),"unknown parameter");p.update(changes)
    for k,v in p.items():
        if k=="halo_scheme": require(v in ("external_read_write","local_read_remote_write","bundled_future"),k)
        elif k=="teardown": require(type(v) is bool,k)
        else:
            require(type(v) in (int,float) and math.isfinite(v) and v>=0,k)
            if k in ("worker_bit_rate","peer_bit_rate","local_units_s","rp_units_s","psram_bytes_s","sram_copy_bytes_s"):
                require(v>0,k)
            if k in ("extra_polls","fifo_ahead","rr_other_jobs","peer_sync_ops_per_step"): require(type(v) is int,k)
    require(p["fifo_ahead"]<DMA_PAIRS,"two descriptors occupied; new request cannot be admitted")
    require(p["rr_other_jobs"]<JOB_SLOTS,"only four compute tickets")
    return p
def group(label,size,count=1):
    ops=ceildiv(size)*count
    return dict(label=label,bytes_per_batch=size,batches=count,payload_bytes=size*count,
                operations=ops,slots=2*ops,wire_byte_times=2*ops*SLOT)
def total(groups,key): return sum(g[key] for g in groups)
def client_groups(name):
    if name.startswith("fir32"):
        c=2 if "stereo" in name else 1
        return [group("coefficients",64,c),group("PCM input",512,32*c)],[group("PCM output",512,32*c)],4*c
    profiles={
      "biquad_bank4":([(80,1),(512,32)],[(512,32)],4),
      "delay_resident_512k":([(512,2049)],[(512,2049)],3),
      "ca_resident_64x64":([(4096,1)],[(4096,8)],2),
      "diffusion_resident_128x128":([(32768,1)],[(32768,2)],2),
      "field_palette_composite":([(2048,1),(512,1),(12,8)],[(2048,8)],3),
      "sdr_spool_decimate_spectrum":([(1048576,1),(64,1)],[(1024,4)],3),
      "oscillator_bank8":([(96,1)],[(512,32)],2),
      "modal_bank8":([(96,1),(4,16)],[(512,32)],3)}
    require(name in profiles,"unknown workload")
    ins,outs,objects=profiles[name]
    return [group("input group "+str(i),n,c) for i,(n,c) in enumerate(ins)], [group("output group "+str(i),n,c) for i,(n,c) in enumerate(outs)],objects
def field_shape(name):
    return {"ca_resident_64x64":(64,64,128,1,16),"diffusion_resident_128x128":(128,128,64,2,32)}.get(name)
def repad_plan(w,h,unit):
    stride=(w+2)*unit;plan=[]
    def add(kind,src,dst,n):
        while n:
            k=min(n,BLOCK);plan.append((kind,src,dst,k));src+=k;dst+=k;n-=k
    for y in range(h): add("dense",y*w*unit,(y+1)*stride+unit,w*unit)
    for y in range(h):
        add("dense",(y*w+w-1)*unit,(y+1)*stride,unit)
        add("dense",y*w*unit,(y+1)*stride+(w+1)*unit,unit)
    add("padded",h*stride,0,stride);add("padded",stride,(h+1)*stride,stride)
    return plan
def support(name):
    if name.startswith("fir32") or name=="delay_resident_512k": return "current_resident_wire_job"
    if field_shape(name): return "current_single_step_wire_plus_external_repadding"
    return "portable_catalogue_only"
def controls(jobs,objects,p,setup=True):
    return dict(lifecycle=jobs*(3+p["extra_polls"]),setup=2+objects if setup else 0,
                teardown=objects if p["teardown"] else 0)
def overhead(data_ops,ctrl_ops,jobs,quanta,bank_bytes,p,peer=False):
    ops=data_ops+ctrl_ops;slots=2*ops;rate=p["peer_bit_rate" if peer else "worker_bit_rate"];ack=1 if peer else 0
    c=dict(data_wire_s=2*data_ops*SLOT*8/rate,control_wire_s=2*ctrl_ops*SLOT*8/rate,
      peer_ack_s=slots*ack/rate,turnaround_s=ops*p["turnaround_us"]*1e-6,
      frame_cpu_s=slots*p["frame_cpu_us"]*1e-6,
      fifo_wait_s=slots*p["fifo_ahead"]*((SLOT*8+ack)/rate+p["fifo_release_budget_us"]*1e-6),
      round_robin_wait_s=quanta*p["rr_other_jobs"]*p["rr_quantum_budget_us"]*1e-6,
      bank_s=bank_bytes/p["psram_bytes_s"],extra_copy_s=bank_bytes*p["extra_copy_passes"]/p["sram_copy_bytes_s"],
      dispatch_s=jobs*p["dispatch_us"]*1e-6,poll_lag_s=jobs*p["poll_lag_us"]*1e-6)
    return dict(data_operations=data_ops,control_operations=ctrl_ops,slots=slots,wire_byte_times=slots*SLOT,
      extra_ack_edges=slots*ack,bank_bytes=bank_bytes,extra_copy_bytes=bank_bytes*p["extra_copy_passes"],
      components=c,noncompute_s=sum(c.values()),wire_s=c["data_wire_s"]+c["control_wire_s"]+c["peer_ack_s"])
def threshold(work,local_s,h,wire,fraction=1.0):
    require(work>0 and local_s>0 and h>=0 and wire>=0 and fraction>0,"threshold domain")
    rate=work*fraction/(local_s-h) if h<local_s else None
    return dict(wire_alone_infeasible=wire>=local_s,finite_rate_can_win=h<local_s,
      required_rp_units_s=rate,required_factor_over_local=rate/(work/local_s) if rate else None,
      inequality="RP effective rate must exceed threshold; equality only ties",
      reason=("wire alone reaches local time" if wire>=local_s else
              "noncompute overhead reaches local time" if h>=local_s else "finite break-even equality"))
def intensity_thresholds(work,wire_bytes,overhead_s,local_rate):
    """Hold this traffic/movement schedule fixed; vary arithmetic density only."""
    require(wire_bytes>0,"clocked byte denominator")
    floor=local_rate*overhead_s/wire_bytes
    return dict(work_units_per_clocked_byte=work/wire_bytes,
      infinite_compute_required_units_per_clocked_byte=floor,
      finite_kernel_speedup_thresholds=[dict(kernel_rate_factor=f,
        required_units_per_clocked_byte=floor/(1.0-1.0/f)) for f in (2.0,4.0,16.0)],
      scope="Fixed traffic and memory schedule; strict greater-than required. At kernel factor <=1, serialized offload cannot beat this local reference.")

def memory_account(w,current=False):
    name=w["name"];j=w["jobs"];b=w["logical_s3_output_bytes"]
    d=dict(client_ingress=w["logical_s3_input_bytes"],client_egress=b)
    quanta=w["kernel_calls"];resident=w["resident_bytes"]
    if name.startswith("fir32"):
        quanta=j*ceildiv(256,240)
        d.update(kernel_input=b,kernel_output=b,coefficient_reads=j*64 if current else (128 if "stereo" in name else 64))
        if current:
            d.update(state_reads=j*136,state_checkpoints=quanta*136);resident=136*(2 if "stereo" in name else 1)
    elif name=="delay_resident_512k":
        quanta=j*ceildiv(256,240);d.update(kernel_input=b,kernel_output=b,ring_reads=b,ring_writes=b)
        if current: d.update(header_reads=j*16,header_checkpoints=quanta*16);resident+=16
    elif field_shape(name):
        width,height,ticks,unit,_=field_shape(name);dense=width*height*unit
        if current:
            padded=(width+2)*(height+2)*unit;d["client_ingress"]=padded
            d.update(kernel_three_row_loads=ticks*height*3*(width+2)*unit,kernel_output=ticks*dense,
                     copy_back_reads_writes=2*(ticks-1)*sum(c[3] for c in repad_plan(width,height,unit)))
            quanta=ticks*height;resident=padded+dense
        else: d.update(row_cached_world_reads=ticks*dense,kernel_output=ticks*dense)
    elif name=="sdr_spool_decimate_spectrum":
        d.update(capture_reads=4*1048576,spectrum_writes=4096,coefficient_reads=4*64)
    elif name=="field_palette_composite":
        d.update(background_reads=8*2048,background_writes=8*2048,palette_read=512)
    elif name=="biquad_bank4": d.update(kernel_input=b,kernel_output=b,coefficient_read=80)
    elif name=="oscillator_bank8": d.update(kernel_output=b,profile_read=96)
    elif name=="modal_bank8": d.update(kernel_output=b,parameter_event_reads=160)
    return dict(bank_bytes=sum(d.values()),breakdown=d,quanta=quanta,resident_bytes=resident,
      interpretation="Logical staging budget; lazy-zero/cache can reduce backend transactions. Hot histories/FFT scratch are SRAM.")
def one_tile(w,p,current=False):
    name=w["name"];ins,outs,objects=client_groups(name);j=w["jobs"];copies=0
    shape=field_shape(name);memory=memory_account(w,current)
    if current and shape:
        width,height,ticks,unit,_=shape
        ins=[group("initial toroidal padded source",(width+2)*(height+2)*unit)]
        j=ticks;copies=(ticks-1)*len(repad_plan(width,height,unit))
    ctrl=controls(j,objects,p);ctrl["field_repad_COPY"]=copies
    op=overhead(total(ins+outs,"operations"),sum(ctrl.values()),j,memory["quanta"],memory["bank_bytes"],p)
    work=2*w["macs"]+w["scalar_ops"];local_s=work/p["local_units_s"]
    elapsed=op["noncompute_s"]+work/p["rp_units_s"]
    return dict(variant="current_wire_composition" if current else "portable_retained_loop_lower_bound",
      support=support(name),logical_jobs=j,work_units=work,ingress=ins,egress=outs,
      control_breakdown=ctrl,memory=memory,cost=op,compute_s=work/p["rp_units_s"],
      hypothetical_total_s=elapsed,local_reference_s=local_s,hypothetical_speedup_vs_local=local_s/elapsed,
      break_even=threshold(work,local_s,op["noncompute_s"],op["wire_s"]),
      intensity=intensity_thresholds(work,op["wire_byte_times"],op["noncompute_s"],p["local_units_s"]),
      caveat="Rates are sensitivity inputs. The local reference already has the dataset. No measured speed/capacity result.")
def halo_groups(width,ticks,unit,scheme):
    if scheme=="external_read_write": return [group("row READ plus row WRITE",width*unit,ticks*8)]
    if scheme=="local_read_remote_write": return [group("local row read plus peer WRITE",width*unit,ticks*4)]
    return [group("future two-row bundle per direction",width*2*unit,ticks*2)]
def cooperative(w,p,base):
    width,height,ticks,unit,cadence=field_shape(w["name"])
    groups=halo_groups(width,ticks,unit,p["halo_scheme"])
    groups+=[group("second-half placement",width*height*unit//2),
             group("second-half snapshot return",width*height*unit//2,ticks//cadence)]
    ctrl=controls(w["jobs"],2,p);ctrl["step_synchronization"]=ticks*p["peer_sync_ops_per_step"]
    # Actual halo bytes are independent of READ+WRITE versus bundled framing.
    halo_bytes=4*width*unit*ticks
    placement_and_return=total(groups[1:],"payload_bytes")
    peer_bank_bytes=2*(halo_bytes+placement_and_return)
    peer=overhead(total(groups,"operations"),sum(ctrl.values()),w["jobs"],0,peer_bank_bytes,p,True)
    front_bank=base["memory"]["breakdown"]["client_ingress"]+base["memory"]["breakdown"]["client_egress"]
    partition_bank=base["memory"]["bank_bytes"]-front_bank
    bank_credit=0.5*partition_bank*(1/p["psram_bytes_s"]+p["extra_copy_passes"]/p["sram_copy_bytes_s"])
    # Half-credit is limited to per-step movement. Front-door and explicit peer
    # source/destination staging follow a serialized schedule.
    h=base["cost"]["noncompute_s"]-bank_credit+peer["noncompute_s"]
    wire=base["cost"]["wire_s"]+peer["wire_s"];work=base["work_units"]
    schemes={s:dict(logical_transfer_bytes=total(halo_groups(width,ticks,unit,s),"payload_bytes"),
                    slots=total(halo_groups(width,ticks,unit,s),"slots"))
             for s in ("external_read_write","local_read_remote_write","bundled_future")}
    return dict(support="portable_partition_and_future_wrapper_only",
      topology="single client enters RP-A; placement and second-half results also cross peer",
      peer_groups=groups,peer_control=ctrl,peer_cost=peer,halo_scheme=p["halo_scheme"],
      bank_schedule=dict(serial_front_door_bytes=front_bank,partitionable_step_bytes=partition_bank,
        peer_source_and_destination_bytes=peer_bank_bytes,ideal_half_step_credit_s=bank_credit),
      halo_scheme_comparison=schemes,compute_fraction=0.5,
      hypothetical_total_s=h+work/(2*p["rp_units_s"]),
      break_even=threshold(work,base["local_reference_s"],h,wire,0.5),
      caveat="Host partition equivalence is proven; no automatic halo scheduler/resident-loop wrapper is implemented. This schedule assumes ideal half-compute/half-step-memory with serialized client and peer staging; more advanced overlap is not modeled. It is not current field-wire execution or a universal latency lower bound.")
def pipeline_time(rate,a_work,b_work,stages,windows,passes,fixed):
    a=a_work/(windows*passes*rate)+stages["a_fixed_s"]
    b=b_work/(windows*passes*rate)+stages["b_fixed_s"];peer=stages["peer_s"]
    return fixed+passes*(a+peer+b+(windows-1)*max(a,peer,b))
def solve_threshold(fn,reference):
    floor=fn(float("inf"))
    if floor>=reference: return dict(finite_rate_can_win=False,required_rp_units_s=None,infinite_compute_floor_s=floor)
    low,high=0.0,1.0
    for _ in range(200):
        if fn(high)<reference: break
        high*=2
    else: raise ValueError("threshold search exceeded bound")
    for _ in range(100):
        mid=(low+high)/2
        if fn(mid)>reference: low=mid
        else: high=mid
    return dict(finite_rate_can_win=True,required_rp_units_s=high,infinite_compute_floor_s=floor)
def sdr_pipeline(w,p,base,memory_only=False):
    windows,passes=256,4
    groups=[group("raw IQ1024 window" if memory_only else "decimated FFT256 window",4096 if memory_only else 1024,windows*passes),
            group("spectrum return to entry RP",1024,passes)]
    if memory_only: groups.append(group("one-time FIR coefficients forwarded to compute RP",64))
    ctrl=controls(passes,3 if memory_only else 2,p)
    peer=overhead(total(groups,"operations"),sum(ctrl.values()),passes,0,0,p,True)
    peer_stream=overhead(groups[0]["operations"],0,0,0,0,p,True)
    peer_fixed=overhead(total(groups[1:],"operations"),sum(ctrl.values()),passes,0,0,p,True)
    a_work,b_work=(0,55_836_672) if memory_only else (37_748_736,18_087_936)
    require(a_work+b_work==base["work_units"],"SDR stage account")
    # Only reads of the resident capture enter the window pipeline. Upload,
    # result storage/readback, coefficient setup and peer control/return do not.
    stream_bank_bytes=base["memory"]["breakdown"]["capture_reads"]
    byte_cost=1/p["psram_bytes_s"]+p["extra_copy_passes"]/p["sram_copy_bytes_s"]
    stream_memory=stream_bank_bytes*byte_cost
    destination_window_bytes=2*groups[0]["payload_bytes"]
    # The base spectrum WRITE moves to B; its client READ remains at A.
    # Add only B-read/A-write handoff. In the strict split the four coefficient
    # reads in the base move to B; add one A-read/B-write forwarding pair.
    fixed_handoff_bytes=2*groups[1]["payload_bytes"]+(128 if memory_only else 0)
    extra_bank_bytes=destination_window_bytes+fixed_handoff_bytes
    fixed=base["cost"]["noncompute_s"]-stream_memory+peer_fixed["noncompute_s"]+fixed_handoff_bytes*byte_cost
    stage=dict(a_fixed_s=stream_memory/(windows*passes),b_fixed_s=destination_window_bytes*byte_cost/(windows*passes),
               peer_s=peer_stream["noncompute_s"]/(windows*passes))
    fn=lambda rate:pipeline_time(rate,a_work,b_work,stage,windows,passes,fixed)
    solved=solve_threshold(fn,base["local_reference_s"])
    solved["wire_alone_infeasible"]=base["cost"]["wire_s"]+peer["wire_s"]>=base["local_reference_s"]
    return dict(support="future_pipeline_only_FFT256_exceeds_wire_cap128",
      roles="RP-A memory/transfer; RP-B FIR+FFT+spectrum" if memory_only else "RP-A memory+FIR; RP-B FFT+spectrum",
      peer_groups=groups,
      peer_control=ctrl,peer_cost=peer,serial_bound_s=base["hypothetical_total_s"]+peer["noncompute_s"]+extra_bank_bytes*byte_cost,
      pipeline_account=dict(fixed_noncompute_s=fixed,stream_capture_read_bytes=stream_bank_bytes,
        fixed_base_bank_bytes=base["memory"]["bank_bytes"]-stream_bank_bytes,
        fixed_peer_handoff_bank_bytes=fixed_handoff_bytes,
        destination_window_write_read_bytes=destination_window_bytes,
        total_bank_bytes=base["memory"]["bank_bytes"]+extra_bank_bytes,
        peer_stream=peer_stream,peer_setup_and_return=peer_fixed,per_window_stages=stage),
      ideal_finite_pipeline_bound_s=fn(p["rp_units_s"]),
      pipeline_break_even=solved,
      stage_work_units=dict(rp_a=a_work,rp_b=b_work),windows_per_pass=windows,passes=passes,
      formula="fixed + passes*(a+p+b+(windows-1)*max(a,p,b))",
      caveat="Ideal independent DMA/compute with distinct staging buffers and ordinary bank objects. Per-window capture reads, peer data and destination WRITE+READ enter the pipeline; initial/final bank movement, peer setup/return and coefficient forwarding remain fixed. This is not an implemented FFT256/accumulation wire pipeline.")

def validate_foundry(report):
    require(report.get("schema")=="espl.compute.foundry.v1","wrong foundry schema")
    require(report.get("hardware_measured") is False,"refuse a physical result as model input")
    require(len(report["workloads"])==10,"ten workload accounts required")
    names=set()
    for w in report["workloads"]:
        require(w["name"] not in names,"duplicate workload");names.add(w["name"])
        ins,outs,_=client_groups(w["name"])
        require(total(ins,"payload_bytes")==w["logical_s3_input_bytes"],"input batch account drift")
        require(total(outs,"payload_bytes")==w["logical_s3_output_bytes"],"output batch account drift")
        require(2*w["macs"]+w["scalar_ops"]>0,"empty work account")
def reuse_account(w,p,chosen):
    name=w["name"]
    retained=not p["teardown"]
    retained_groups={"fir32_stream":1,"fir32_stereo_independent":1,"biquad_bank4":1,
      "delay_resident_512k":0,"ca_resident_64x64":1,"diffusion_resident_128x128":1,
      "field_palette_composite":2,"sdr_spool_decimate_spectrum":2,"oscillator_bank8":1,"modal_bank8":1}
    prefix=chosen["ingress"][:retained_groups[name]] if retained else []
    saved=overhead(total(prefix,"operations"),chosen["control_breakdown"]["setup"] if retained else 0,0,0,total(prefix,"payload_bytes"),p)
    boundary=overhead(0,0,0,0,0,p)
    shape=field_shape(name)
    if retained and shape and chosen["variant"]=="current_wire_composition":
        width,height,_,unit,_=shape;plan=repad_plan(width,height,unit)
        boundary=overhead(0,len(plan),0,0,2*sum(c[3] for c in plan),p)
    payload=total(chosen["ingress"]+chosen["egress"],"payload_bytes");reused=total(prefix,"payload_bytes")
    cases=[]
    for n in (1,2,4,16,64):
        factor=1.0-1.0/n if retained else 0.0
        h=chosen["cost"]["noncompute_s"]+factor*(boundary["noncompute_s"]-saved["noncompute_s"])
        wire=chosen["cost"]["wire_s"]+factor*(boundary["wire_s"]-saved["wire_s"])
        clocked=chosen["cost"]["wire_byte_times"]+factor*(boundary["wire_byte_times"]-saved["wire_byte_times"])
        cases.append(dict(full_workload_repeats=n,average_client_payload_bytes=payload-factor*reused,
          units_per_payload_byte=chosen["work_units"]/(payload-factor*reused),average_wire_byte_times=clocked,
          average_noncompute_s=h,average_total_s=h+chosen["compute_s"],
          break_even=threshold(chosen["work_units"],chosen["local_reference_s"],h,wire)))
    return dict(objects_retained_between_groups=retained,
      one_time_setup_and_ingress=saved,extra_boundary_between_groups=boundary,cases=cases,
      scope=("Same retained objects and owner session across full workload groups. Audio streams still transfer every sample; field groups add the otherwise missing inter-group repadding. No measured reuse speedup." if retained else
             "teardown=True frees objects after each group. Every group pays setup and ingress again; no retention or continuing-world boundary is credited."))
def evaluate(report,p):
    answer={}
    for w in report["workloads"]:
        name=w["name"];portable=one_tile(w,p,False)
        current=one_tile(w,p,True) if support(name)!="portable_catalogue_only" else None
        chosen=current or portable;work=portable["work_units"]
        entry=dict(support=support(name),portable_lower_bound=portable,current_wire=current,
          interpretation="Current single-job semantics where available; extended cases remain portable prototypes.",
          independent_tiles=dict(single_dataset_s=chosen["hypothetical_total_s"],
             two_independent_datasets_parallel_bound_s=chosen["hypothetical_total_s"],
             serial_two_dataset_bound_s=2*chosen["hypothetical_total_s"],
             same_dataset_latency_credit=1.0,
             assumptions="Two separate client links/datasets and independent resources. Not a measured 2x result."),
          compute_data_ratio=work/(w["logical_s3_input_bytes"]+w["logical_s3_output_bytes"]))
        entry["resident_reuse_account"]=reuse_account(w,p,chosen)
        entry["resident_reuse"]=entry["resident_reuse_account"]["cases"]
        bank=chosen["memory"]["bank_bytes"]
        entry["locality_sensitivity"]=dict(staged_bank_bytes=bank,
          logical_kernel_state_read_bytes=w["logical_kernel_state_reads"],
          logical_kernel_state_write_bytes=w["logical_kernel_state_writes"],
          logical_kernel_state_access_bytes=w["logical_kernel_state_reads"]+w["logical_kernel_state_writes"],
          already_staged_delay_ring_bytes=sum(chosen["memory"]["breakdown"].get(k,0) for k in ("ring_reads","ring_writes")),
          incremental_uncached_bank_bytes=None,
          warning="Logical state-access counts describe the kernels, not additional bus traffic. Persistent ring/world movement already appears in staged_bank_bytes; other state may live in SRAM. Without a placement/cache model no incremental uncached cost is inferred or added.")
        if field_shape(name): entry["cooperative_partition"]=cooperative(w,p,portable)
        if name=="sdr_spool_decimate_spectrum":
            entry["memory_compute_split"]=sdr_pipeline(w,p,portable)
            entry["strict_memory_compute_split"]=sdr_pipeline(w,p,portable,True)
        answer[name]=entry
    return answer
def selected(entry): return entry["current_wire"] or entry["portable_lower_bound"]
def model(report,p):
    validate_foundry(report);workloads=evaluate(report,p)
    pairs=[]
    for a,b in (("fir32_stream","delay_resident_512k"),("ca_resident_64x64","sdr_spool_decimate_spectrum")):
        ta,tb=selected(workloads[a])["hypothetical_total_s"],selected(workloads[b])["hypothetical_total_s"]
        pairs.append(dict(workloads=[a,b],two_independent_link_makespan_bound_s=max(ta,tb),
          deliberately_serialized_one_tile_s=ta+tb,
          gain_over_serial_schedule=(ta+tb)/max(ta,tb),
          support=[workloads[a]["support"],workloads[b]["support"]],
          caveat="Conditional schedule comparison, not a benchmark of an optimized one-RP or S3 implementation."))
    sensitivity=[]
    changes=[dict(worker_bit_rate=r,peer_bit_rate=r) for r in (1e6,5e6,10e6)]
    changes += [dict(extra_copy_passes=v) for v in (0.0,2.0)]
    changes += [dict(fifo_ahead=1),dict(rr_other_jobs=3)]
    changes += [dict(psram_bytes_s=16e6),dict(local_units_s=5e6),
                dict(worker_bit_rate=10e6,peer_bit_rate=10e6,psram_bytes_s=16e6)]
    for change in changes:
        q=params({**p,**change});values=evaluate(report,q)
        sensitivity.append(dict(overrides=change,results={n:dict(
            total_s=selected(e)["hypothetical_total_s"],
            wire_alone_infeasible=selected(e)["break_even"]["wire_alone_infeasible"],
            finite_rate_can_win=selected(e)["break_even"]["finite_rate_can_win"],
            required_rate_factor=selected(e)["break_even"]["required_factor_over_local"])
            for n,e in values.items()}))
    raw=Path(__file__).read_bytes()
    return dict(schema="espl.compute.cost_model.v1",evidence="arithmetic_sensitivity_only",
      hardware_measured=False,qualified_clock_hz=None,measured_kernel_rates=None,
      source_git_blob=hashlib.sha1(b"blob "+str(len(raw)).encode()+b"\0"+raw).hexdigest(),
      source_sha256=hashlib.sha256(raw).hexdigest(),service_source_ref=SOURCE_REF,
      parameters=p,parameter_status="All rates and microsecond costs are hypothetical sensitivity examples",
      contract=dict(slot_bytes=SLOT,payload_bytes=BLOCK,slots_per_operation=2,
        full_duplex_not_double_counted=True,peer_ack_edges_per_slot=1,service_tickets=4,
        one_ticket_per_owner=True,sample_quantum=240,wire_fft_max=128,portable_fft_max=1024,
        foundry_fft_points=256,minimum_job_control=["SUBMIT","terminal POLL","RELEASE"]),
      buffers=dict(pairs_per_link=2,tx_rx_payload_bytes_per_pair=2048,
        payload_pool_bytes_per_link=4096,payload_pool_bytes_per_RP_with_three_links=12288,
        excluded="descriptor metadata, job states, stacks, kernel staging and linked code"),
      support_notes=["FIR/delay state and CRC are implemented wire jobs.",
        "CA/diffusion are one step with dense output; current composition includes FR_COPY repadding.",
        "FR_COPY allows same-object copies <=960B; CM_COPY does not allow source==destination.",
        "SDR FFT256 and biquad/modal/oscillator/graphics chains are portable prototypes, not current wire jobs.",
        "Voice/profile bytes are logical envelopes. Never transmit native C struct padding."],
      workloads=workloads,heterogeneous_independent_pairs=pairs,sensitivity=sensitivity)
def selfcheck(report):
    checks=0
    def check(ok,label):
        nonlocal checks
        checks+=1;require(ok,label)
    for n,want in ((0,0),(1,1),(960,1),(961,2),(1024,2)):
        check(ceildiv(n)==want,"fragment boundary")
    check(group("separate",512,32)["operations"]==32,"preserve audio job boundaries")
    check(ceildiv(512*32)==18,"aggregate is a distinct lower bound")
    check(group("snapshots",4096,8)["operations"]==40,"snapshot tails")
    check(group("graphics",2048,8)["operations"]==24,"frame tails")
    p=params()
    z={**p,"worker_bit_rate":1e6,"peer_bit_rate":1e6,"turnaround_us":0.0,"frame_cpu_us":0.0}
    a=overhead(1,0,0,0,0,z)
    check(abs(a["wire_s"]-0.016384)<1e-12,"full duplex wire not doubled")
    b=overhead(1,0,0,0,0,z,True)
    check(abs(b["wire_s"]-0.016386)<1e-12,"peer ACK clocks")
    check(threshold(100,1.0,.25,.1)["required_rp_units_s"]==100/.75,"threshold equation")
    check(not threshold(100,1.0,1.0,1.0)["finite_rate_can_win"],"infinite compute cannot beat wire")
    check(not threshold(100,1.0,1.1,.2)["finite_rate_can_win"],"memory/queue overhead infeasible")
    density=intensity_thresholds(200,10,.5,100)
    check(density["work_units_per_clocked_byte"]==20,"clocked byte intensity")
    check(density["infinite_compute_required_units_per_clocked_byte"]==5,"infinite kernel intensity floor")
    check(density["finite_kernel_speedup_thresholds"][0]["required_units_per_clocked_byte"]==10,"2x kernel intensity threshold")
    check(pipeline_time(1,0,0,dict(a_fixed_s=3,b_fixed_s=2,peer_s=5),4,2,7)==57,"finite pipeline fill and drain")
    for bad in ({"fifo_ahead":2},{"rr_other_jobs":4},{"worker_bit_rate":0},{"rp_units_s":float("nan")}):
        failed=False
        try: params(bad)
        except ValueError: failed=True
        check(failed,"reject infeasible configuration")
    for w,h,u in ((1,1,1),(3,4,1),(64,64,1),(128,128,2)):
        dense=bytes((i*37+5)&255 for i in range(w*h*u));padded=bytearray((w+2)*(h+2)*u)
        plan=repad_plan(w,h,u)
        for kind,src,dst,n in plan:
            origin=dense if kind=="dense" else padded
            padded[dst:dst+n]=bytes(origin[src:src+n])
            check(n<=960,"bounded COPY")
        expected=b"".join(dense[(((y-1)%h)*w+(x-1)%w)*u:(((y-1)%h)*w+(x-1)%w)*u+u]
                           for y in range(h+2) for x in range(w+2))
        check(bytes(padded)==expected,"toroidal copy plan including corners")
    check(len(repad_plan(64,64,1))==194,"CA row/edge/corner operation count")
    check(194*127==24638,"CA transition count")
    check(24638*2048==50458624,"CA copy-control wire byte-times")
    check(total(halo_groups(64,1,1,"external_read_write"),"slots")==16,"external halo")
    check(total(halo_groups(64,1,1,"local_read_remote_write"),"slots")==8,"local read saves wire")
    check(total(halo_groups(64,1,1,"bundled_future"),"slots")==4,"future bundle bound")
    validate_foundry(report)
    values=evaluate(report,p)
    for name,e in values.items():
        current=selected(e)
        check(e["independent_tiles"]["single_dataset_s"]==current["hypothetical_total_s"],"no false independent latency speedup")
        check(current["hypothetical_total_s"]>=current["cost"]["wire_s"],"nonnegative complete time")
        check(e["resident_reuse"][-1]["average_client_payload_bytes"]<=e["resident_reuse"][0]["average_client_payload_bytes"],"reuse monotonicity")
    s=values["sdr_spool_decimate_spectrum"]["memory_compute_split"]
    check(values["fir32_stream"]["current_wire"]["memory"]["bank_bytes"]==80704,"FIR serialized state accounting")
    check(values["delay_resident_512k"]["current_wire"]["memory"]["quanta"]==4098,"delay quantum accounting")
    check(values["delay_resident_512k"]["current_wire"]["memory"]["bank_bytes"]==6392880,"delay header/checkpoint accounting")
    check(values["ca_resident_64x64"]["current_wire"]["memory"]["bank_bytes"]==3289852,"current CA row and copy traffic")
    check(values["diffusion_resident_128x128"]["current_wire"]["memory"]["bank_bytes"]==12845048,"current diffusion row and copy traffic")
    check(s["peer_cost"]["data_operations"]==2056,"FFT window boundaries in peer framing")
    strict=values["sdr_spool_decimate_spectrum"]["strict_memory_compute_split"]
    check(strict["peer_cost"]["data_operations"]==5129,"raw IQ window framing plus coefficient forwarding")
    check(strict["peer_control"]["setup"]==5,"strict split allocates window coefficients and spectrum objects")
    check(strict["stage_work_units"]["rp_a"]==0,"memory-only RP has no kernel allocation")
    check(strict["ideal_finite_pipeline_bound_s"]<=strict["serial_bound_s"]+1e-9,"memory-compute overlap bound")
    for split in (s,strict):
        account=split["pipeline_account"]
        check(account["stream_capture_read_bytes"]==4194304,"only resident capture reads enter pipeline")
        check(account["fixed_base_bank_bytes"]==1057088,"initial/final and coefficient bank movement stays fixed")
        check(account["peer_setup_and_return"]["data_operations"]>=8,"spectrum returns stay outside window overlap")
        check(abs(account["peer_stream"]["noncompute_s"]+account["peer_setup_and_return"]["noncompute_s"]-split["peer_cost"]["noncompute_s"])<1e-9,"peer time conserved across fixed/stream split")
    check(s["pipeline_account"]["destination_window_write_read_bytes"]==2097152,"decimated windows are materialized and read on B")
    check(strict["pipeline_account"]["destination_window_write_read_bytes"]==8388608,"raw windows are materialized and read on B")
    check(s["pipeline_account"]["fixed_peer_handoff_bank_bytes"]==8192,"spectrum return adds only B-read and A-write")
    check(strict["pipeline_account"]["fixed_peer_handoff_bank_bytes"]==8320,"strict coefficient forwarding adds only A-read and B-write")
    for name,front,steps,peer_bytes in (("ca_resident_64x64",36864,1048576,102400),("diffusion_resident_128x128",98304,4194304,229376)):
        partition=values[name]["cooperative_partition"]["bank_schedule"]
        check(partition["serial_front_door_bytes"]==front,"client entry and return get no half-memory credit")
        check(partition["partitionable_step_bytes"]==steps,"only field-step bank movement is partitioned")
        check(partition["peer_source_and_destination_bytes"]==peer_bytes,"peer halo placement and return require endpoint staging")
    check(values["ca_resident_64x64"]["resident_reuse_account"]["extra_boundary_between_groups"]["control_operations"]==194,"carry world between reuse groups")
    check(values["sdr_spool_decimate_spectrum"]["resident_reuse"][-1]["break_even"]["finite_rate_can_win"],"resident capture changes break-even under example")
    check(values["delay_resident_512k"]["resident_reuse"][-1]["average_client_payload_bytes"]==2098176,"audio stream input is never amortized away")
    freed=evaluate(report,params({"teardown":True}))
    for name,e in freed.items():
        c=selected(e);account=e["resident_reuse_account"]
        check(not account["objects_retained_between_groups"],"FREE disables retained-state model")
        check(account["one_time_setup_and_ingress"]["noncompute_s"]==0,"FREE prevents amortized setup credit")
        check(account["extra_boundary_between_groups"]["control_operations"]==0,"fresh worlds have no carried-state boundary")
        for repeat in e["resident_reuse"]:
            check(repeat["average_total_s"]==c["hypothetical_total_s"],"FREE pays complete schedule each group")
            check(repeat["average_client_payload_bytes"]==total(c["ingress"]+c["egress"],"payload_bytes"),"FREE requires full ingress each group")
    locality=values["delay_resident_512k"]["locality_sensitivity"]
    check(locality["already_staged_delay_ring_bytes"]==locality["logical_kernel_state_access_bytes"],"delay ring state accesses are already budgeted")
    check(locality["incremental_uncached_bank_bytes"] is None,"no unsubstantiated additive locality estimate")
    check("extra_logical_accesses_if_hot_state_were_uncached_psram" not in locality,"remove misleading extra-traffic label")
    check(s["ideal_finite_pipeline_bound_s"]<=s["serial_bound_s"]+1e-9,"overlap bound")
    check(not values["ca_resident_64x64"]["current_wire"]["break_even"]["finite_rate_can_win"],"current copy composition rejected in example")
    return dict(passed=True,arithmetic_checks=checks,hardware_measured=False)
def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--foundry",type=Path,default=Path(__file__).parent/"evidence"/"foundry.json")
    parser.add_argument("--parameters",type=Path,help="JSON overrides; all defaults are sensitivity examples")
    parser.add_argument("--output",type=Path)
    parser.add_argument("--self-test",action="store_true")
    args=parser.parse_args();report=json.loads(args.foundry.read_text(encoding="utf-8"))
    verdict=selfcheck(report)
    if args.self_test and args.output is None:
        print(json.dumps(verdict,sort_keys=True));return
    p=params(json.loads(args.parameters.read_text(encoding="utf-8")) if args.parameters else None)
    result=model(report,p);result["selfcheck"]=verdict
    text=json.dumps(result,indent=2,allow_nan=False)+"\n"
    if args.output:
        args.output.parent.mkdir(parents=True,exist_ok=True);args.output.write_text(text,encoding="utf-8")
        print(json.dumps(dict(output=str(args.output),selfcheck=verdict,hardware_measured=False),sort_keys=True))
    else: print(text,end="")
if __name__=="__main__": main()
