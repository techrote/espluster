#!/usr/bin/env python3
"""Pinned genuine scalar frames plus adversarial graphical workloads.

This tool never modifies the donor repository. It extracts the selected report
adapter into its output build directory and hashes the actual compilation inputs.
Only Python's standard library and a C++17 GCC/Clang compiler are needed.
"""
from __future__ import annotations
import argparse, base64, csv, hashlib, io, json, math, os, pathlib, platform, shutil, struct, subprocess, sys, tarfile, time, zlib

SCALAR = "1e579c617395fd44cb869ee819696d10527cc40b"
ADAPTER = "7573580ba0296506f0e0ddccf39cabaf5da3944b"
ROOT = pathlib.Path(__file__).resolve().parent
SCENES = {
    "crystal-run": ["CAVERN_NIGHT_FOREST", "CAVERN_NIGHTWOOD_LONG", "CAVERN_SHAPE_LAB", "CAVERN_CRYSTAL_RUN"],
    "roofed-atlas": [],
    "longwood": ["CAVERN_NIGHT_FOREST", "CAVERN_NIGHTWOOD_LONG"],
}
SCREEN = {"crystal-run": ["corridor", "complex", "curve", "rotate360"],
          "roofed-atlas": ["curve", "stacked", "pitch", "rotate180"],
          "longwood": ["forward", "rotate90", "near-wall", "lighting"]}
MOTIONS = ["forward", "complex", "curve", "rotate90", "rotate180", "rotate360", "pitch", "near-wall", "stacked", "lighting"]

def sha(data): return hashlib.sha256(data).hexdigest()
def run(args, **kw): return subprocess.run([str(x) for x in args], check=True, **kw)
def asset(out, data, ext):
    digest = sha(data); rel = f"assets/{digest}.{ext}"; p = out / rel
    if not p.exists(): p.write_bytes(data)
    elif p.read_bytes() != data: raise ValueError("asset hash collision or corrupt pre-existing file")
    return rel, digest

def extract_donor(repo, build):
    run(["git", "-C", repo, "cat-file", "-e", ADAPTER+"^{commit}"])
    run(["git", "-C", repo, "merge-base", "--is-ancestor", SCALAR, ADAPTER])
    paths = ["experiments/voxel-frontiers-003", "experiments/roofed-rendering-lab-001/shared"]
    data = subprocess.check_output(["git", "-C", str(repo), "archive", ADAPTER, *paths])
    with tarfile.open(fileobj=io.BytesIO(data)) as archive:
        for m in archive.getmembers():
            p = pathlib.PurePosixPath(m.name)
            if p.is_absolute() or ".." in p.parts or m.issym() or m.islnk(): raise ValueError("unsafe donor archive member")
            if m.isfile():
                destination = build / p; destination.parent.mkdir(parents=True, exist_ok=True)
                destination.write_bytes(archive.extractfile(m).read())
    return build / paths[0], build / "experiments/roofed-rendering-lab-001"

def compile_renderers(args, build):
    donor, lab = extract_donor(args.donor, build / "donor")
    compiler = shutil.which(args.cxx)
    if not compiler: raise RuntimeError(f"C++ compiler unavailable: {args.cxx}")
    receipt = {"measurement_class": "host-functional", "donor_scalar": SCALAR, "donor_native_adapter": ADAPTER,
               "compiler": subprocess.check_output([compiler, "--version"], text=True).splitlines()[0],
               "platform": platform.platform(), "commands": [], "inputs": {}}
    for path in [ROOT/"capture_corpus.cpp", *donor.rglob("*.hpp"), *donor.rglob("*.h"), donor/"cavern/cavern.cpp", lab/"shared/workloads.hpp"]:
        receipt["inputs"][str(path.relative_to(build)) if path.is_relative_to(build) else "capture_corpus.cpp"] = sha(path.read_bytes())
    outputs={}
    for scene in args.scenes:
        exe=build/("capture-"+scene+(".exe" if os.name=="nt" else ""))
        command=[compiler,"-std=c++17","-O2","-fno-fast-math","-fno-access-control","-DCAVERN_LAB_NATIVE",*["-D"+x for x in SCENES[scene]],
                 "-I"+str(donor),"-I"+str(donor/"vendor/visions/include"),"-I"+str(lab),str(ROOT/"capture_corpus.cpp"),str(donor/"cavern/cavern.cpp"),"-o",str(exe)]
        run(command);receipt["commands"].append(command);outputs[scene]=exe
    (build/"build-receipt.json").write_text(json.dumps(receipt,indent=2)+"\n")
    return outputs,receipt

