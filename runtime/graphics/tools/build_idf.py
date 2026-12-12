#!/usr/bin/env python3
"""Build-only ESP-IDF 5.5.1 laboratory profiles and exact resource receipts.

Never flashes, resets, probes a serial device or emits an execution command.
An exported, pinned ESP-IDF environment is required.
"""
from __future__ import annotations
import argparse,hashlib,json,os,pathlib,re,shutil,subprocess,sys,time

ROOT=pathlib.Path(__file__).resolve().parents[3]
GFX=ROOT/'runtime/graphics'
SDK='fcae32885b0296b32044cb99ecbdc50d98dddb83'
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def output(cmd,cwd=None):return subprocess.check_output([str(x) for x in cmd],cwd=cwd,text=True).strip()
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--profile',required=True);p.add_argument('--build-root',type=pathlib.Path,required=True)
    p.add_argument('--package-root',type=pathlib.Path,required=True);p.add_argument('--source',required=True)
    p.add_argument('--preflight',action='store_true');p.add_argument('--corpus-manifest',type=pathlib.Path)
    p.add_argument('--jobs',type=int,default=4);a=p.parse_args()
    if not 1<=a.jobs<=16:p.error('jobs must be 1..16')
    sdk=pathlib.Path(os.environ.get('IDF_PATH','/nonexistent'))
    if not (sdk/'tools/idf.py').exists():p.error('export the pinned ESP-IDF environment first')
    sdk_sha=output(['git','-C',sdk,'rev-parse','HEAD'])
    if sdk_sha!=SDK:p.error('ESP-IDF source identity mismatch')
    if not a.preflight:
        if not re.fullmatch('[0-9a-f]{40}',a.source):p.error('final source must be a complete commit')
        if output(['git','rev-parse','HEAD'],ROOT)!=a.source:p.error('final source must be checked out exactly')
        if output(['git','status','--porcelain','--untracked-files=normal'],ROOT):p.error('final build requires a clean checkout')
    memory=json.loads((GFX/'targets/s3-memory/profiles.json').read_text())
    found=next((x for x in memory['profiles'] if x['id']==a.profile),None)
    flags=[];condition='';experimental=False;memory_mode='none';psram_mhz=0;flash_mhz=40;lcd=0
    cinematic=a.profile in ('cyd40-cinematic20','cyd80-cinematic20')
    if a.profile in ('cyd40','cyd80','cyd40-cinematic20','cyd80-cinematic20'):
        target='esp32';folder=GFX/'targets/cyd-playback';project='espluster_cyd_graphics_playback'
        lcd=40000000 if a.profile.startswith('cyd40') else 80000000;experimental=lcd>40000000
        flags += ['-DGFX_LCD_HZ='+str(lcd),'-DGFX_ALLOW_EXPERIMENTAL_80MHZ='+('ON' if experimental else 'OFF')]
        condition='Identified classic ESP32 CYD with ILI9341_2 panel; donor pin map verified, partition compatibility checked locally'
    elif a.profile in ('s3-accelerator','s3-accelerator-pie','s3-accelerator-quad40'):
        target='esp32s3';folder=GFX/'targets/s3-accelerator';project='espluster_s3_graphics_accelerator'
        flags.append('-DGFX_ACCEL_PROFILE='+a.profile)
        condition='Individually identified stock S3, compatible 4MiB quad flash and UART0 connector; no PSRAM assumed'
        if a.profile.endswith('-pie'):
            flags.append('-DSDKCONFIG_DEFAULTS='+str(folder/'sdkconfig.defaults')+';'+str(folder/'sdkconfig.pie'))
            condition += '; optional PIE vector instructions, task context only, board execution unqualified'
        if a.profile.endswith('-quad40'):
            flags.append('-DSDKCONFIG_DEFAULTS='+str(folder/'sdkconfig.defaults')+';'+str(folder/'sdkconfig.quad40'))
            condition='Individually identified FH4R2/RH2 quad-PSRAM S3 with verified UART0 connector; 1MiB resident bank'
            memory_mode='quad';psram_mhz=40
    elif found or a.profile=='s3-stream-quad40':
        target='esp32s3';folder=GFX/'targets/s3-memory';project='espl_graphics_s3_memory'
        found=found or next(x for x in memory['profiles'] if x['id']=='s3-quad40')
        condition=found['hardware_condition'];experimental=bool(found.get('isolated_clock_campaign'))
        memory_mode=found['mode'];psram_mhz=found['psram_mhz'];flash_mhz=found['flash_mhz']
        defaults=[str(folder/'sdkconfig.defaults')]
        if found['overlay']:defaults.append(str(folder/found['overlay']))
        flags += ['-DSDKCONFIG_DEFAULTS='+';'.join(defaults),'-DGFX_MEMORY_PROFILE='+a.profile,
                  '-DGFX_MEMORY_ROLE='+('appliance' if a.profile=='s3-stream-quad40' else 'characterise')]
    else:p.error('unknown profile')
    b=a.build_root.resolve()/a.profile;package=a.package_root.resolve()/a.profile
    b.mkdir(parents=True,exist_ok=True);package.mkdir(parents=True,exist_ok=True)
    if cinematic and not a.corpus_manifest:p.error('cinematic20 requires the authenticated corpus manifest')
    fixture=None
    if a.corpus_manifest:
        if a.profile not in ('cyd40','cyd80','cyd40-cinematic20','cyd80-cinematic20'):p.error('embedded display corpus only applies to CYD')
        header=b/'authentic_clip.h'
        if cinematic:
            subprocess.run([sys.executable,str(folder/'embed_corpus.py'),'--manifest',str(a.corpus_manifest.resolve()),
                '--output',str(header)],check=True)
        else:
            subprocess.run([sys.executable,str(GFX/'display/tools/embed_clip.py'),'--manifest',str(a.corpus_manifest.resolve()),
                '--clip','crystal-run-corridor-1s-20fps','--frames','3','--format','index8','--codec','raw','--codec','lz4_block','--output',str(header)],check=True)
        fixture={'preset':'cinematic20-authentic-index8-lz4-v1' if cinematic else 'three-frame-raw-and-lz4-subset',
                 'manifest_sha256':sha(a.corpus_manifest),'header_sha256':sha(header)}
        flags.append('-DGFX_EMBEDDED_CLIP_HEADER='+str(header))
    command=[sys.executable,str(sdk/'tools/idf.py'),'-B',str(b),'-DIDF_TARGET='+target,'-DSDKCONFIG='+str(b/'sdkconfig'),
             '-DGFX_SOURCE_SHA='+a.source,*flags,'reconfigure']
    compile_command=['cmake','--build',str(b),'--parallel',str(a.jobs)]
    started=time.time_ns()
    with (b/'build.log').open('w') as f:
        result=subprocess.run(command,cwd=folder,stdout=f,stderr=subprocess.STDOUT)
        if result.returncode==0:result=subprocess.run(compile_command,cwd=folder,stdout=f,stderr=subprocess.STDOUT)
    receipt={'schema':'espluster.graphics.target-build.v1','measurement_class':'compiled-target-resource-observation',
        'profile':a.profile,'intended_hardware_condition':condition,'sdk_commit':sdk_sha,'sdk_version':'5.5.1','target':target,
        'source_commit':a.source,'source_tree':output(['git','rev-parse','HEAD^{tree}'],ROOT),
        'preflight_unqualified':a.preflight,'clock_experimental':experimental,'vector_experimental':a.profile.endswith('-pie'),'memory_mode':memory_mode,
        'psram_requested_mhz':psram_mhz,'flash_requested_mhz':flash_mhz,'lcd_requested_hz':lcd,
        'requested_clock_is_measured_clock':False,'embedded_fixture':fixture,
        'physical_measurements':False,'physical_admission':False,'commands':[command,compile_command],'build_elapsed_ns':time.time_ns()-started,
        'exit_code':result.returncode,'files':{}}
    if result.returncode:
        (package/'receipt.json').write_text(json.dumps(receipt,indent=2)+'\n')
        shutil.copy2(b/'build.log',package/'build.log')
        print((b/'build.log').read_text()[-6000:]);raise SystemExit(result.returncode)
    compiler=shutil.which('xtensa-'+target+'-elf-gcc') or shutil.which('xtensa-esp-elf-gcc')
    if compiler:receipt['compiler']=output([compiler,'--version']).splitlines()[0]
    if found:
        subprocess.run([sys.executable,str(folder/'verify_profile.py'),found['id'],str(b/'sdkconfig'),'--output',str(package/'configuration-check.json')],check=True,stdout=subprocess.DEVNULL)
    selected=[b/(project+ext) for ext in ('.bin','.elf','.map')]+[b/'sdkconfig',b/'build.log',b/'bootloader/bootloader.bin',b/'partition_table/partition-table.bin']
    if fixture:selected += [b/'authentic_clip.h',b/'authentic_clip.h.json']
    for item in selected:
        if not item.exists():raise RuntimeError('missing target artifact: '+str(item))
        destination=package/item.relative_to(b);destination.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(item,destination)
        receipt['files'][str(item.relative_to(b))]={'bytes':item.stat().st_size,'sha256':sha(item)}
    with (package/'size.txt').open('w') as f:
        size_result=subprocess.run([sys.executable,str(sdk/'tools/idf.py'),'-B',str(b),'size'],cwd=folder,stdout=f,stderr=subprocess.STDOUT)
    receipt['size_exit_code']=size_result.returncode
    (package/'receipt.json').write_text(json.dumps(receipt,indent=2)+'\n')
    (package/'DISPOSITION.txt').write_text('Experimental / Draft / HOLD. Build only; physical execution NOT RUN.\n'+
        'No flashing, reset, wiring, OTP or eFuse operation is authorized.\n'+
        ('ISOLATED EXPERIMENTAL CLOCK PROFILE; not an ordinary default.\n' if experimental else '')+condition+'\n')
    (package/'SHA256SUMS').write_text(''.join(sha(x)+'  '+str(x.relative_to(package))+'\n' for x in sorted(package.rglob('*')) if x.is_file() and x.name!='SHA256SUMS'))
    print(json.dumps({'profile':a.profile,'status':'BUILD_PASS','app_bytes':(b/(project+'.bin')).stat().st_size,'physical':False,'package':str(package)}))
if __name__=='__main__':main()
