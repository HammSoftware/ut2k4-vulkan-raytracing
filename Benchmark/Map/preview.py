"""Embed or verify the DM-VulkanLab map browser card offline."""
import argparse
from hashlib import sha256
from pathlib import Path
import struct
import tempfile
import zlib

HERE=Path(__file__).resolve().parent
BMP=HERE/'Preview.bmp'
PREVIEW='VulkanLabPreview'
AUTHOR='Hamm Software'
DESCRIPTION=(
    'Six chambers showcase the Vulkan renderer by Hamm Software. Follow the '
    'illuminated signs to compare reflections, shadows and motion, then take '
    'aim across a field of 1,024 crystals. Explore solo or bring up to five opponents.'
)

def cache_record():
    """Individual map cache in the format used by the UT2004 browser."""
    return (
        'Map=(MapName="DM-VulkanLab",Acronym=DM,PlayerCountMin=1,PlayerCountMax=6,'
        f'FriendlyName=DM-VulkanLab.LevelSummary.Title,Author="{AUTHOR}",'
        f'ScreenShot=DM-VulkanLab.{PREVIEW},Description=DM-VulkanLab.LevelSummary.Description,'
        f'FallbackDesc="{DESCRIPTION}",FallbackName="Vulkan Lab")'
    ).encode('ascii')

def pixels(path=BMP):
    """Read the opaque, bottom-up BMP into UE2 TEXF_RGBA8 byte order."""
    data=path.read_bytes()
    offset,header,w,h,planes,bits,encoding=struct.unpack_from('<IIiiHHI',data,10)
    if (data[:2]!=b'BM' or header<40 or offset<14+header or
        (w,h,planes,bits,encoding)!=(1024,512,1,24,0) or len(data)<offset+w*h*3):
        raise ValueError('Expected an uncompressed 1024 x 512, 24-bit Windows BMP')
    top=b''.join(data[offset+y*w*3:offset+(y+1)*w*3] for y in reversed(range(h)))
    result=bytearray(b'\xff'*(w*h*4))
    for channel in range(3):result[channel::4]=top[channel::3]
    return result