def register_clip(out, folder, scene, motion, duration, fps):
    palette=(folder/"palette.rgb565").read_bytes(); palette_path,palette_hash=asset(out,palette,"palette565")
    records=list(csv.DictReader((folder/"frames.csv").open(newline="")))
    clip={"clip_id":f"{scene}-{motion}-{duration}s-{fps}fps","source_class":"authentic-scalar-renderer","scene_id":scene,
          "scene_generation":records[0]["scene_hash"],"palette_generation":palette_hash,"width":320,"height":240,"pixel_format":"RGB565_BE",
          "frame_count":len(records),"fps":fps,"duration_seconds":duration,"permitted_quality_losses":[],"frames":[]}
    previous=None
    for row in records:
        i=int(row["frame"]);data=(folder/f"{i}.rgb565").read_bytes()
        if len(data)!=153600: raise ValueError("not a native full RGB565 frame")
        path,digest=asset(out,data,"rgb565")
        frame={"frame_index":i,"timestamp_us":int(row["timestamp_us"]),"rgb565_be_path":path,"sha256":digest,"crc32":f"{zlib.crc32(data):08x}",
               "decoded_bytes":len(data),"distinct_from_previous":digest!=previous,"render_us_host":float(row["render_us"]),
               "camera":{"x":float(row["x"]),"y":float(row["feet"]),"z":float(row["z"]),"heading":float(row["heading"]),"pitch":float(row["pitch"])},
               "body_clear":row["body_clear"]=="1","native_samples":int(row["native_samples"]),"dda_steps":int(row["dda_steps"])}
        indexed=folder/f"{i}.index8"
        if indexed.exists():
            ix=indexed.read_bytes(); decoded=b"".join(palette[j*2:j*2+2] for j in ix)
            if decoded!=data: raise ValueError("exact palette decode mismatch")
            frame["index8_path"],frame["index8_sha256"]=asset(out,ix,"index8");frame["palette_path"]=palette_path;frame["palette_sha256"]=palette_hash
        clip["frames"].append(frame);previous=digest
    return clip

