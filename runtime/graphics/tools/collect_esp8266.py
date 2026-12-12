#!/usr/bin/env python3
"""Collect source-matched ESP8266 build artifacts into visible upload directories.

Read-only inspection/reconstruction of existing build products. No compile,
package installation, serial discovery, flashing or device operation. Missing or
mismatched products are retained with FAILED_OR_INCOMPLETE receipts and exit 2.
"""
from __future__ import annotations
import argparse,hashlib,json,os,pathlib,re,shutil,struct,subprocess,sys,tempfile
from probe_memory_appliance import flash_reference

ROOT=pathlib.Path(__file__).resolve().parents[3]
PROFILE='conditional-esp12e-4m-80cpu-40flash'
EXPECTED_PACKAGES={'espressif8266':'4.2.1','framework-arduinoespressif8266':'3.30102.0','toolchain-xtensa':'2.100300.220621'}
INPUTS=('runtime/graphics/targets/esp8266-appliance/platformio.ini',
        'runtime/graphics/targets/esp8266-appliance/build_sources.py',
        'runtime/graphics/targets/esp8266-appliance/embed_sequence.py',
        'runtime/graphics/targets/esp8266-appliance/src/main.cpp',
        'runtime/graphics/codecs/codec_formats.py','runtime/fabric/include/fabric.h',
        'runtime/fabric/src/codec.c','runtime/fabric/src/bank.c',
        'runtime/graphics/memory/gfx_flash_bank.h','runtime/graphics/memory/gfx_flash_bank.c')


def digest(data):return hashlib.sha256(data).hexdigest()


def command(argv,cwd=ROOT,env=None,timeout=60):
    try:
        result=subprocess.run([str(x) for x in argv],cwd=cwd,env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=timeout)
        return {'argv':[str(x) for x in argv],'return_code':result.returncode,'output':result.stdout.decode('utf-8',errors='replace')}
    except (OSError,subprocess.TimeoutExpired) as error:return {'argv':[str(x) for x in argv],'return_code':None,'output':str(error)}


def image_identity(data,source,role):
    if len(data)<4120 or data[:4]!=bytes((0xe9,data[1],2,0x40)) or data[4096:4100]!=bytes((0xe9,data[4097],2,0x40)):
        raise ValueError('image is not the expected Arduino E9 4 MiB DIO / 40 MHz boot+application layout')
    if struct.unpack_from('<I',data,4112)[0]!=len(data):raise ValueError('Arduino image stored length mismatch')
    for marker in (source.encode(),PROFILE.encode(),b'Arduino-ESP8266-3.1.2',b'immutable_flash' if role=='esp8266-flash' else b'sram_bank'):
        if marker not in data:raise ValueError('compiled image lacks expected source/profile/core/role marker: '+marker.decode())
    return {'magic':'0xe9','application_offset':4096,'configured_flash_bytes':4194304,
            'image_flash_mode':'dio','image_flash_mhz':40,'source_marker_verified':True,
            'profile_marker_verified':True,'role_marker_verified':True,'core_marker_verified':True}


def validate_config(config,role):
    expanded={name:dict(values) for name,values in config};values=expanded.get('env:'+role,{})
    expected={'platform':'espressif8266@4.2.1','board':'esp12e','board_build.f_cpu':'80000000L',
              'board_build.f_flash':'40000000L','board_build.flash_mode':'dio'}
    if any(values.get(k)!=v for k,v in expected.items()) or values.get('framework')!=['arduino']:
        raise ValueError('expanded PlatformIO board/clock/framework configuration mismatch')
    if set(values.get('platform_packages',[]))!={'platformio/framework-arduinoespressif8266@3.30102.0','platformio/toolchain-xtensa@2.100300.220621'}:
        raise ValueError('expanded package pins differ from the selected SDK/toolchain')
    flags=' '.join(values.get('build_flags',[]));bit='1' if role=='esp8266-flash' else '0'
    if '-DGFX_ESP8266_FLASH_ROLE='+bit not in flags or PROFILE not in flags or values.get('extra_scripts')!=['pre:build_sources.py']:
        raise ValueError('expanded source hook/profile/role configuration mismatch')
    return values


