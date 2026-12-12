#!/usr/bin/env python3
"""Create an offline HTML visual reviewer from verified native corpus frames."""
from __future__ import annotations
import argparse, base64, hashlib, json, pathlib, struct, zlib

def png565(data: bytes, width: int, height: int) -> bytes:
    if len(data) != width*height*2: raise ValueError("RGB565 extent mismatch")
    raw=bytearray()
    for y in range(height):
        raw.append(0)
        for x in range(width):
            at=2*(y*width+x);v=(data[at]<<8)|data[at+1]
            raw.extend((((v>>11)*255+15)//31,(((v>>5)&63)*255+31)//63,((v&31)*255+15)//31))
    def chunk(kind, payload): return struct.pack(">I",len(payload))+kind+payload+struct.pack(">I",zlib.crc32(kind+payload))
    return b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">IIBBBBB",width,height,8,2,0,0,0))+chunk(b"IDAT",zlib.compress(bytes(raw),9))+chunk(b"IEND",b"")

HTML='''<!doctype html>
<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>ESPluster native frame reviewer</title>
<style>
:root{color-scheme:dark;font:16px system-ui,sans-serif;background:#101722;color:#e8eef5}body{max-width:1200px;margin:auto;padding:24px}h1{font-size:28px;margin:8px 0}p{line-height:1.55;color:#bfcddd}label{display:inline-block;margin:10px 14px 10px 0}select,button,input{font:inherit}select,button{background:#243346;color:#f4f7fa;border:1px solid #66798e;border-radius:5px;padding:8px}button{cursor:pointer}.views{display:grid;grid-template-columns:1fr 1fr;gap:20px}figure{margin:0}canvas{display:block;width:100%;max-width:640px;height:auto;background:black;image-rendering:pixelated}figcaption{padding:8px 0;color:#b8d1ec}.status{background:#1b293a;padding:15px;border-radius:7px;margin:18px 0}code{overflow-wrap:anywhere;font-size:13px}input[type=range]{width:100%;margin:18px 0}details{line-height:1.6;margin:18px 0}a{color:#8dc9ff}@media(max-width:700px){.views{grid-template-columns:1fr}body{padding:15px}}
</style>
<h1>ESPluster native frame reviewer</h1>
<p>Authentic scalar rendering, graphical workloads and registered colour/resolution comparisons. These are selected corpus frames at native 320 × 240. Browser animation is a visual aid; it measures neither device throughput nor optical presentation.</p>
<label>Clip <select id="clip"></select></label><label>Comparison <select id="mode"><option value="exact">RGB565 exact reference</option><option value="rgb332">RGB332 quantisation (lossy)</option><option value="half">160 × 120 nearest scaling (lossy)</option><option value="palette16">Fixed 16-colour palette (lossy)</option></select></label><button id="play">Play selected frames</button>
<input id="frame" type="range" min="0" max="0" value="0" aria-label="Selected frame">
<div class="views"><figure><canvas id="reference" width="320" height="240"></canvas><figcaption>Reference: exact RGB565 display bytes</figcaption></figure><figure><canvas id="comparison" width="320" height="240"></canvas><figcaption id="caption"></figcaption></figure></div>
<div class="status" id="status" aria-live="polite"></div><details><summary>Reference identity and provenance</summary><div id="identity"></div></details>
<p>RGB332 is a reduced-colour representation. The corpus’s INDEX8 assets instead use the renderer’s actual 256-entry RGB565 palette and reproduce every display byte exactly where admitted. The fixed 16-colour comparison here is a registered visual experiment, not a performance-qualified codec.</p>
<script id="data" type="application/json">__DATA__</script>
<script>
const data=JSON.parse(document.querySelector('#data').textContent),select=document.querySelector('#clip'),slider=document.querySelector('#frame'),mode=document.querySelector('#mode'),button=document.querySelector('#play');
const a=document.querySelector('#reference').getContext('2d'),b=document.querySelector('#comparison').getContext('2d');let playing=false,timer=null,serial=0;
for(const clip of data.clips){const option=document.createElement('option');option.value=clip.clip_id;option.textContent=clip.clip_id;select.appendChild(option);}
const ega=[[0,0,0],[0,0,170],[0,170,0],[0,170,170],[170,0,0],[170,0,170],[170,85,0],[170,170,170],[85,85,85],[85,85,255],[85,255,85],[85,255,255],[255,85,85],[255,85,255],[255,255,85],[255,255,255]];
function current(){return data.clips.find(x=>x.clip_id===select.value)}
function stop(){playing=false;clearTimeout(timer);button.textContent='Play selected frames'}
async function draw(){
 const request=++serial,clip=current(),f=clip.frames[Number(slider.value)];const img=new Image();img.src=f.png;await img.decode();if(request!==serial)return;
 a.drawImage(img,0,0);const original=a.getImageData(0,0,320,240),out=new ImageData(new Uint8ClampedArray(original.data),320,240);const src=original.data,dst=out.data;
 for(let y=0;y<240;y++)for(let x=0;x<320;x++){const i=4*(y*320+x);let r=src[i],g=src[i+1],bb=src[i+2];
  if(mode.value==='rgb332'){const rr=Math.round(((r>>5)*31/7)),gg=Math.round(((g>>5)*63/7)),zz=Math.round(((bb>>6)*31/3));r=Math.round(rr*255/31);g=Math.round(gg*255/63);bb=Math.round(zz*255/31);}
  else if(mode.value==='half'){const j=4*((y&~1)*320+(x&~1));r=src[j];g=src[j+1];bb=src[j+2];}
  else if(mode.value==='palette16'){let best=Infinity,pick=ega[0];for(const color of ega){const error=(r-color[0])**2+(g-color[1])**2+(bb-color[2])**2;if(error<best){best=error;pick=color;}}r=Math.round(Math.round(pick[0]*31/255)*255/31);g=Math.round(Math.round(pick[1]*63/255)*255/63);bb=Math.round(Math.round(pick[2]*31/255)*255/31);}
  dst[i]=r;dst[i+1]=g;dst[i+2]=bb;
 }
 let squared=0,changed=0;for(let i=0;i<src.length;i+=4){let differs=false;for(let c=0;c<3;c++){squared+=(src[i+c]-dst[i+c])**2;differs||=src[i+c]!==dst[i+c];}if(differs)changed++;}
 const mse=squared/(320*240*3),psnr=mse?10*Math.log10(255*255/mse):Infinity;b.putImageData(out,0,0);
 document.querySelector('#caption').textContent=mode.selectedOptions[0].textContent;
 document.querySelector('#status').textContent=`Frame ${f.frame_index+1} of ${clip.frame_count} · timestamp ${(f.timestamp_us/1e6).toFixed(3)} s · ${clip.frames.length} frames retained for this review · ${changed.toLocaleString()} differing pixels · RGB8 MSE ${mse.toFixed(3)} · PSNR ${Number.isFinite(psnr)?psnr.toFixed(2)+' dB':'exact'}`;
 const identity=document.querySelector('#identity');identity.replaceChildren();for(const [key,value] of Object.entries({clip:clip.clip_id,source_class:clip.source_class,sha256_rgb565:f.sha256,crc32_rgb565:f.crc32,camera:f.camera,source_pins:data.source_pins})){const p=document.createElement('p'),code=document.createElement('code');code.textContent=key+': '+(typeof value==='object'?JSON.stringify(value):String(value));p.appendChild(code);identity.appendChild(p);}
 if(playing){const next=(Number(slider.value)+1)%clip.frames.length,delta=next?clip.frames[next].timestamp_us-f.timestamp_us:Math.round(1e6/clip.fps);timer=setTimeout(()=>{slider.value=next;draw()},Math.max(20,delta/1000));}
}
function change(){stop();slider.max=current().frames.length-1;slider.value=0;draw()}
select.addEventListener('change',change);mode.addEventListener('change',()=>{stop();draw()});slider.addEventListener('input',()=>{stop();draw()});button.addEventListener('click',()=>{if(playing)stop();else{playing=true;button.textContent='Pause';draw()}});change();
</script></html>'''

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("--manifest",type=pathlib.Path,required=True);p.add_argument("--out",type=pathlib.Path,required=True);p.add_argument("--frames-per-clip",type=int,default=5);args=p.parse_args()
    if not 1<=args.frames_per_clip<=300: raise ValueError("frames-per-clip must be 1..300")
    source=args.manifest.resolve();base=source.parent;manifest=json.loads(source.read_text());review={"source_pins":manifest["source_pins"],"manifest_sha256":hashlib.sha256(source.read_bytes()).hexdigest(),"clips":[]}
    for clip in manifest["clips"]:
        n=len(clip["frames"]);count=min(n,args.frames_per_clip);selected=sorted({round(i*(n-1)/max(1,count-1)) for i in range(count)})
        c={k:v for k,v in clip.items() if k!="frames"};c["frames"]=[]
        for index in selected:
            frame=dict(clip["frames"][index]);path=(base/frame["rgb565_be_path"]).resolve()
            if not path.is_relative_to(base): raise ValueError("asset outside manifest directory")
            raw=path.read_bytes()
            if hashlib.sha256(raw).hexdigest()!=frame["sha256"] or f"{zlib.crc32(raw):08x}"!=frame["crc32"]: raise ValueError("reference integrity failure")
            frame["png"]="data:image/png;base64,"+base64.b64encode(png565(raw,320,240)).decode();c["frames"].append(frame)
        review["clips"].append(c)
    args.out.parent.mkdir(parents=True,exist_ok=True);args.out.write_text(HTML.replace("__DATA__",json.dumps(review).replace("</","<\\/")),encoding="utf-8")
    print(json.dumps({"output":str(args.out),"bytes":args.out.stat().st_size,"clips":len(review["clips"]),"reference_frames":sum(len(c["frames"]) for c in review["clips"]),"class":"host-visual-review","physical":False}))
if __name__=="__main__":main()