def synthetic_frame(kind, frame):
    out=bytearray(153600);state=(0x9e3779b9^frame)&0xffffffff
    for y in range(240):
        for x in range(320):
            if kind=="entropy":
                state^=(state<<13)&0xffffffff;state^=state>>17;state^=(state<<5)&0xffffffff;state&=0xffffffff;color=state&65535
            elif kind=="panels":
                box=((x+frame*3)//48+(y//40)*3)&7;color=[0x0842,0x39e7,0x04ff,0xfba0,0x07e0,0xa8bf,0xffff,0x001f][box]
                if x%48<2 or y%40<2: color=0
                if 180<=y<188 and x<(frame*17)%320: color=0xffff
            elif kind=="particles":
                color=0x0022
                for j in range(24):
                    px=(j*73+frame*(j%5+1))%320;py=(j*37+frame*(j%3+1))%240
                    if abs(x-px)<2+j%3 and abs(y-py)<2+j%3: color=(0x041f*j+0xf800)&65535
            elif kind=="cellular":
                xx=x//4;yy=y//4;color=0xffff if ((xx^(yy+frame)) & ((yy*3)^frame))%7<2 else 0x0861
            elif kind=="text-scroll":
                # Rasterized 5x7 glyphs, repeating phrase (synthetic UI fixture).
                text="ESPLUSTER 0123456789 ";col=(x+frame*3)//6;gx=(x+frame*3)%6;gy=(y//2)%9
                letter=text[col%len(text)];bits=FONT.get(letter,FONT[" "])
                color=0xffff if gy<7 and gx<5 and bits[gy]&(1<<(4-gx)) else (0x0841 if (y//18)%2 else 0x1002)
            else:
                r=int((math.sin((x+frame*3)*.07)+1)*15.5);g=int((math.cos((y-frame)*.09)+1)*31.5);b=((x//7)^(y//5)^frame)&31;color=(r<<11)|(g<<5)|b
            k=2*(y*320+x);out[k]=color>>8;out[k+1]=color&255
    return bytes(out)

FONT={" ":[0]*7,"E":[31,16,16,30,16,16,31],"S":[15,16,16,14,1,1,30],"P":[30,17,17,30,16,16,16],"L":[16,16,16,16,16,16,31],"U":[17,17,17,17,17,17,14],"T":[31,4,4,4,4,4,4],"R":[30,17,17,30,20,18,17],"0":[14,17,19,21,25,17,14],"1":[4,12,4,4,4,4,14],"2":[14,17,1,2,4,8,31],"3":[30,1,1,14,1,1,30],"4":[2,6,10,18,31,2,2],"5":[31,16,16,30,1,1,30],"6":[14,16,16,30,17,17,14],"7":[31,1,2,4,8,8,8],"8":[14,17,17,14,17,17,14],"9":[14,17,17,15,1,1,14]}

def add_synthetic(out, count=20):
    clips=[]
    for kind in ["panels","text-scroll","particles","cellular","texture","entropy"]:
        clip={"clip_id":f"synthetic-{kind}-1s-20fps","source_class":"deterministic-synthetic","scene_id":kind,"scene_generation":"synthetic-v1", "palette_generation":None,
              "width":320,"height":240,"pixel_format":"RGB565_BE","frame_count":count,"fps":20,"duration_seconds":count/20,"permitted_quality_losses":[],"frames":[]}
        previous=None
        for i in range(count):
            data=synthetic_frame(kind,i);path,digest=asset(out,data,"rgb565")
            clip["frames"].append({"frame_index":i,"timestamp_us":i*50000,"rgb565_be_path":path,"sha256":digest,"crc32":f"{zlib.crc32(data):08x}","decoded_bytes":153600,"camera":None,"distinct_from_previous":digest!=previous})
            previous=digest
        clips.append(clip)
    return clips

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--donor",type=pathlib.Path,required=True);p.add_argument("--out",type=pathlib.Path,required=True);p.add_argument("--cxx",default="g++")
    p.add_argument("--profile",choices=["screen","extended"],default="screen")
    p.add_argument("--motions",nargs="+",choices=["corridor",*MOTIONS])
    p.add_argument("--staged",action="store_true",help="Run exactly 3s30fps, 5s20fps and 1s60fps per selected motion")
    p.add_argument("--durations",nargs="+",type=int,choices=[1,2,3,5],default=[1]);p.add_argument("--fps",nargs="+",type=int,choices=[20,30,60],default=[20])
    p.add_argument("--scenes",nargs="+",choices=list(SCENES),default=list(SCENES));p.add_argument("--synthetic",action="store_true")
    args=p.parse_args();out=args.out.resolve();out.mkdir(parents=True,exist_ok=True);(out/"assets").mkdir(exist_ok=True);build=out/"build";build.mkdir(exist_ok=True)
    executables,receipt=compile_renderers(args,build)
    manifest={"schema":"espluster.graphics.corpus.v1","measurement_class":"host-functional","physical_measurements":False,"width":320,"height":240,"pixel_format":"RGB565_BE",
              "source_pins":{"scalar":SCALAR,"native_adapter":ADAPTER,"generator_sha256":sha(pathlib.Path(__file__).read_bytes()),"capture_sha256":sha((ROOT/"capture_corpus.cpp").read_bytes())},
              "generator":{"argv":sys.argv,"python":platform.python_version(),"compiler":receipt["compiler"]},"clips":[]}
    for scene,exe in executables.items():
        for motion in args.motions or (SCREEN[scene] if args.profile=="screen" else MOTIONS):
            pairs=[(3,30),(5,20),(1,60)] if args.staged else [(duration,fps) for duration in args.durations for fps in args.fps]
            for duration,fps in pairs:
                folder=build/f"capture-{scene}-{motion}-{duration}-{fps}";run([exe,motion,duration,fps,folder])
                manifest["clips"].append(register_clip(out,folder,scene,motion,duration,fps));shutil.rmtree(folder)
                (out/"manifest.json").write_text(json.dumps(manifest,indent=2)+"\n")
    if args.synthetic: manifest["clips"].extend(add_synthetic(out))
    manifest["total_frames"]=sum(c["frame_count"] for c in manifest["clips"]);manifest["unique_reference_assets"]=len({f["sha256"] for c in manifest["clips"] for f in c["frames"]})
    (out/"manifest.json").write_text(json.dumps(manifest,indent=2)+"\n")
    print(json.dumps({"manifest":str(out/"manifest.json"),"frames":manifest["total_frames"],"unique_reference_assets":manifest["unique_reference_assets"],"physical":False}))
if __name__=="__main__":main()
