"""Offline resident lab report, independent scalar oracles and synthetic scheduling.
Python 3 standard library only. All timings are native host or explicit model units.
"""
from __future__ import annotations
import argparse
import html
import json
import math
from pathlib import Path
import struct
import subprocess
import time
import wave
import zlib

def read_json(path):
    return json.loads(path.read_text(encoding="utf-8"))

def write_json(path, value):
    path.write_text(json.dumps(value, indent=2, sort_keys=True) + "\n", encoding="utf-8")

def q15(v):
    return (v+16384)//32768 if v >= 0 else -((-v+16384)//32768)

def sat(v):
    return min(32767, max(-32768, v))

def seed(i):
    v = (i+1) & 0xffffffff
    v = (v ^ (v << 13)) & 0xffffffff
    v ^= v >> 17
    return (v ^ (v << 5)) & 0xffffffff

def advance(values, w, h, steps, boundary, diff):
    values = list(values)
    def index(x,y):
        if 0 <= x < w and 0 <= y < h:
            return values[y*w+x]
        if boundary == 0:
            return 0
        if boundary == 1:
            return values[(y % h)*w+x % w]
        return values[min(h-1,max(0,y))*w+min(w-1,max(0,x))]
    for _ in range(steps):
        dest = [0]*(w*h)
        for y in range(h):
            for x in range(w):
                c = values[y*w+x]
                if diff:
                    lap = index(x-1,y)+index(x+1,y)+index(x,y-1)+index(x,y+1)-4*c
                    dest[y*w+x] = c + (lap//8 if lap >= 0 else -((-lap)//8))
                else:
                    n = sum(index(x+dx,y+dy)!=0 for dy in (-1,0,1) for dx in (-1,0,1) if dx or dy)
                    dest[y*w+x] = int(n == 3 or (n == 2 and c != 0))
        values = dest
    return values

def world_values(path, size, unit):
    raw = path.read_bytes()
    if len(raw) != size*unit:
        raise ValueError("world length")
    return list(raw) if unit == 1 else list(struct.unpack("<"+"H"*size, raw))

def world_oracle(root, report):
    w,h,steps,unit,boundary = (report[k] for k in ("width","height","steps","element_bytes","boundary"))
    initial = world_values(root/"world-in.raw", w*h, unit)
    final = world_values(root/"world-out.raw", w*h, unit)
    expected = advance(initial,w,h,steps,boundary,unit == 2)
    if final != expected:
        raise ValueError("independent world mismatch")
    crc = f"{zlib.crc32((root/'world-out.raw').read_bytes()):08x}"
    if crc != report["final_crc32"]:
        raise ValueError("world CRC")
    return {"cells":w*h,"generations":steps,"exact":True,"crc32":crc}

def shared_client_oracle():
    world = [int(seed(i)%7<2) for i in range(4096)]
    crcs = []
    for _ in range(2):
        world = advance(world,64,64,8,1,False)
        crcs.append(f"{zlib.crc32(bytes(world)):08x}")
    if crcs != ["7c92d0f5","a045b652"]:
        raise ValueError("resident target fixture oracle")
    return crcs

def audio_oracle(root):
    source = struct.unpack("<48000h",(root/"audio-in.pcm").read_bytes())
    output = struct.unpack("<24000h",(root/"audio-out.pcm").read_bytes())
    ring = [0]*1200
    for j,actual in enumerate(output):
        i = 2*j+1
        x = sat(q15(sum(source[i-k]*4096 for k in range(8) if i>=k)))
        old = ring[j%1200]
        ring[j%1200] = sat(x+q15(old*16384))
        want = sat(q15(x*(32768-11469)+old*11469))
        if actual != want:
            raise ValueError(f"audio mismatch {j}")
    with wave.open(str(root/"audio.wav"),"wb") as f:
        f.setparams((1,2,24000,0,"NONE","not compressed"))
        f.writeframes((root/"audio-out.pcm").read_bytes())
    return {"exact":True,"samples":len(output),"peak":max(map(abs,output))}

def spectrum_oracle(root):
    iq = struct.unpack("<2048f",(root/"iq.f32").read_bytes())
    window = struct.unpack("<256f",(root/"window.f32").read_bytes())
    bins = struct.unpack("<256f",(root/"spectrum.f32").read_bytes())
    bands = struct.unpack("<16f",(root/"bands.f32").read_bytes())
    expected = []
    for k in range(256):
        twiddle = [complex(math.cos(-2*math.pi*k*i/256),math.sin(-2*math.pi*k*i/256)) for i in range(256)]
        power = 0.0
        for frame in range(4):
            s = sum(complex(iq[2*(256*frame+i)],iq[2*(256*frame+i)+1])*window[i]*twiddle[i] for i in range(256))
            power += abs(s)**2/(256**2*4)
        expected.append(power)
    err = max(abs(a-b) for a,b in zip(expected,bins))
    banderr = max(abs(sum(expected[16*k:16*k+16])-bands[k]) for k in range(16))
    if err>=3e-6 or banderr>=1e-5:
        raise ValueError("spectrum mismatch")
    return {"max_bin_error":err,"max_band_error":banderr,"peak_bins":sorted(range(256),key=lambda k:bins[k],reverse=True)[:8]}

def png(root, name, values, w, h, diff):
    # Native numerical image, nearest-neighbour display by HTML.
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        for x in range(w):
            v = values[y*w+x]
            if diff:
                u = v*255//65535
                raw.extend((u//3, min(255,u*2), 255-u//2))
            else:
                raw.extend((95,230,195) if v else (12,22,32))
    def chunk(kind,data):
        return struct.pack(">I",len(data))+kind+data+struct.pack(">I",zlib.crc32(kind+data))
    data = b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">IIBBBBB",w,h,8,2,0,0,0))+chunk(b"IDAT",zlib.compress(raw,9))+chunk(b"IEND",b"")
    (root/name).write_bytes(data)

def synth_oracle(root):
    config=(root/"synth-config.bin").read_bytes()
    state=(root/"synth-state.bin").read_bytes()
    magic,voices,reserved,ring_size,cursor,feedback,wet,res2=struct.unpack_from("<IHHIIHHI",config)
    if (magic,voices,reserved,ring_size,cursor,feedback,wet,res2)!=(0x32595352,3,0,1733,0,16384,14746,0):
        raise ValueError("synth config")
    pcm=struct.unpack("<24000h",(root/"synth.pcm").read_bytes())
    configs=[struct.unpack_from("<IIhH",config,24+12*i) for i in range(voices)]
    ring=[0]*ring_size
    maxerr=0
    for i,actual in enumerate(pcm):
        raw=sum(amp*math.sin(2*math.pi*((phase+inc*i)&0xffffffff)/2**32) for phase,inc,amp,_ in configs)
        x=math.floor(raw+0.5) if raw>=0 else math.ceil(raw-0.5)
        old=ring[i%ring_size]
        ring[i%ring_size]=sat(x+q15(old*feedback))
        expected=sat(q15(x*(32768-wet)+old*wet))
        maxerr=max(maxerr,abs(actual-expected))
    if maxerr>8 or struct.unpack_from("<I",state,12)[0]!=len(pcm)%ring_size:
        raise ValueError("synth numerical/phase mismatch")
    for i,(phase,inc,amp,_) in enumerate(configs):
        if struct.unpack_from("<I",state,24+12*i)[0]!=(phase+inc*len(pcm))&0xffffffff:
            raise ValueError("synth phase")
    with wave.open(str(root/"synth.wav"),"wb") as f:
        f.setparams((1,2,24000,0,"NONE","not compressed"))
        f.writeframes((root/"synth.pcm").read_bytes())
    return {"samples":len(pcm),"max_ideal_sine_error_samples":maxerr,"phase_continuity":True}

def observation_oracle(root, report):
    w,h,unit=(report[k] for k in ("width","height","element_bytes"))
    meta=read_json(root/"observation.json")
    ow,oh=meta["width"],meta["height"]
    values=world_values(root/"world-out.raw",w*h,unit)
    sums=[0]*(ow*oh);counts=[0]*(ow*oh)
    for i,value in enumerate(values):
        j=(i//w*oh//h)*ow+(i%w*ow//w)
        sums[j]+=value if unit==2 else int(value!=0)
        counts[j]+=1
    scale=65535 if unit==2 else 1
    expected=bytes((255*v+n*scale//2)//(n*scale) for v,n in zip(sums,counts))
    if expected!=(root/"world-preview.raw").read_bytes() or sum(sums)!=meta["aggregate"]:
        raise ValueError("compact observation mismatch")
    png(root,"world-preview.png",[v*257 for v in expected],ow,oh,True)
    return meta

def scheduling(report):
    """Discrete deterministic model. Duration in model ticks, not target seconds.
    Transfers are charged to assigned tile; no unqualified peer link assumptions.
    Dataset occupancy is a reservation model, not measured concurrent PSRAM usage.
    """
    w = report["world"]["modes"][2]["metrics"]["quanta"]
    sp = report["spectrum"]["metrics"]["quanta"]
    au = report["audio"]["metrics"]["quanta"]
    specs = [
        {"kind":"world","footprint":49152,"state":16384,"units":w,"stream":0,"result":4},
        {"kind":"spectrum","footprint":65536,"state":1032,"units":max(1,sp)*16,"stream":8192,"result":64},
        {"kind":"audio","footprint":196608,"state":2540,"units":au,"stream":96000,"result":48000},
    ]
    jobs = []
    for i in range(48):
        d = (i*5+i//7)%9
        j = dict(specs[d%3])
        j.update(id=i,dataset=d,arrival=i*18)
        jobs.append(j)
    outputs = []
    for bandwidth in (128,512,2048):
        for policy in ("fixed","round_robin","least_backlogged","data_local","cost_informed","one_tile"):
            count = 1 if policy=="one_tile" else 2
            available = [0]*count
            busy = [0]*count
            used = [0]*count
            capacities = [1024*1024]*count
            location,ready = {},{}
            migration=initial=stream=result=0
            rows=[]
            began=time.perf_counter_ns()
            for j in jobs:
                d=j["dataset"]
                old=location.get(d)
                candidates=[t for t in range(count) if t==old or used[t]+j["footprint"]<=capacities[t]]
                if not candidates:
                    raise ValueError("model capacity infeasible")
                def cost(t):
                    moved = j["state"] if old != t else 0
                    begin = max(j["arrival"],ready.get(d,0),available[t])
                    transfer = math.ceil((moved+j["stream"]+j["result"])/bandwidth)
                    return begin+j["units"]+transfer
                if policy=="fixed":
                    preferred=d%count
                elif policy=="round_robin":
                    preferred=j["id"]%count
                elif policy=="data_local" and old is not None:
                    preferred=old
                elif policy=="cost_informed":
                    preferred=min(candidates,key=lambda t:(cost(t),t))
                else:
                    preferred=min(candidates,key=lambda t:(available[t],t))
                tile=preferred if preferred in candidates else min(candidates,key=lambda t:(cost(t),t))
                moved=j["state"] if old!=tile else 0
                if old is None:
                    initial+=moved
                elif old!=tile:
                    migration+=moved
                    used[old]-=j["footprint"]
                if old!=tile:
                    used[tile]+=j["footprint"]
                if not 0<=used[tile]<=capacities[tile]:
                    raise ValueError("reservation overflow")
                start=max(j["arrival"],ready.get(d,0),available[tile])
                transfer=math.ceil((moved+j["stream"]+j["result"])/bandwidth)
                finish=start+j["units"]+transfer
                available[tile]=ready[d]=finish
                location[d]=tile
                busy[tile]+=j["units"]+transfer
                stream+=j["stream"]
                result+=j["result"]
                rows.append(dict(job=j["id"],dataset=d,tile=tile,arrival=j["arrival"],start=start,finish=finish,transfer_ticks=transfer,moved_state_bytes=moved))
            elapsed=time.perf_counter_ns()-began
            makespan=max(available)
            outputs.append(dict(policy=policy,tiles=count,bandwidth_model_bytes_per_tick=bandwidth,makespan_ticks=makespan,
                mean_wait_ticks=sum(r["start"]-r["arrival"] for r in rows)/len(rows),initial_state_bytes=initial,
                migration_bytes=migration,stream_bytes=stream,result_bytes=result,utilisation=sum(busy)/(count*makespan),
                model_host_time_ns=elapsed,assignments=rows))
    return {"scope":"synthetic queue/transfer model; not physical throughput; reservation-level capacity accounting",
        "inputs":jobs,"runs":outputs,"assumptions":{"tile_capacity_bytes":1048576,"compute_ticks":"world and audio native quanta, spectrum quanta*16; arbitrary weights","transfer":"charged to assigned tile; host-mediated state migration, no measured peer bandwidth"}}

def render(root, report, oracle, sched):
    w=report["world"]; area=w["width"]*w["height"]; unit=w["element_bytes"]
    png(root,"world-in.png",world_values(root/"world-in.raw",area,unit),w["width"],w["height"],unit==2)
    png(root,"world-out.png",world_values(root/"world-out.raw",area,unit),w["width"],w["height"],unit==2)
    rows=[]
    for m in w["modes"]:
        x=m["metrics"]
        rows.append(f"<tr><td>{html.escape(m['name'])}</td><td>{x['jobs']:,}</td><td>{x['host_upload_payload_bytes']+x['host_download_payload_bytes']:,}</td><td>{x['rpc_slots']:,}</td><td>{x['bank_read_bytes']+x['bank_write_bytes']:,}</td><td>{x['host_clock_seconds']:.4f}</td></tr>")
    content=f"""<!doctype html><html lang="en"><meta charset="utf-8"><title>ESPLUSTER Resident Compute 002</title>
<style>body{{background:#101922;color:#e7f1f6;font:16px system-ui;margin:36px auto;max-width:1060px;padding:0 18px}}h1,h2{{font-weight:600}}small,p{{color:#bacbd4}}table{{border-collapse:collapse;width:100%;font-size:14px}}td,th{{padding:9px;text-align:right;border-bottom:1px solid #34505e}}td:first-child,th:first-child{{text-align:left}}img{{width:min(42vw,400px);image-rendering:pixelated;border:1px solid #34505e}}.pair{{display:flex;gap:20px;flex-wrap:wrap}}figure{{margin:0}}figcaption{{color:#bacbd4}}svg{{width:100%;background:#162631}}a{{color:#8be2dc}}code{{color:#8be2dc}}</style>
<h1>ESPLUSTER / Resident Compute 002</h1><p>Draft/HOLD · native encoded RPC laboratory · physical qualification NOT RUN</p>
<h2>Resident world</h2><p>{w['width']} × {w['height']}, {w['steps']} generations, boundary {w['boundary']}; final CRC {w['final_crc32']}; independent exact parity.</p>
<div class="pair"><figure><img src="world-in.png"><figcaption>Uploaded initial world</figcaption></figure><figure><img src="world-out.png"><figcaption>Committed final generation</figcaption></figure></div>
<p>Compact resident observation: <a href="world-preview.png">32×32 (or smaller) field</a> · {oracle["observation"]["bytes"]} payload bytes, aggregate {oracle["observation"]["aggregate"]}.</p>
<h2>Complete cost comparison</h2><table><tr><th>Execution mode</th><th>Jobs</th><th>Host payload bytes</th><th>Synthetic slots</th><th>Checked bank bytes</th><th>Host clock s</th></tr>{''.join(rows)}</table><p>Every mode includes final readback for parity. CRC-only slot counts appear in report.json before retirement. No physical speed estimate.</p>"""
    if "spectrum" in report:
        bins=struct.unpack("<256f",(root/"spectrum.f32").read_bytes())
        peak=max(bins) or 1
        points=" ".join(f"{i*3.5+12:.2f},{160-140*max(0,v)/peak:.3f}" for i,v in enumerate(bins))
        content+=f"""<h2>Resident FFT256</h2><p>Four complex frames, periodic Hann, cumulative mean power. Independent DFT maximum bin error {oracle['spectrum']['max_bin_error']:.3g}.</p>
<svg viewBox="0 0 920 180" role="img" aria-label="Mean spectrum, bins 0 through 255"><path d="M12 160 H905" stroke="#58717c"/><polyline fill="none" stroke="#65decb" stroke-width="2" points="{points}"/><text x="12" y="175" fill="#cbdbe3" font-size="11">0</text><text x="890" y="175" fill="#cbdbe3" font-size="11">255</text></svg>
<h2>Resident audio chain</h2><p>Original generated excitation, persistent Q15 FIR decimation followed by feedback delay. 24 kHz output; all 24,000 PCM samples independently verified.</p><audio controls src="audio.wav"></audio>
<h2>Resident synthesis</h2><p>Three resident oscillators and feedback delay execute as one static graph; no PCM input upload. Persistent phases are verified; maximum ideal-sine error {oracle["synthesis"]["max_ideal_sine_error_samples"]} PCM units.</p><audio controls src="synth.wav"></audio>
<h2>Independent tile scheduling</h2><p>Synthetic model at 512 bytes/model tick. The interleaved native tile test is separate; this table is not a hardware speed measurement.</p><table><tr><th>Policy</th><th>Model ticks</th><th>Mean wait</th><th>Migration bytes</th><th>Utilisation</th></tr>"""
        for s in sched["runs"]:
            if s["bandwidth_model_bytes_per_tick"]==512:
                content+=f"<tr><td>{s['policy']}</td><td>{s['makespan_ticks']:,}</td><td>{s['mean_wait_ticks']:.1f}</td><td>{s['migration_bytes']:,}</td><td>{s['utilisation']:.1%}</td></tr>"
        content+="</table>"
    content+='<p>Raw evidence: <a href="report.json">native report</a> · <a href="oracles.json">numerical witnesses</a>'
    if sched:
        content+=' · <a href="scheduling.json">all model assignments</a>'
    content+='</p></html>'
    (root/"index.html").write_text(content,encoding="utf-8")

def evaluate(exe, root, world=None):
    root.mkdir(parents=True,exist_ok=True)
    args=["demo",str(root)] if world is None else ["world",*map(str,world),str(root)]
    begin=time.perf_counter()
    subprocess.run([str(exe),*args],check=True)
    report=read_json(root/"report.json")
    oracle={"world":world_oracle(root,report["world"]),"observation":observation_oracle(root,report["world"]),"shared_client_crcs":shared_client_oracle(),"native_subprocess_elapsed_s":time.perf_counter()-begin}
    sched=None
    if "audio" in report:
        oracle["audio"]=audio_oracle(root)
        oracle["spectrum"]=spectrum_oracle(root)
        oracle["synthesis"]=synth_oracle(root)
        sched=scheduling(report)
        write_json(root/"scheduling.json",sched)
    write_json(root/"oracles.json",oracle)
    render(root,report,oracle,sched)
    return report,oracle

def benchmark(exe, root):
    rows=[]
    for w,h,steps,boundary,kind in [(64,64,16,1,"ca"),(128,128,16,1,"ca"),(256,256,4,1,"ca"),(128,128,8,2,"diff")]:
        for iteration in range(4):
            out=root/f"{kind}-{w}x{h}-{steps}-{iteration}"
            out.mkdir(parents=True,exist_ok=True)
            began=time.perf_counter()
            subprocess.run([str(exe),"world",str(w),str(h),str(steps),str(boundary),kind,str(out)],check=True)
            elapsed=time.perf_counter()-began
            r=read_json(out/"report.json")["world"]
            if not r["exact_parity"]:
                raise ValueError("benchmark parity")
            rows.append({"width":w,"height":h,"steps":steps,"kind":kind,"boundary":boundary,"iteration":iteration,"warmup":iteration==0,
                "native_process_wall_s":elapsed,"final_crc32":r["final_crc32"],"modes":r["modes"]})
            # Raw outputs are retained for every run, allowing exact replay comparison.
    write_json(root/"benchmark.json",{"scope":"native execution; whole-process wall and C clock, not physical timing","warmup":"first repetition per workload excluded from comparisons","observations":rows})
    return rows

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--exe",type=Path,required=True)
    p.add_argument("--output",type=Path,required=True)
    p.add_argument("--world",nargs=5,metavar=("WIDTH","HEIGHT","STEPS","BOUNDARY","RULE"))
    p.add_argument("--benchmark",action="store_true")
    args=p.parse_args()
    evaluate(args.exe.resolve(),args.output.resolve(),args.world)
    if args.benchmark:
        benchmark(args.exe.resolve(),args.output.resolve()/"benchmarks")

if __name__=="__main__":
    main()
