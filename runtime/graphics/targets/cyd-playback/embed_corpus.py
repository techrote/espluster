#!/usr/bin/env python3
"""Strict authentic cinematic20 preset:20 distinct frames/1s,INDEX8,LZ4 only.

The generic display/tools/embed_clip.py and its default synthetic controls stay
unchanged. This helper authenticates the source corpus, creates one immutable
clip and independently reconstructs every display byte with the firmware's C
decoder. It never flashes, probes, resets or opens a serial device.
"""
from __future__ import annotations
import argparse,hashlib,json,os,pathlib,subprocess,sys,tempfile,zlib

HERE=pathlib.Path(__file__).resolve().parent
GFX=HERE.parents[1]
sys.path.insert(0,str(GFX/'display/tools'))
import embed_clip

SCALAR='1e579c617395fd44cb869ee819696d10527cc40b'
ADAPTER='7573580ba0296506f0e0ddccf39cabaf5da3944b'
DEFAULT_CLIP='crystal-run-corridor-1s-20fps'

VERIFY_SOURCE=r'''/* SPDX-License-Identifier: MIT */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include "rom_clip.h"
#include "gfx_codecs.h"
#include GFX_EMBEDDED_CLIP_HEADER
int main(void) {
#ifdef _WIN32
    if(_setmode(_fileno(stdout),_O_BINARY)==-1)return 11;
#endif
    if(GD_ROM_CLIP_COUNT!=1)return 1;
    const gd_rom_clip *c=&gd_rom_clips[0];
    if(c->width!=320||c->height!=240||c->frame_count!=20||
       c->pixel_format!=GFX_INDEX8||c->codec!=GFX_CODEC_LZ4_BLOCK||
       c->decoded_frame_bytes!=76800||!c->palette_rgb565_be)return 2;
    uint8_t *indices=malloc(76800),*wire=malloc(153600);
    if(!indices||!wire){free(indices);free(wire);return 3;}
    for(unsigned f=0;f<c->frame_count;++f) {
        if(c->offsets[f]>c->payload_bytes||c->lengths[f]>c->payload_bytes-c->offsets[f])return 4;
        size_t written=0;
        if(gfx_codec_decode(c->codec,c->payload+c->offsets[f],c->lengths[f],indices,76800,
                            76800,NULL,0,&written)!=GFX_CODEC_OK||written!=76800)return 5;
        if(gfx_codec_crc32(indices,76800)!=c->decoded_crc32[f])return 6;
        for(size_t i=0;i<76800;++i){wire[2*i]=c->palette_rgb565_be[2u*indices[i]];
            wire[2*i+1]=c->palette_rgb565_be[2u*indices[i]+1];}
        if(gfx_codec_crc32(wire,153600)!=c->reference_crc32[f])return 7;
        if(fwrite(wire,1,153600,stdout)!=153600)return 8;
        wire[(f*197u)%153600]^=1;
        if(gfx_codec_crc32(wire,153600)==c->reference_crc32[f])return 9;
    }
    free(indices);free(wire);return ferror(stdout)?10:0;
}
'''
def sha(data):return hashlib.sha256(data).hexdigest()

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--manifest',type=pathlib.Path,required=True)
    p.add_argument('--output',type=pathlib.Path,required=True)
    p.add_argument('--clip',default=DEFAULT_CLIP)
    p.add_argument('--expected-manifest-sha256')
    p.add_argument('--cc',default='cc',help='host C11 compiler for mandatory byte verification')
    a=p.parse_args();manifest_path=a.manifest.resolve();blob=manifest_path.read_bytes();m=json.loads(blob)
    if a.expected_manifest_sha256 and sha(blob)!=a.expected_manifest_sha256:p.error('manifest SHA256 mismatch')
    pins=m.get('source_pins',{})
    if pins.get('scalar')!=SCALAR or pins.get('native_adapter')!=ADAPTER:p.error('selected authentic source pins required')
    clips=[c for c in m['clips'] if c['clip_id']==a.clip]
    if len(clips)!=1:p.error('clip must resolve uniquely')
    clip=clips[0]
    if (clip.get('source_class')!='authentic-scalar-renderer' or clip.get('fps')!=20 or
        clip.get('frame_count')!=20 or len(clip['frames'])!=20 or clip.get('duration_seconds')!=1 or
        clip.get('width',m['width'])!=320 or clip.get('height',m['height'])!=240 or
        clip.get('pixel_format',m['pixel_format'])!='RGB565_BE' or clip.get('permitted_quality_losses')):
        p.error('cinematic20 requires an authentic native320x240 exact20-frame/20Hz/1s clip')
    if len({f['sha256'] for f in clip['frames']})!=20:p.error('all20referenceframes must be distinct')
    for n,f in enumerate(clip['frames']):
        if f['frame_index']!=n or f['timestamp_us']!=n*50000:p.error('frame order/timestamps must be exactly0..950000us')
    args=argparse.Namespace(manifest=manifest_path,clip=[a.clip],frames=20,format='index8',codec=['lz4_block'])
    records=embed_clip.corpus_records(args)
    if len(records)!=1 or len(records[0]['offsets'])!=20:raise RuntimeError('unexpected generated clip extent')
    # write_header emits the common receipt schema so existing tooling works.
    output=a.output.resolve();receipt=embed_clip.write_header(records,output)
    with tempfile.TemporaryDirectory(prefix='espl-cinematic20-') as tmp:
        temp=pathlib.Path(tmp);source=temp/'verify.c';binary=temp/('verify.exe' if os.name=='nt' else 'verify');source.write_text(VERIFY_SOURCE)
        command=[a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-I'+str(GFX/'include'),
                 '-I'+str(GFX/'display'),'-I'+str(GFX/'codecs'),
                 '-DGFX_EMBEDDED_CLIP_HEADER="'+str(output)+'"',str(source),
                 str(GFX/'codecs/gfx_codecs.c'),'-o',str(binary)]
        subprocess.run(command,check=True,capture_output=True)
        decoded=subprocess.run([str(binary)],check=True,capture_output=True).stdout
    if len(decoded)!=20*153600:raise RuntimeError('C verifier output extent mismatch')
    frame_receipts=[]
    for n,f in enumerate(clip['frames']):
        reference=embed_clip.authenticated_asset(manifest_path.parent,f['rgb565_be_path'],f['sha256'])
        actual=decoded[n*153600:(n+1)*153600]
        if actual!=reference:raise RuntimeError('C firmware decoder/reference byte mismatch frame'+str(n))
        frame_receipts.append({**f,'c_decoded_display_sha256':sha(actual),
            'c_decoded_display_crc32':f'{zlib.crc32(actual)&0xffffffff:08x}',
            'encoded_bytes':records[0]['lengths'][n],'exact_byte_comparison':True})
    receipt['fixture']={'id':'cinematic20-authentic-index8-lz4-v1','clip_id':a.clip,'frame_count':20,
        'distinct_reference_frames':20,'intended_fps':20,'duration_us':1000000,'loop_is_seamless':False,
        'source_pins':pins,'corpus_manifest_sha256':sha(blob),'generator_sha256':sha(pathlib.Path(__file__).read_bytes()),
        'selected_scene_metadata':{k:v for k,v in clip.items() if k!='frames'},'frames':frame_receipts}
    receipt['verification']={'measurement_class':'host_functional','method':'actual generated C header + unchanged firmware C decoder; all20expanded RGB565_BE byte arrays compared to source assets',
        'status':'PASS','verified_display_bytes':len(decoded),'corruption_negative_controls':20,
        'compiler':subprocess.check_output([a.cc,'--version'],text=True).splitlines()[0],
        'command':command,'verifier_source_sha256':sha(VERIFY_SOURCE.encode()),
        'c_decoder_sha256':sha((GFX/'codecs/gfx_codecs.c').read_bytes()),
        'c_decoder_header_sha256':sha((GFX/'codecs/gfx_codecs.h').read_bytes()),
        'codec_encoder_sha256':sha((GFX/'codecs/codec_formats.py').read_bytes())}
    output.with_suffix(output.suffix+'.json').write_text(json.dumps(receipt,indent=2)+'\n')
    print(json.dumps({'fixture':receipt['fixture']['id'],'clip':a.clip,'frames':20,'distinct_frames':20,
        'payload_bytes':len(records[0]['payload']),'palette_bytes':len(records[0]['palette']),
        'header_sha256':receipt['header_sha256'],'c_decode_exact':'PASS','physical_measurements':False}))
if __name__=='__main__':main()
