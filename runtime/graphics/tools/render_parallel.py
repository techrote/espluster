#!/usr/bin/env python3
"""Real host subprocess frame rendering; never a model of target speedup.

Independent modulo frame jobs use the unmodified pinned scalar renderer's
capture adapter. Publication requires every frame and exact reference equality.
"""
from __future__ import annotations
import argparse, concurrent.futures, csv, hashlib, json, pathlib, platform, shutil, subprocess, time

def digest(path):return hashlib.sha256(path.read_bytes()).hexdigest()
def run_worker(executable,out,motion,seconds,fps,index,workers,timeout):
    start=time.perf_counter_ns()
    command=[str(executable),motion,str(seconds),str(fps),str(out),str(index),str(workers)]
    p=subprocess.run(command,capture_output=True,text=True,timeout=timeout)
    if p.returncode:raise RuntimeError(f'worker {index} failed {p.returncode}: {p.stderr[-2000:]}')
    return {'worker':index,'elapsed_ns':time.perf_counter_ns()-start,'command':command,'folder':out,'stdout':p.stdout}

def assemble(results,count,reference=None):
    frames={};palette=None
    for result in results:
        folder=result['folder'];p=digest(folder/'palette.rgb565')
        if palette is not None and p!=palette:raise ValueError('workers disagree on palette')
        palette=p
        for row in csv.DictReader((folder/'frames.csv').open(newline='')):
            i=int(row['frame']);path=folder/f'{i}.rgb565'
            if i<0 or i>=count or i in frames:raise ValueError('invalid or duplicate result')
            if path.stat().st_size!=153600 or row['native_samples']!='76800' or row['body_clear']!='1':
                raise ValueError('incomplete native frame or invalid camera pose')
            record={'index':i,'sha256':digest(path),'palette_sha256':p,'timestamp_us':int(row['timestamp_us']),
                    'camera':[row[x] for x in ('x','feet','z','heading','pitch')],
                    'scene_hash':row['scene_hash'],'render_us_host':float(row['render_us']),'worker':result['worker']}
            if reference is not None:
                for key in ('sha256','palette_sha256','timestamp_us','camera','scene_hash'):
                    if record[key]!=reference[i][key]:raise ValueError(f'frame {i} differs: {key}')
            frames[i]=record
    if set(frames)!=set(range(count)):raise ValueError('sequence has missing frame(s)')
    return [frames[i] for i in range(count)]

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--capture',type=pathlib.Path,required=True)
    p.add_argument('--scene',required=True);p.add_argument('--motion',default='curve');p.add_argument('--seconds',type=int,choices=[1,2,3,5],default=1)
    p.add_argument('--fps',type=int,choices=[20,30,60],default=20);p.add_argument('--workers',type=int,nargs='+',choices=[1,2,4,8],default=[1,2,4,8])
    p.add_argument('--runs',type=int,default=3);p.add_argument('--output',type=pathlib.Path,required=True);p.add_argument('--worker-timeout',type=float,default=60)
    args=p.parse_args()
    if not 1<=args.runs<=10 or not 1<=args.worker_timeout<=600:p.error('finite runs/timeouts required')
    args.capture=args.capture.resolve();out=args.output.resolve();out.mkdir(parents=True,exist_ok=True)
    receipt={'schema':'espluster.graphics.parallel-render.v1','measurement_class':'host-benchmark','physical_measurements':False,
             'platform':platform.platform(),'capture_sha256':digest(args.capture),'scene':args.scene,'motion':args.motion,
             'seconds':args.seconds,'fps':args.fps,'runs':[],'negative_controls':{}}
    reference=None;one=None
    # A one-worker reference is always run; alternating order reduces drift bias.
    counts=sorted(set([1,*args.workers]));last_results=None
    for repeat in range(args.runs):
        for workers in counts if repeat%2==0 else list(reversed(counts)):
            folder=out/f'run-{repeat}-workers-{workers}';folder.mkdir(exist_ok=True)
            before_cpu=time.process_time_ns();start=time.perf_counter_ns()
            with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as pool:
                futures=[pool.submit(run_worker,args.capture,folder/f'worker-{w}',args.motion,args.seconds,args.fps,w,workers,args.worker_timeout) for w in range(workers)]
                results=[f.result() for f in concurrent.futures.as_completed(futures)]
            rendered=time.perf_counter_ns();frames=assemble(results,args.seconds*args.fps,reference)
            elapsed=time.perf_counter_ns()-start
            if reference is None:reference=frames;one=elapsed
            record={'repeat':repeat,'workers':workers,'elapsed_ns':elapsed,'worker_stage_ns':rendered-start,
                    'coordinator_cpu_ns':time.process_time_ns()-before_cpu,'frame_count':len(frames),
                    'distinct_frames':len({f['sha256'] for f in frames}),'exact':True,'completion_order':[r['worker'] for r in results],
                    'worker_elapsed_ns':[r['elapsed_ns'] for r in sorted(results,key=lambda r:r['worker'])],
                    'frames':frames}
            receipt['runs'].append(record);last_results=results
            (out/'results.json').write_text(json.dumps(receipt,indent=2)+'\n')
            print(json.dumps({k:v for k,v in record.items() if k not in ('frames','worker_elapsed_ns')}),flush=True)
    # Inject duplicate and incomplete completion sets into the real assembler.
    for name,damaged in [('duplicate',last_results+[last_results[0]]),('missing',last_results[1:])]:
        try:assemble(damaged,args.seconds*args.fps,reference)
        except ValueError:receipt['negative_controls'][name]='detected'
        else:raise AssertionError(f'{name} negative control escaped')
    record=reference[0].copy();record['sha256']='0'*64;bad=list(reference);bad[0]=record
    try:assemble(last_results,args.seconds*args.fps,bad)
    except ValueError:receipt['negative_controls']['corruption']='detected'
    else:raise AssertionError('corruption negative control escaped')
    (out/'results.json').write_text(json.dumps(receipt,indent=2)+'\n')
    with (out/'raw-runs.csv').open('w',newline='') as f:
        keys=['repeat','workers','elapsed_ns','worker_stage_ns','coordinator_cpu_ns','frame_count','distinct_frames','exact']
        writer=csv.DictWriter(f,fieldnames=keys);writer.writeheader();writer.writerows({k:r[k] for k in keys} for r in receipt['runs'])
    print(json.dumps({'status':'PASS','runs':len(receipt['runs']),'negative_controls':receipt['negative_controls'],'physical':False}))
if __name__=='__main__':main()
