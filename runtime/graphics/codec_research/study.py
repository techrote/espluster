#!/usr/bin/env python3
"""Bounded host codec study. Reuses source-hashed native corpus manifests."""
from __future__ import annotations
import argparse,ctypes as C,csv,hashlib,json,math,pathlib,platform,statistics,time,zlib,sys
import numpy as np
from PIL import Image,ImageDraw

HERE=pathlib.Path(__file__).resolve().parent
sys.path.insert(0,str(HERE.parent/'codecs'))
from codec_formats import lz4_encode
def sha(b):return hashlib.sha256(b).hexdigest()
def rgb8(raw):
    n=np.frombuffer(raw,dtype='>u2').astype(np.uint16);r=n>>11;g=(n>>5)&63;b=n&31
    return np.stack(((r<<3)|(r>>2),(g<<2)|(g>>4),(b<<3)|(b>>2)),axis=1).astype(np.uint8)
def rgb565(rgb):
    a=np.asarray(rgb,dtype=np.uint8).reshape(-1,3).astype(np.uint16)
    return (((a[:,0]>>3)<<11)|((a[:,1]>>2)<<5)|(a[:,2]>>3)).astype('>u2').tobytes()
def asset(root,relative,expected):
    p=(root/relative).resolve();p.relative_to(root.resolve());data=p.read_bytes()
    if sha(data)!=expected:raise RuntimeError('corpus SHA mismatch: '+str(p))
    return data
def library(path):
    lib=C.CDLL(str(path.resolve()));p=C.c_void_p;s=C.c_size_t
    lib.lab_encode.argtypes=[C.c_int,C.c_int,p,s,C.c_uint,C.c_uint,p,s];lib.lab_encode.restype=C.c_ssize_t
    lib.lab_decode.argtypes=[C.c_int,p,s,C.c_uint,C.c_uint,p,s];lib.lab_decode.restype=C.c_ssize_t
    lib.gfx_codec_decode.argtypes=[C.c_uint,p,s,p,s,s,p,s,C.POINTER(s)];lib.gfx_codec_decode.restype=C.c_int
    for name in ('lab_hs_encoder_work_bytes','lab_hs_decoder_work_bytes'):getattr(lib,name).restype=s
    return lib
def percentile(values,p):
    a=sorted(values);return a[max(0,math.ceil(len(a)*p)-1)]
