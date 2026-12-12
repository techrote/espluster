#!/usr/bin/env python3
"""Create a native-resolution photographic pan; source is NASA public-domain data.

RGB888 source quantization into canonical RGB565 is explicit. All codecs called
exact must preserve these canonical bytes, not the pre-quantized photograph.
"""
import argparse,hashlib,json,pathlib,sys,zlib
from PIL import Image

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--output',type=pathlib.Path,required=True)
    p.add_argument('--source',type=pathlib.Path,default=pathlib.Path(__file__).resolve().parents[1]/'corpus/assets/nasa-astronaut.png');a=p.parse_args()
    source=a.source.read_bytes();source_hash=hashlib.sha256(source).hexdigest()
    if source_hash!='2418889d0d83962d51facc3832b55cf1849690018a1e873d1c551146555cd02f':raise ValueError('unrecognized photographic input')
    im=Image.open(a.source).convert('RGB');a.output.mkdir(parents=True,exist_ok=True);(a.output/'assets').mkdir(exist_ok=True)
    clip={'clip_id':'nasa-astronaut-pan-1s-20fps','source_class':'photographic-public-domain','scene_id':'nasa-astronaut',
          'scene_generation':source_hash,'palette_generation':None,'width':320,'height':240,'pixel_format':'RGB565_BE',
          'fps':20,'duration_seconds':1,'frame_count':20,'permitted_quality_losses':[],
          'canonical_source_conversion':'RGB888 to RGB565, truncation R>>3 G>>2 B>>3; no scaling or filtering',
          'source_url':'https://scikit-image.org/docs/stable/api/skimage.data.html#skimage.data.astronaut','frames':[]}
    for i in range(20):
        x=192*i//19;y=136;crop=im.crop((x,y,x+320,y+240));data=bytearray()
        for r,g,b in crop.getdata():
            c=((r>>3)<<11)|((g>>2)<<5)|(b>>3);data.extend((c>>8,c&255))
        digest=hashlib.sha256(data).hexdigest();relative=f'assets/{digest}.rgb565';(a.output/relative).write_bytes(data)
        clip['frames'].append({'frame_index':i,'timestamp_us':i*50000,'rgb565_be_path':relative,'sha256':digest,
            'crc32':f'{zlib.crc32(data):08x}','decoded_bytes':len(data),'distinct_from_previous':True,'camera':None,'source_crop':[x,y,320,240]})
    manifest={'schema':'espluster.graphics.corpus.v1','measurement_class':'host-functional','physical_measurements':False,
              'width':320,'height':240,'pixel_format':'RGB565_BE','source_pins':{'photograph_sha256':source_hash,'generator_sha256':hashlib.sha256(pathlib.Path(__file__).read_bytes()).hexdigest()},
              'generator':{'argv':sys.argv},'clips':[clip],'total_frames':20,'unique_reference_assets':20}
    (a.output/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n');print(json.dumps({'manifest':str(a.output/'manifest.json'),'frames':20}))
if __name__=='__main__':main()