def parse_size(output,ldscript):
    sections={}
    for line in output.splitlines():
        fields=line.split()
        if len(fields)>=2 and fields[0].startswith('.') and fields[1].isdigit():sections[fields[0]]=int(fields[1])
    if not sections or '.irom0.text' not in sections:raise ValueError('missing actual ELF section sizes')
    match=re.search(r'irom0_0_seg\s*:.+len\s*=\s*(0x[\da-f]+)',ldscript,re.I)
    if not match:raise ValueError('unresolved linker application limit')
    program=sum(sections.get(k,0) for k in ('.irom0.text','.text','.text1','.data','.rodata'))
    ram=sum(sections.get(k,0) for k in ('.data','.rodata','.bss'));limit=int(match.group(1),16)
    return {'section_bytes':sections,'application_bytes':program,'application_limit_bytes':limit,
            'ram_bytes':ram,'ram_limit_bytes':81920,'fits':program<=limit and ram<=81920}


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source',required=True)
    p.add_argument('--project',type=pathlib.Path,default=ROOT/'runtime/graphics/targets/esp8266-appliance')
    p.add_argument('--build-root',type=pathlib.Path);p.add_argument('--package-root',type=pathlib.Path,default=ROOT/'build/packages')
    p.add_argument('--platformio-home',type=pathlib.Path,default=pathlib.Path(os.environ.get('PLATFORMIO_CORE_DIR',str(pathlib.Path.home()/'.platformio'))))
    p.add_argument('--environment',action='append',choices=['esp8266-sram','esp8266-flash'])
    p.add_argument('--build-log',type=pathlib.Path);a=p.parse_args()
    if not re.fullmatch('[0-9a-f]{40}',a.source):p.error('source must be the exact 40-character commit')
    project=a.project.resolve();build=(a.build_root or project/'.pio/build').resolve();home=a.platformio_home.resolve()
    framework=home/'packages/framework-arduinoespressif8266';toolchain=home/'packages/toolchain-xtensa';platform=home/'platforms/espressif8266'
    executable_suffix='.exe' if os.name=='nt' else '';compiler=toolchain/'bin'/('xtensa-lx106-elf-gcc'+executable_suffix)
    env=dict(os.environ,PLATFORMIO_CORE_DIR=str(home),GFX_SOURCE_SHA=a.source)
    shared=[];head=command(['git','rev-parse','HEAD'])
    if head['return_code']!=0 or head['output'].strip()!=a.source:shared.append('checkout HEAD differs from requested source')
    config_receipt=command([sys.executable,'-m','platformio','project','config','-d',project,'--json-output'],env=env)
    package_receipt=command([sys.executable,'-m','platformio','pkg','list','-d',project],env=env)
    core_receipt=command([sys.executable,'-m','platformio','--version'],env=env)
    compiler_receipt=command([compiler,'--version'])
    if core_receipt['return_code']!=0 or 'version 6.1.18' not in core_receipt['output']:shared.append('PlatformIO Core is not the selected 6.1.18')
    if compiler_receipt['return_code']!=0 or '10.3.0' not in compiler_receipt['output']:shared.append('actual Xtensa compiler missing or not GCC 10.3.0')
    if package_receipt['return_code']!=0:shared.append('installed package listing unavailable')
    try:config=json.loads(config_receipt['output']) if config_receipt['return_code']==0 else None
    except ValueError:config=None
    if config is None:shared.append('expanded PlatformIO configuration unavailable')
    package_files={'espressif8266':platform/'platform.json','framework-arduinoespressif8266':framework/'package.json','toolchain-xtensa':toolchain/'package.json'}
    metadata={}
    for name,path in package_files.items():
        try:
            metadata[name]=json.loads(path.read_text())
            if metadata[name].get('version')!=EXPECTED_PACKAGES[name]:shared.append('actual package differs from pin: '+name)
        except (OSError,ValueError):shared.append('missing/invalid installed package manifest: '+name)
    source_inputs={}
    for name in INPUTS:
        path=ROOT/name
        try:
            raw=path.read_bytes();result=subprocess.run(['git','show',a.source+':'+name],cwd=ROOT,stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=15)
            exact=result.returncode==0 and raw==result.stdout
            source_inputs[name]={'sha256':digest(raw),'bytes':len(raw),'matches_source_commit':exact}
            if not exact:shared.append('source input differs from commit: '+name)
        except (OSError,subprocess.TimeoutExpired):shared.append('source input unavailable: '+name)
    core_header=framework/'cores/esp8266/core_version.h';ldscript=framework/'tools/sdk/ld/eagle.flash.4m1m.ld'
    try:
        if not re.search(r'ARDUINO_ESP8266_RELEASE\s+"3\.1\.2"',core_header.read_text()):shared.append('installed Arduino release header is not 3.1.2')
    except OSError:shared.append('installed Arduino release header missing')
    passed=True
    for role in a.environment or ['esp8266-sram','esp8266-flash']:
        out=a.package_root.resolve()/role;out.mkdir(parents=True,exist_ok=False);issues=list(shared);files={}
        def copy(path,name,required=True):
            path=pathlib.Path(path)
            if not path.is_file():
                if required:issues.append('missing artifact/input: '+str(path))
                return False
            target=out/name;target.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(path,target)
            raw=target.read_bytes();files[name]={'sha256':digest(raw),'bytes':len(raw)};return True
        for name in source_inputs:copy(ROOT/name,'inputs/'+name)
        for name,path in package_files.items():copy(path,'toolchain/'+name+'.json')
        copy(core_header,'toolchain/core_version.h');copy(ldscript,'toolchain/eagle.flash.4m1m.ld')
        copy(platform/'boards/esp12e.json','toolchain/esp12e.json')
        copy(framework/'tools/elf2bin.py','toolchain/elf2bin.py')
        copy(framework/'tools/platformio-build.py','toolchain/platformio-build.py')
        copy(framework/'bootloaders/eboot/eboot.elf','toolchain/eboot.elf')
        copy(framework/'LICENSE','toolchain/ARDUINO-LICENSE')
        copy(platform/'LICENSE','toolchain/PLATFORMIO-PLATFORM-LICENSE')
        copy(framework/'bootloaders/eboot/LICENSE','toolchain/EBOOT-LICENSE')
        if a.build_log:copy(a.build_log,'build.log')
        for name in ('firmware.bin','firmware.elf'):copy(build/role/name,name)
        for name in ('firmware.map','firmware.elf.map'):
            if (build/role/name).is_file():copy(build/role/name,name)
        commands={'platformio_version':core_receipt,'expanded_configuration':config_receipt,'installed_packages':package_receipt,'compiler_version':compiler_receipt}
        receipt={'schema':'espluster.graphics.esp8266-build.v1','measurement_class':'compiled-target-resource-observation',
            'disposition':'Experimental / Draft / HOLD','physical':False,'hardware_operated':False,'source_commit':a.source,
            'environment':role,'intended_profile':PROFILE,'board':'esp12e','actual_owned_board_identified':False,
            'requested_cpu_mhz':80,'requested_flash_mhz':40,'configured_flash_bytes':4194304,'configured_flash_mode':'dio',
            'native_psram':False,'role':'immutable_flash' if role=='esp8266-flash' else 'sram_bank',
            'sdk':'Arduino-ESP8266-3.1.2','expected_packages':EXPECTED_PACKAGES,'actual_packages':metadata,
            'source_inputs':source_inputs,'compiler':{'path':str(compiler),'sha256':digest(compiler.read_bytes()) if compiler.is_file() else None},
            'clock_measurements':None,'map_present':any(k.endswith('.map') for k in files),'checks':{}}
        try:
            if config is not None:receipt['expanded_environment']=validate_config(config,role)
        except ValueError as error:issues.append(str(error))
        binary=out/'firmware.bin';elf=out/'firmware.elf'
        if binary.is_file():
            try:receipt['checks']['image']=image_identity(binary.read_bytes(),a.source,role)
            except ValueError as error:issues.append(str(error))
        if elf.is_file():
            elf_raw=elf.read_bytes()
            if elf_raw[:4]!=b'\x7fELF' or a.source.encode() not in elf_raw:issues.append('ELF header/source marker mismatch')
            size=command([toolchain/'bin'/('xtensa-lx106-elf-size'+executable_suffix),'-A','-d',elf]);commands['elf_size']=size
            try:
                if size['return_code']!=0:raise ValueError('actual ELF size command failed')
                receipt['resources']=parse_size(size['output'],ldscript.read_text())
                if not receipt['resources']['fits']:issues.append('linked target exceeds application/RAM limit')
            except (OSError,ValueError) as error:issues.append(str(error))
            if binary.is_file():
                with tempfile.TemporaryDirectory(prefix='gfx-esp8266-reconstruct-') as directory:
                    rebuilt=pathlib.Path(directory)/'firmware.bin'
                    reconstruction=command([sys.executable,framework/'tools/elf2bin.py','--eboot',framework/'bootloaders/eboot/eboot.elf',
                        '--app',elf,'--flash_mode','dio','--flash_freq','40','--flash_size','4M','--path',toolchain/'bin','--out',rebuilt])
                    commands['elf_to_bin_reconstruction']=reconstruction
                    match=reconstruction['return_code']==0 and rebuilt.is_file() and rebuilt.read_bytes()==binary.read_bytes()
                    receipt['checks']['elf_reconstructs_identical_bin']=match
                    if not match:issues.append('installed SDK/ELF do not reconstruct the delivered BIN exactly')
        if role=='esp8266-flash':
            for name in ('flash-sequence.bin','flash-sequence.json','generated_flash_sequence.h'):copy(project/'include'/name,name)
            try:
                payload,identity=flash_reference(project/'include/flash-sequence.bin',project/'include/flash-sequence.json');receipt['flash_assets']=identity
                if not binary.is_file() or payload not in binary.read_bytes() or identity['payload_sha256'].encode() not in binary.read_bytes():issues.append('compiled image lacks the exact authentic flash payload/hash')
                if not elf.is_file() or payload not in elf.read_bytes():issues.append('compiled ELF lacks the exact authentic flash payload')
                receipt['checks']['flash_payload_and_decoded_references_verified']=True
            except (OSError,ValueError,KeyError,TypeError) as error:issues.append('flash reference validation: '+str(error))
        (out/'source.txt').write_text(a.source+'\n')
        (out/'commands.json').write_text(json.dumps(commands,indent=2)+'\n')
        (out/'expanded-config.json').write_text(json.dumps(config,indent=2)+'\n')
        receipt['issues']=issues;receipt['status']='BUILD_ONLY_MATCHED' if not issues else 'FAILED_OR_INCOMPLETE';passed=passed and not issues
        receipt['artifacts']=files;(out/'receipt.json').write_text(json.dumps(receipt,indent=2)+'\n')
        all_files=sorted(p for p in out.rglob('*') if p.is_file())
        (out/'SHA256SUMS').write_text(''.join(digest(f.read_bytes())+'  '+f.relative_to(out).as_posix()+'\n' for f in all_files))
        print(json.dumps({'environment':role,'status':receipt['status'],'package':str(out),'issues':issues}))
    raise SystemExit(0 if passed else 2)
if __name__=='__main__':main()