def main():
    p=argparse.ArgumentParser();p.add_argument('--screen',type=pathlib.Path,required=True)
    p.add_argument('--photography',type=pathlib.Path,required=True);p.add_argument('--libraries',type=pathlib.Path,required=True)
    p.add_argument('--output',type=pathlib.Path,required=True);p.add_argument('--repetitions',type=int,default=3);a=p.parse_args()
    if a.repetitions<3 or a.repetitions>20:raise RuntimeError('repetitions must be3..20')
    out=a.output.resolve();out.mkdir(parents=True,exist_ok=True);(out/'samples').mkdir(exist_ok=True)
    libs={bits:library(a.libraries/f'libcodec-w{bits}.so') for bits in (8,11)}
    selection=[];manifests={}
    groups={'crystal-run-corridor-1s-20fps':('authentic',[0,9,19]),'crystal-run-complex-1s-20fps':('authentic',[0,9,19]),
            'roofed-atlas-stacked-1s-20fps':('authentic',[0,9,19]),'longwood-forward-1s-20fps':('authentic',[0,9,19]),
            'synthetic-entropy-1s-20fps':('entropy',[0,9,19]),'synthetic-panels-1s-20fps':('interface',[0,19]),
            'nasa-astronaut-pan-1s-20fps':('photography',[0,9,19])}
    for manifest in (a.screen,a.photography):
        raw=manifest.read_bytes();m=json.loads(raw);manifests[str(manifest)]={'sha256':sha(raw),'source_pins':m['source_pins']}
        if (m['width'],m['height'],m['pixel_format'])!=(320,240,'RGB565_BE'):raise RuntimeError('native corpus required')
        for clip in m['clips']:
            if clip['clip_id'] not in groups:continue
            group,indices=groups[clip['clip_id']]
            for n in indices:selection.append((group,clip['clip_id'],clip['frames'][n],manifest.parent))
    if len(selection)!=20:raise RuntimeError('expected20frames')
    # Prove canonical bit replication/truncation on every16-bit color.
    all565=np.arange(65536,dtype=np.uint16).astype('>u2').tobytes()
    assert rgb565(rgb8(all565))==all565
    modes=[('qoi-rgb888',1,0,8,'rgb'),('heatshrink-w8-l4-rgb565',2,0,8,'565'),
           ('heatshrink-w11-l4-rgb565',2,0,11,'565'),('jpeg420-q50',3,50,8,'rgb'),
           ('jpeg420-q75',3,75,8,'rgb'),('jpeg420-q90',3,90,8,'rgb'),
           ('heatshrink-w8-l4-index8',2,0,8,'index'),('heatshrink-w11-l4-index8',2,0,11,'index')]
    modes += [('lz4-block-rgb565',4,0,8,'565'),('lz4-block-index8',4,0,8,'index')]
    rows=[];frames=[];negative=[];visuals={};capacity=320*240*4+4096
    encoded=C.create_string_buffer(capacity);decoded=C.create_string_buffer(320*240*3+64)
    for group,clip,frame,root in selection:
        raw=asset(root,frame['rgb565_be_path'],frame['sha256']);assert len(raw)==153600
        assert zlib.crc32(raw)==int(frame['crc32'],16)
        reference=rgb8(raw);rgb=reference.tobytes();inputs={'565':raw,'rgb':rgb};palette=None
        if 'index8_path' in frame:
            inputs['index']=asset(root,frame['index8_path'],frame['index8_sha256'])
            palette=asset(root,frame['palette_path'],frame['palette_sha256'])
            table=np.frombuffer(palette,dtype=np.uint8).reshape(256,2)
            assert table[np.frombuffer(inputs['index'],dtype=np.uint8)].tobytes()==raw
        fid=clip+'-'+str(frame['frame_index']);cache={};lz4_cache={}
        frames.append({'frame_id':fid,'population':group,'reference_sha256':sha(raw),'source_frame':frame,'manifest_dir':str(root)})
        for rep in range(-1,a.repetitions):
            order=modes if rep%2==0 else list(reversed(modes))
            for name,mode,quality,bits,representation in order:
                if representation not in inputs:continue
                data=inputs[representation];source=C.create_string_buffer(data);lib=libs[bits]
                if mode==4:
                    if representation not in lz4_cache:
                        t=time.perf_counter_ns();v=lz4_encode(data);lz4_cache[representation]=(v,time.perf_counter_ns()-t)
                    stream,python_ns=lz4_cache[representation];n=len(stream);C.memmove(encoded,stream,n);enc_ns=None
                else:
                    t=time.perf_counter_ns();n=lib.lab_encode(mode,quality,source,len(data),320,240,encoded,capacity);enc_ns=time.perf_counter_ns()-t
                if n<0:raise RuntimeError('encode failed '+fid+' '+name)
                stream=encoded.raw[:n]
                def decode(encoded_length):
                    if mode!=4:return lib.lab_decode(mode,encoded,encoded_length,320,240,decoded,len(decoded))
                    count=C.c_size_t();status=lib.gfx_codec_decode(4,encoded,encoded_length,decoded,len(decoded),len(data),None,0,C.byref(count))
                    return count.value if status==0 else -1
                t=time.perf_counter_ns();written=decode(n);dec_ns=time.perf_counter_ns()-t
                expected=len(data)
                if written!=expected:raise RuntimeError(f'decode extent {name} {written}!={expected}')
                result=decoded.raw[:written]
                if representation=='rgb':native=rgb565(np.frombuffer(result,dtype=np.uint8));decoded_rgb=np.frombuffer(result,dtype=np.uint8).reshape(-1,3)
                elif representation=='index':native=table[np.frombuffer(result,dtype=np.uint8)].tobytes();decoded_rgb=rgb8(native)
                else:native=result;decoded_rgb=rgb8(native)
                exact=native==raw
                if mode!=3 and not exact:raise RuntimeError('lossless mismatch '+name)
                delta=decoded_rgb.astype(np.int16)-reference.astype(np.int16);mse=float(np.mean(delta.astype(np.float64)**2))
                err={'rgb8_mae':float(np.mean(np.abs(delta))),'rgb8_max_abs':int(np.max(np.abs(delta))),
                     'rgb8_rmse':math.sqrt(mse),'rgb8_psnr_db':10*math.log10(255**2/mse) if mse else None,
                     'display565_changed_pixels':int(np.count_nonzero(np.frombuffer(native,dtype='>u2')!=np.frombuffer(raw,dtype='>u2')))}
                identity=(sha(stream),sha(native))
                if name in cache:assert cache[name]==identity,'non-deterministic stream/output'
                cache[name]=identity
                if rep<0:
                    # Truncated or corrupted output must not be published.
                    cut=max(1,n//2);bad=decode(cut)
                    caught=(bad!=expected) or (mode!=3 and decoded.raw[:max(0,bad)]!=data)
                    assert caught,'truncation negative control escaped'
                    mutated=bytearray(native);mutated[37]^=1;assert sha(mutated)!=sha(raw) if exact else sha(mutated)!=sha(native)
                    negative.append({'frame_id':fid,'codec':name,'half_truncation_detected':caught,'display_corruption_hash_detected':True})
                    if group not in visuals and frame['frame_index']==0:visuals[group]={'reference':reference.reshape(240,320,3)}
                    if frame['frame_index']==0 and name=='jpeg420-q75' and group in visuals and 'jpeg75' not in visuals[group]:
                        visuals[group]['jpeg75']=decoded_rgb.reshape(240,320,3).copy();visuals[group]['error8x']=np.minimum(np.abs(delta)*8,255).astype(np.uint8).reshape(240,320,3)
                    continue
                extra=512 if representation=='index' else 0
                rows.append({'frame_id':fid,'population':group,'codec':name,'repetition':rep,'encoded_bytes':n,'palette_bytes_per_independent_frame':extra,
                             'total_stored_bytes':n+extra,'ratio_raw565_over_stored':153600/(n+extra),'decoded_representation_bytes':expected,
                             'encode_us':enc_ns/1000 if enc_ns is not None else None,
                             'python_lz4_encode_us_once':python_ns/1000 if mode==4 else None,
                             'decode_us':dec_ns/1000,'decode_mib_per_s':expected/(dec_ns/1e9)/1048576,
                             'lossless_display565':exact,'encoded_sha256':identity[0],'decoded_display_sha256':identity[1],**err})
                if rep==0:(out/'samples'/(fid+'.'+name)).write_bytes(stream)
        print(fid,'PASS',flush=True)
    with (out/'raw-samples.csv').open('w',newline='') as f:
        w=csv.DictWriter(f,fieldnames=list(rows[0]));w.writeheader();w.writerows(rows)
    grouped={}
    for population in sorted({r['population'] for r in rows}):
        for codec in sorted({r['codec'] for r in rows}):
            subset=[r for r in rows if r['population']==population and r['codec']==codec]
            if not subset:continue
            grouped[population+'/'+codec]={'samples':len(subset),'frames':len(subset)//a.repetitions,
                'mean_stored_bytes':statistics.mean(r['total_stored_bytes'] for r in subset),
                'ratio_raw565_over_mean_stored':153600/statistics.mean(r['total_stored_bytes'] for r in subset),
                'encode_us_median':statistics.median(r['encode_us'] for r in subset) if subset[0]['encode_us'] is not None else None,
                'decode_us_median':statistics.median(r['decode_us'] for r in subset),
                'decode_us_p95':percentile([r['decode_us'] for r in subset],.95),
                'decode_us_p99':percentile([r['decode_us'] for r in subset],.99),
                'decode_us_max':max(r['decode_us'] for r in subset),
                'mean_rgb8_mae':statistics.mean(r['rgb8_mae'] for r in subset),
                'worst_rgb8_max_abs':max(r['rgb8_max_abs'] for r in subset),
                'mean_display565_changed_fraction':statistics.mean(r['display565_changed_pixels']/76800 for r in subset)}
    summary={'schema':'espluster.graphics.additional-codec-study.v1','measurement_class':'host_benchmark','physical_measurements':False,
      'frames':len(selection),'raw_samples':len(rows),'repetitions':a.repetitions,'warmups_per_frame_codec':1,'manifests':manifests,
      'method':'All C codec compilation O2; upstream JPEG SIMD disabled. Alternating forward/reverse codec order; perf_counter_ns around ctypes C wrapper call, including codec allocation and output copy. Excludes file I/O, RGB565/RGB888 conversion, palette expansion, CRC/SHA and metric calculation. LZ4 uses existing deterministic Python encoder once per frame/representation, separate cost column and no C encode comparison; C decoder is existing gfx_codecs.c. All slow samples retained. No host-to-target speed inference.',
      'rgb565_roundtrip_all_colors':65536,'negative_controls':len(negative),'platform':platform.platform(),
      'memory':{'classification':'declared caller/codec object sizes; not process-heap peaks or measured target stack',
        'heatshrink':{str(b):{'encoder_object_bytes':int(libs[b].lab_hs_encoder_work_bytes()),'decoder_object_bytes':int(libs[b].lab_hs_decoder_work_bytes()),'input_queue_bytes':32,'sink_chunk':32,'poll_chunk':64,'dynamic_allocation':False,'lookahead_bits':4} for b in (8,11)},
        'qoi':{'encoder_requested_allocation_bound':320*240*4+22,'decoder_requested_allocation':320*240*3,'additional_internal_stack':'64-entry RGBA index plus locals; stack peak not measured','caller_rgb888_bytes':230400},
        'jpeg':{'codec_internal_peak_bytes':None,'reason':'not instrumented','caller_rgb888_bytes':230400},
        'harness_output_capacity':capacity,'harness_decode_capacity':320*240*3+64},
      'groups':grouped,'input_sha256':{str(x):sha(x.read_bytes()) for x in [pathlib.Path(__file__),HERE/'codec_host.c',HERE/'VENDOR-PINS.json',HERE.parent/'codecs/codec_formats.py',a.libraries/'build-receipt.json']}}
    (out/'summary.json').write_text(json.dumps(summary,indent=2)+'\n');(out/'selection.json').write_text(json.dumps(frames,indent=2)+'\n')
    (out/'negative-controls.json').write_text(json.dumps(negative,indent=2)+'\n')
    for group,v in visuals.items():
        if 'jpeg75' not in v:continue
        canvas=Image.new('RGB',(960,266),'#111111');draw=ImageDraw.Draw(canvas)
        for i,(label,key) in enumerate([('Canonical RGB565 reference','reference'),('JPEG q75 4:2:0 decoded RGB888','jpeg75'),('Absolute RGB8 error x8','error8x')]):
            canvas.paste(Image.fromarray(v[key]),(i*320,26));draw.text((i*320+6,6),label,fill='white')
        canvas.save(out/(group+'-comparison.png'))
    print(json.dumps({'status':'PASS','frames':len(selection),'raw_samples':len(rows),'negative_controls':len(negative)}))
if __name__=='__main__':main()
