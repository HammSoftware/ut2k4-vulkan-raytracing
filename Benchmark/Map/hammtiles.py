"""Original procedural calibration tiles, LED strips and room labels.
Produces uncompressed TGA files using only the Python standard library.
"""
import struct, random
from pathlib import Path
palette=[(255,117,64),(81,217,243),(244,198,66),(113,237,157),(255,90,138),(160,132,255)]
labels=['LIGHT','MIRROR','SHADOW','RANGE','MOTION','SURFACE']
alphabet="0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"
letters="""0e11131519110e 040c040404040e 0e11010204081f 1e01010e01011e 02060a121f0202 1f10101e01011e 0e10101e11110e 1f010204080808 0e11110e11110e 0e11110f01010e
0e11111f111111 1e11111e11111e 0f10101010100f 1e11111111111e 1f10101e10101f 1f10101e101010 0f10101311110f 1111111f111111 0e04040404040e 0101010101110e 11121418141211 1010101010101f 111b1515111111 11191915131311 0e11111111110e 1e11111e101010 0e11111115120d 1e11111e141211 0f10100e01011e 1f040404040404 1111111111110e 11111111110a04 11111115151b11 11110a040a1111 11110a04040404 1f01020408101f""".split()
font={k:bytes.fromhex(v) for k,v in zip(alphabet,letters)}
# Preserve mixed case in the installation steps, credits and repository URL.
for c,rows in zip("abcdefghijklmnopqrstuvwxyz", """
00000e010f110f 10101e1111111e 00000f1010100f 01010f1111110f 00000e111f100e
0609081c080808 00000f11110f010e 10101e11111111 04000c0404040e 020006020202120c
101011121c1211 0c04040404040e 00001a15151515 00001e11111111 00000e1111110e
00001e11111e1010 00000f11110f0101 00001619101010 00000f100e011e 08081e08080906
0000111111130d 00001111110a04 0000111115150a 0000110a040a11 00001111110f010e
00001f0204081f""".split()):
    font[c]=bytes.fromhex(rows)
font.update({'.':[0,0,0,0,0,6,6],'-':[0,0,0,31,0,0,0],'/':[1,1,2,4,8,16,16],
             ':':[0,6,6,0,6,6,0],'>':[0,8,4,2,4,8,0]})

WEBSITE='https://www.hamm-software.com/'
REPOSITORY='https://github.com/HammSoftware/ut2k4-vulkan-raytracing'

def instructions(rect,text):
    navy,white,mint,blue=(10,18,28),(227,240,250),(100,242,207),(140,201,245)
    rect(0,0,1024,512,navy)
    rect(0,0,1024,66,(19,38,53))
    rect(0,0,9,66,mint)
    text(32,16,'VULKAN LAB',5,5,white)
    text(716,23,'RENDERER SETUP',3,3,mint)
    for i,(y,lines) in enumerate([
        (89,['Install the Vulkan renderer with the','Vulkan for UT2K4 installer.']),
        (174,['Open Settings > Vulkan in UT2004.']),
        (222,['Choose the features you want.','Try ray-traced reflections in Room 02.'])
    ],1):
        rect(32,y-1,36,32,mint)
        text(43,y+4,str(i),3,3,navy)
        for n,line in enumerate(lines):
            text(90,y+n*38,line,4,4,white)
    rect(32,312,960,2,(59,94,115))
    text(32,336,'Developed by Hamm Software',4,4,mint)
    text(32,396,WEBSITE,3,4,blue)
    text(32,450,REPOSITORY,3,4,white)

def raster(name,w,h,body):
    data=bytearray(w*h*3)
    def rect(x,y,a,b,c):
        assert x>=0 and y>=0 and x+a<=w and y+b<=h, (name,x,y,a,b)
        row=bytes(reversed(c))*a
        for line in range(h-y-b,h-y):
            offs=3*(line*w+x)
            data[offs:offs+len(row)]=row
    def text(x,y,msg,u,v,c):
        for ch in msg:
            narrow=ch in 'il.:'
            if narrow:x-=u
            if ch!=' ':
                for j,row in enumerate(font[ch]):
                    for i in range(5):
                        if row&(16>>i):rect(x+i*u,y+j*v,u,v,c)
            x+=(5 if narrow else 6)*u
    body(rect,text)
    return data

def tile(name,w,h,body):
    data=raster(name,w,h,body)
    hdr=struct.pack('<BBB5xHHHHBB',0,0,2,0,0,w,h,24,0)
    Path('Tiles',name+'.tga').write_bytes(hdr+data)
def create():
    Path('Tiles').mkdir(exist_ok=True)
    rng=random.Random(44)
    tile('SetupGuide',1024,512,instructions)
    for i,c in enumerate(palette,1):
        def label(rect,text):
            bg=(10,18,28)
            rect(0,0,512,128,bg)
            rect(2,2,126,124,c)
            rect(139,110,367,3,c)
            text(21,24,'0'+str(i),8,11,bg)
            text(153,15,'VULKAN LAB',2,2,c)
            text(153,43,labels[i-1],8,8,(230,242,250))
            for j in range(5):rect(458+j*10,14,5,14,c if j<i else (55,63,70))
        tile('Sign'+str(i),512,128,label)
        tile('Line'+str(i),32,32,lambda rect,text: rect(0,0,32,32,c))
    for name,color in [('Porcelain',(187,190,192)),('Gunmetal',(63,73,86)),('Basalt',(33,41,53)),('Track',(95,106,122)),('Chalk',(219,225,230))]:
        def floor(rect,text):
            def tone(i):return tuple(max(0,min(255,x+i)) for x in color)
            rect(0,0,256,256,tone(-29))
            rect(2,2,253,253,tone(19))
            rect(3,3,251,251,color)
            for _ in range(7900):rect(rng.randint(3,253),rng.randint(3,253),1,1,tone(rng.randint(-6,6)))
            if name in ('Track','Basalt','Gunmetal'):
                for x in (8,244):
                    for y in (8,244):rect(x,y,4,4,tone(-23))
        tile(name,256,256,floor)
    def chart(rect,text):
        for i,col in enumerate(palette):
            rect(i*42+2,3,40,52,col)
        for i in range(16):
            rect(i*16,58,16,24,(i*17,)*3)
        for i,k in enumerate([8,4,2,1]):
            for x in range(i*64,(i+1)*64,2*k):rect(x,85,k,43,(238,243,244))
    tile('Target',256,128,chart)
    def sky(rect,text):
        for y in range(512):
            t=y/512
            rect(0,y,512,1,(round(17+78*t),round(32+117*t),round(73+108*t)))
        for i in range(430):
            x,y=rng.randint(0,509),rng.randint(0,503)
            v=rng.randint(164,245)
            rect(x,y,1+(i%11==0),1+(i%11==0),(v,v,248))
    tile('Horizon',512,512,sky)
    def mirror(rect,text):
        # Brushed graphite when hardware reflection support is unavailable.
        for y in range(128):
            grain=rng.randrange(-2,3)
            shade=21+grain+round(12*(1-y/127))
            rect(0,y,256,1,(shade,shade+9,shade+16))
    tile('RayMirror',256,128,mirror)
    return [p.stem for p in sorted(Path('Tiles').glob('*.tga'))]