def frame_rows(path,top):
    """Decode the unprofiled RGB bytes of a non-interlaced game capture."""
    data=path.read_bytes()
    if not data.startswith(b'\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR'):
        raise ValueError('Expected an in-game PNG')
    width,height,bits,kind,compression,filtering,interlace=struct.unpack_from('>2I5B',data,16)
    if (bits,kind) not in ((8,2),(8,6)) or compression or filtering or interlace:
        raise ValueError('Expected non-interlaced 8-bit RGB or RGBA')
    if not (1024<=width<=8192 and (width==2*height or (width,height)==(1920,1200))):
        raise ValueError('Use 1920 x 1200 or a 2:1 frame between 1024 and 8192 pixels wide')
    margin=height-width//2
    if top is None:top=margin//2
    if not 0<=top<=margin:raise ValueError(f'--top must be between 0 and {margin}')
    pos=8
    packed=bytearray()
    while True:
        size,name=struct.unpack_from('>I4s',data,pos)
        end=pos+8+size
        if end+4>len(data) or zlib.crc32(data[pos+4:end])!=struct.unpack_from('>I',data,end)[0]:
            raise ValueError('Damaged PNG chunk')
        if name==b'IDAT':packed.extend(data[pos+8:end])
        elif name==b'IEND':break
        elif name in (b'acTL',b'tRNS') or (pos!=8 and name[0]<97 and name!=b'PLTE'):
            raise ValueError(f'Unsupported PNG chunk {name!r}')
        pos=end+4
    channels=3 if kind==2 else 4
    pitch=channels*width
    length=(pitch+1)*height
    decoder=zlib.decompressobj()
    raw=decoder.decompress(packed,length+1)
    if len(raw)!=length or not decoder.eof or decoder.unused_data:
        raise ValueError('Invalid PNG scanline data')
    print(f'{path.name}: {width} x {height}, crop y={top}..{top+width//2-1}, PNG SHA256 {sha256(data).hexdigest()}')
    prev=bytearray(pitch+channels)
    for y in range(top+width//2):
        start=y*(pitch+1)
        mode=raw[start]
        if mode>4:raise ValueError('Unknown PNG filter')
        row=bytearray(channels)+raw[start+1:start+1+pitch]
        if mode:
            for i in range(channels,len(row)):
                a,b=row[i-channels],prev[i]
                if mode==1:v=a
                elif mode==2:v=b
                elif mode==3:v=(a+b)//2
                else:
                    c=prev[i-channels]
                    da,db,dc=abs(b-c),abs(a-c),abs(a+b-2*c)
                    v=a if da<=db and da<=dc else b if db<=dc else c
                row[i]=(row[i]+v)&255
        prev=row
        if y>=top:
            if channels==4 and row[7::4].count(255)!=width:
                raise ValueError('Expected an opaque game capture')
            yield row[channels::channels],row[channels+1::channels],row[channels+2::channels]

def frame_bitmap(path,top=None):
    """Exact integer area weights, one rounding step, no out-of-crop samples."""
    rows=list(frame_rows(path,top))
    width=len(rows[0][0])
    # Both axes use the same ratio. Measure overlap in 1/1024 source pixels.
    def taps(i):
        lo,hi=i*width,(i+1)*width
        return [(k,min(hi,(k+1)*1024)-max(lo,k*1024)) for k in range(lo//1024,(hi-1)//1024+1)]
    weights=[taps(i) for i in range(1024)]
    area=width*width
    bmp=bytearray(struct.pack('<2sI4xIIiiHHIIiiII',b'BM',54+1024*512*3,54,40,
                              1024,512,1,24,0,0,3780,3780,0,0))
    for y in reversed(range(512)):
        for column in weights:
            r=g=b=0
            for j,wy in weights[y]:
                red,green,blue=rows[j]
                for i,wx in column:
                    w=wx*wy
                    r+=w*red[i]
                    g+=w*green[i]
                    b+=w*blue[i]
            bmp.extend(((b+area//2)//area,(g+area//2)//area,(r+area//2)//area))
    return bmp

def compact(value):
    n=abs(value)
    result=bytearray([(128 if value<0 else 0)|(n&63)])
    n>>=6
    while n:
        result[-1]|=64 if len(result)==1 else 128
        result.append(n&127)
        n>>=7
    return bytes(result)

def string(value):
    b=value.encode('ascii')+b'\0'
    return compact(len(b))+b

def i32(value):return struct.pack('<i',value)

def mipmaps(bitmap):
    """Use a 2 x 2 box filter and keep every preview mip opaque."""
    for level in range(8):
        yield bitmap
        if level==7:return
        w,h=1024>>level,512>>level
        small=bytearray(b'\xff'*(w*h))
        pitch=4*w
        for y in range(0,h,2):
            for x in range(0,w,2):
                src=y*pitch+x*4
                dst=y*w+x*2
                for k in range(3):
                    i=src+k
                    small[dst+k]=(bitmap[i]+bitmap[i+4]+bitmap[i+pitch]+bitmap[i+pitch+4]+2)//4
        bitmap=small

def texture(names,offset,bitmap=BMP):
    """Store 8 mipmaps down to 8 x 4, with absolute lazy-array end offsets."""
    top=pixels(bitmap)
    def key(s):return compact(names.index(s))
    avg=bytes(sum(top[k::4])//(1024*512) for k in range(3))
    data=bytearray(key('MipZero')+b'\x2a'+key('Color')+avg+b'\x3f')
    for k,n in [('Format',5),('UBits',10),('VBits',9)]:
        data+=key(k)+bytes([1,n])
    for k,n in [('USize',1024),('VSize',512),('UClamp',1024),('VClamp',512)]:
        data+=key(k)+b'\x22'+i32(n)
    data+=key('None')+compact(8)
    for level,bitmap in enumerate(mipmaps(top)):
        w,h=1024>>level,512>>level
        size=compact(len(bitmap))
        data+=i32(offset+len(data)+4+len(size)+len(bitmap))+size+bitmap
        data+=struct.pack('<iiBB',w,h,10-level,9-level)
    return data

def embed(m):
    # Keep every existing object index and all other payloads at their original
    # offsets. UE2 lazy arrays can contain absolute file positions.
    if struct.unpack_from('<I',m.data,52)!=(1,):
        raise ValueError('Expected a single-generation editor package')
    names=m.names.copy()
    strings=bytearray(m.name_table)
    for name in (PREVIEW,'Description','Screenshot','Color','MipZero','Format',
                 'UBits','VBits','USize','VSize','UClamp','VClamp'):
        if name not in names:
            names.append(name)
            strings+=string(name)+i32(0x4070410 if name=='Color' else 0x70010)
    def key(s):return compact(names.index(s))
    imports=bytearray(m.import_table)
    refs=m.imports.copy()
    engine=-1-refs.index(('Core','Package',0,'Engine'))
    texclass=('Core','Class',engine,'Texture')
    if texclass not in refs:
        refs.append(texclass)
        imports+=key('Core')+key('Class')+i32(engine)+key('Texture')
    prefixes=m.prefixes.copy()
    bounds=[(offset,size) for kind,name,offset,size in m.exports]
    preview=[i for i,(_,name,_,_) in enumerate(m.exports,1) if name==PREVIEW]
    if preview:
        pic,=preview
        if m.exports[pic-1][0]!='Texture':raise ValueError(PREVIEW)
    else:
        pic=len(bounds)+1
        prefixes.append(compact(-1-refs.index(texclass))+compact(0)+i32(0)+key(PREVIEW)+i32(0xf0004))
        bounds.append((0,0))
    # Discard our previous metadata tail on repeated runs. Retain the bytes of
    # all geometry, lighting, paths, other exports and original package header.
    meta=[m.properties(k,n) for k,n in [('LevelInfo','LevelInfo0'),('LevelSummary','LevelSummary')]]
    changed={pic,*[i for i,_ in meta]}
    out=bytearray(m.data[:max(o+s for i,(o,s) in enumerate(bounds,1) if i not in changed)])
    description=string(DESCRIPTION)
    obj=compact(pic)
    tag=b'\x15' if len(obj)==2 else bytes([0x55,len(obj)])
    card=(key('Description')+bytes([0x5d,len(description)])+description+
          key('Screenshot')+tag+obj)
    for i,fields in meta:
        if fields['Title'][0]!='Vulkan Lab':raise ValueError('Expected DM-VulkanLab')
        offset,size=bounds[i-1]
        body=m.data[offset:offset+size]
        for _,start,end in sorted((fields[k] for k in ('Description','Screenshot') if k in fields),
                                  key=lambda f:-f[1]):
            body=body[:start-offset]+body[end-offset:]
        if not body.endswith(key('None')):raise ValueError('Invalid tagged property list')
        body=body[:-len(key('None'))]+card+key('None')
        bounds[i-1]=len(out),len(body)
        out+=body
    image=texture(names,len(out))
    bounds[pic-1]=len(out),len(image)
    out+=image
    nt=len(out)
    out+=strings
    it=len(out)
    out+=imports
    struct.pack_into('<6I',out,12,len(names),nt,len(bounds),len(out),len(refs),it)
    struct.pack_into('<II',out,56,len(bounds),len(names))
    for prefix,(offset,size) in zip(prefixes,bounds):
        out+=prefix+compact(size)+(compact(offset) if size else b'')
    # A changed release needs its own package identifier for network play.
    out[36:52]=sha256(out[:36]+out[52:]).digest()[:16]
    return out

def update(path,materials,cache):
    from verify import Package,verify
    if not __debug__:raise RuntimeError('Run without -O so package checks are enabled')
    source=Package(path)
    with tempfile.TemporaryDirectory(dir=path.parent) as tmp:
        candidate=Path(tmp)/path.name
        candidate.write_bytes(embed(source))
        record=Path(tmp)/cache.name
        record.write_bytes(cache_record())
        verify(candidate,materials,record)
        if candidate.read_bytes()!=source.data:
            candidate.replace(path)
        record.replace(cache)

def replace_picture(m,bitmap):
    """Update an already baked card without reserializing any object tables."""
    _,_,offset,size,=next(e for e in m.exports if e[:2]==('Texture',PREVIEW))
    payload=texture(m.names,offset,bitmap)
    if size!=len(payload):raise ValueError('Preview layout differs from the baked 8-mip texture')
    out=bytearray(m.data)
    out[offset:offset+size]=payload
    out[36:52]=sha256(out[:36]+out[52:]).digest()[:16]
    return out

def main():
    from verify import Package,verify
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--frame',type=Path,help='Original game PNG, 1920 x 1200 or 2:1')
    p.add_argument('--top',type=int,help='First included row, default centred')
    p.add_argument('--verify-only',action='store_true',help='Check the current map and optional capture, no writes')
    args=p.parse_args()
    if not __debug__:p.error('Run without -O so package checks are enabled')
    if args.top is not None and not args.frame:p.error('--top requires --frame')
    path,materials,cache=(HERE/name for name in ('DM-VulkanLab.ut2','HammLabMaterials.utx','DM-VulkanLab.ucl'))
    if not args.frame:
        if args.verify_only:verify(path,materials,cache)
        else:update(path,materials,cache)
        return
    frame=frame_bitmap(args.frame,args.top)
    original=BMP.read_bytes()
    if args.verify_only:
        if frame!=original:raise ValueError('Preview.bmp does not match the specified frame and crop')
        verify(path,materials,cache)
        return
    source=Package(path)
    with tempfile.TemporaryDirectory(dir=HERE) as tmp:
        candidate,bitmap=Path(tmp)/path.name,Path(tmp)/BMP.name
        bitmap.write_bytes(frame)
        result=replace_picture(source,bitmap)
        candidate.write_bytes(result)
        verify(candidate,materials,cache,bitmap=bitmap)
        if path.read_bytes()!=source.data or BMP.read_bytes()!=original:
            raise RuntimeError('Map or preview changed during conversion')
        if original!=frame:
            backup=Path(tmp)/'previous.bmp'
            backup.write_bytes(original)
            bitmap.replace(BMP)
        try:
            if source.data!=result:candidate.replace(path)
        except OSError:
            if original!=frame:backup.replace(BMP)
            raise
    print(f'{path.name} SHA256 {sha256(result).hexdigest()}')

if __name__=='__main__':main()
