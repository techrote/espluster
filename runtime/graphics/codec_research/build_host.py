#!/usr/bin/env python3
"""Build pinned host-only codecs. Requires git, CMake, and a C compiler."""
from __future__ import annotations
import argparse,hashlib,json,pathlib,platform,subprocess,time

HERE=pathlib.Path(__file__).resolve().parent
JPEG_COMMIT='c85e6b905bf237038faa936dab160ebfc5da0344'
def main():
    p=argparse.ArgumentParser();p.add_argument('--upstream-root',type=pathlib.Path,required=True)
    p.add_argument('--output',type=pathlib.Path,required=True);a=p.parse_args()
    upstream=a.upstream_root.resolve();output=a.output.resolve();output.mkdir(parents=True,exist_ok=True)
    commands=[]
    with (output/'build.log').open('w') as log:
        def run(cmd):
            commands.append(cmd);log.write('$ '+repr(cmd)+'\n');log.flush()
            subprocess.run(cmd,check=True,stdout=log,stderr=subprocess.STDOUT)
        source=upstream/'libjpeg-turbo'
        if not source.exists():run(['git','clone','--depth','1','--branch','3.2.0','https://github.com/libjpeg-turbo/libjpeg-turbo.git',str(source)])
        actual=subprocess.check_output(['git','rev-parse','HEAD'],cwd=source,text=True).strip()
        if actual!=JPEG_COMMIT:raise RuntimeError('JPEG checkout pin mismatch')
        if subprocess.check_output(['git','status','--porcelain'],cwd=source,text=True).strip():raise RuntimeError('JPEG source dirty')
        build=upstream/'jpeg-build'
        run(['cmake','-S',str(source),'-B',str(build),'-DCMAKE_BUILD_TYPE=Release','-DCMAKE_C_FLAGS_RELEASE=-O2 -DNDEBUG','-DWITH_SIMD=OFF','-DENABLE_SHARED=OFF','-DENABLE_STATIC=ON','-DWITH_TURBOJPEG=OFF','-DCMAKE_POSITION_INDEPENDENT_CODE=ON'])
        run(['cmake','--build',str(build),'--target','jpeg-static','--parallel','4'])
        pins=json.loads((HERE/'VENDOR-PINS.json').read_text())
        for f in pins['files']:
            # Stored paths are repository-relative; use component suffix here.
            local=HERE/'vendor'/f['repository']/pathlib.Path(f['path']).name
            if hashlib.sha256(local.read_bytes()).hexdigest()!=f['sha256']:raise RuntimeError('vendored source changed: '+str(local))
        for bits in (8,11):
            cmd=['cc','-std=c11','-O2','-fPIC','-shared','-Wall','-Wextra','-Werror','-Wno-error=implicit-fallthrough',
                 '-I'+str(HERE/'vendor/qoi'),'-I'+str(HERE/'vendor/heatshrink'),'-I'+str(source/'src'),'-I'+str(build),
                 '-DHEATSHRINK_CONFIG_H','-DHEATSHRINK_DYNAMIC_ALLOC=0','-DHEATSHRINK_STATIC_INPUT_BUFFER_SIZE=32',
                 '-DHEATSHRINK_STATIC_WINDOW_BITS='+str(bits),'-DHEATSHRINK_STATIC_LOOKAHEAD_BITS=4',
                 '-DHEATSHRINK_DEBUGGING_LOGS=0','-DHEATSHRINK_USE_INDEX=1',str(HERE/'codec_host.c'),
                 str(HERE/'vendor/heatshrink/heatshrink_encoder.c'),str(HERE/'vendor/heatshrink/heatshrink_decoder.c'),
                 str(HERE.parent/'codecs/gfx_codecs.c'),
                 str(build/'libjpeg.a'),'-lm','-o',str(output/f'libcodec-w{bits}.so')]
            run(cmd)
    files=[HERE/'codec_host.c',HERE/'build_host.py',HERE.parent/'codecs/gfx_codecs.c',HERE.parent/'codecs/gfx_codecs.h',build/'libjpeg.a',*output.glob('*.so')]
    receipt={'schema':'espluster.graphics.codec-study-build.v1','measurement_class':'host_compilation','physical_measurements':False,
             'jpeg_commit':JPEG_COMMIT,'simd':False,'platform':platform.platform(),'compiler':subprocess.check_output(['cc','--version'],text=True).splitlines()[0],
             'commands':commands,'files':{str(f):hashlib.sha256(f.read_bytes()).hexdigest() for f in files}}
    (output/'build-receipt.json').write_text(json.dumps(receipt,indent=2)+'\n');print(output/'build-receipt.json')
if __name__=='__main__':main()
