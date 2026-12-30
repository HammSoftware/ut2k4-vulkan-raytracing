"""Build a standalone HTML comparison beside a collection of local Vulkan Lab reports."""
import hashlib
import json
from pathlib import Path
import argparse
import re

def read_folders(base,level="DM-VulkanLab"):
    runs=[]
    seen=set()
    for path in sorted(base.glob('*/report.json'),reverse=True):
        r=json.loads(path.read_text(encoding="utf-8-sig"))
        if r.get("map")!=level or r.get('protocol')!=1 or not r.get("summary"):
            continue
        if r.get('label') in seen:continue
        if not re.fullmatch(r'[-\w. ]+',path.parent.name):
            raise ValueError(f'Unsupported folder name {path.parent.name!r}')
        folder=path.parent.name+'/'
        tag=r['label']
        label=tag.replace('D3D11','Direct3D 11').replace('AntiDrv','OpenGL').replace('_FG',' · FG ').replace('_',' + ')
        if tag.endswith(('_FG2','_FG4')):label+='×'
        layer=r.get('layer') or {}
        keys=(r['resolution'],r['version'],r.get('map_sha256'),[(s['id'],s['name'],s['camera']) for s in r['scenes']])
        if runs and keys!=reference:continue
        reference=keys
        seen.add(tag)
        shots=[]
        for s in r['scenes']:
            image=s['image']
            if image not in (s['id']+'.png',s['id']+'.bmp') or Path(image).name!=image:
                raise ValueError('Bad image link')
            if hashlib.sha256((path.parent/image).read_bytes()).hexdigest()!=s['image_sha256']:
                raise ValueError('Bad screenshot checksum')
            shots.append([s['id'],s['name'],s['camera'],folder+image,s['fps']])
        if len(shots)!=6 or not (path.parent/'report.html').is_file():
            raise ValueError('Incomplete run')
        runs.append(dict(label=label,tag=tag,shots=shots,url=folder+'report.html',
                         fps=r['summary']['fps'],low=r['summary']['low1_fps'],p99=r['summary']['p99_ms'],
                         extra=layer.get('interpolated_presents'),total=layer.get('total_presents')))
    return sorted(runs,key=lambda r:(0 if r['tag']=='D3D11' else 1 if r['tag']=='Vulkan' else 2,r['tag']))

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('results',type=Path)
    folder=parser.parse_args().results
    level="DM-VulkanLab"
    runs=read_folders(folder,level)
    if not runs:
        # Archived runs remain readable. Never combine two different maps.
        level="DM-HammLab"
        runs=read_folders(folder,level)
    if len(runs)<2:
        print("A second profile is required for a split view.")
        return
    template=Path(__file__).with_name('compare.html').read_text(encoding='utf-8')
    template=template.replace('DM-VulkanLab',level)
    data=json.dumps(runs,ensure_ascii=False,allow_nan=False).replace('<',r'\u003c')
    (folder/'index.html').write_text(template.replace('/*DATA*/[]',data),encoding='utf-8')
    print(f"Verified {len(runs)} reports and {6*len(runs)} screenshots.")
if __name__=="__main__":main()
