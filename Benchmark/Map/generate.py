from pathlib import Path
import math,random
from hammtiles import create
from loadout import supplies
from navigation import layout
from preview import AUTHOR, DESCRIPTION
pkg="HammLabMaterials."
assets=create()
IA=pkg+"Porcelain"; GT=pkg+"Gunmetal"; BK=pkg+"Basalt"; PL=pkg+"Track"; WH=pkg+"Chalk"; LED=4194304
r=random.Random(434)
actors=[]
uses=set()
def actor(cls,**fields):
    label=fields.pop('Name', cls+str(len(actors)))
    props='\n'.join('    '+(str(v) if k=='BODY' else k+'='+str(v)) for k,v in fields.items())
    actors.append(f"  Begin Actor Class={cls} Name={label}\n{props}\n  End Actor")
def tex(m):
    if '.' in m:uses.add(m.split('.')[0])
    return m
def vec(p):return '(X=%g,Y=%g,Z=%g)'%tuple(p)
def pos(p):return ','.join('%+013.6f'%x for x in p)
def brush(faces,op='Add'):
    key='HammModel'+str(len(actors))
    poly=['Begin Brush Name='+key,'    Begin PolyList']
    for n,(points,mat,flags,u,v) in enumerate(faces):
        poly.extend([f'      Begin Polygon Texture={tex(mat)} Flags={flags} Link={n}',
          '        Origin   '+pos(points[0]),'        TextureU '+pos(u),'        TextureV '+pos(v),
          *['        Vertex   '+pos(p) for p in points],'      End Polygon'])
    poly+=['    End PolyList','   End Brush']
    if op=='Barrier':
        actor('BlockingVolume',Name='MirrorBarrier',bBlockZeroExtentTraces=False,
              BODY='\n'.join(poly),Brush=f"Model'MyLevel.{key}'")
        return
    ops={} if op=='Builder' else dict(CsgOper='CSG_'+op)
    if op=='Letter':
        # Semisolid strokes keep the signage from cutting the mirror BSP.
        ops=dict(CsgOper='CSG_Add',PolyFlags=32,Tag='"HammSoftware"')
    actor('Brush',Name='Brush'+str(len(actors)-1),**ops,BODY='\n'.join(poly),Brush=f"Model'MyLevel.{key}'")
W='HumanoidArchitecture.Bases.bas05HA'
F='HumanoidArchitecture.Floors.flr05HA'
C='HumanoidArchitecture.Ceilings.cel02HA'
def box(x,y,z,w,d,h,mat=W,op='Add',flags=0):
    a=x-w/2;b=x+w/2;c=y-d/2;e=y+d/2;l=z;t=z+h
    faces=[]
    for i,points in enumerate([
     [(a,e,l),(a,c,l),(a,c,t),(a,e,t)],[(b,c,l),(b,e,l),(b,e,t),(b,c,t)],
     [(a,c,l),(b,c,l),(b,c,t),(a,c,t)],[(b,e,l),(a,e,l),(a,e,t),(b,e,t)],
     [(a,e,l),(b,e,l),(b,c,l),(a,c,l)],[(a,c,t),(b,c,t),(b,e,t),(a,e,t)]]):
        m=mat if type(mat)==str else mat[i]
        u=(0,1,0) if i<2 else (1,0,0)
        v=(0,0,-1) if i<4 else (0,1,0)
        bits=flags
        if type(m)==tuple:
            m,u,v,bits=m
        faces.append((points,m,bits,u,v))
    brush(faces,op)
def light(x,y,z,hue=150,sat=200,bri=105,radius=32):
    actor('Light',Location=vec((x,y,z)),LightHue=hue,LightSaturation=sat,LightBrightness=bri,LightRadius=radius)
def save():
    Path('DM-VulkanLab.t3d').write_text('Begin Map\n'+'\n'.join(actors)+'\nEnd Map\n',encoding='ascii')
    imports=''.join(r'#exec TEXTURE IMPORT FILE="..\Tiles\%s.tga" PACKAGE=HammLabMaterials NAME=%s MIPS=1'%(nm,nm)+'\n' for nm in assets)
    pre='\n'.join('OBJ LOAD FILE="..\\%s\\%s.%s"'%(('StaticMeshes' if p in sm else 'Textures'),p,('usx' if p in sm else 'utx')) for p in sorted(uses) if p!='HammLabMaterials')
    Path('materials.txt').write_text(imports,encoding='ascii')
    Path('build.txt').write_text(r'OBJ LOAD FILE="..\Textures\HammLabMaterials.utx"'+'\n'+pre+r'''
MAP IMPORT FILE=..\DM-VulkanLab.t3d
SELECT NONE
MAP REBUILD
LIGHT APPLY
PATHS DEFINE
MAP SAVE FILE=..\Maps\DM-VulkanLab.ut2
MAP EXPORT FILE=..\HammOut.t3d
''',encoding='ascii')
sm=set()
actor('LevelInfo',Name='LevelInfo0',Title='"Vulkan Lab"',Author=f'"{AUTHOR}"',Song='"CTF-Orbital-Outpost"',
      Description=f'"{DESCRIPTION}"', DefaultGameType='"XGame.xDeathMatch"',IdealPlayerCountMin=1,IdealPlayerCountMax=6,KillZ=-1024)

def mesh(m,x,y,z,scale=1,yaw=0,skin=None,collide=False,rotate=False,unlit=False):
    uses.add(m.split('.')[0]);sm.add(m.split('.')[0])
    args=dict(Location=vec((x,y,z)),StaticMesh=f"StaticMesh'{m}'",DrawScale=scale,Rotation='(Yaw=%d)'%yaw)
    if not collide:args.update(bCollideActors=False,bBlockActors=False,bBlockZeroExtentTraces=False,bBlockNonZeroExtentTraces=False,bBlockKarma=False)
    if skin:
        cls,ref=skin.split(':')
        args.update({'Skins(0)':f"{cls}'{tex(ref)}'"})
    if unlit:args.update(bUnlit=True,bShadowCast=False)
    if rotate:
        # A ClientMover stops on dedicated servers. Use the rotating mesh's
        # own cross-shaped collision hull and triangle traces on both ends.
        # TriggerOpenTimed avoids running a door sequence on a player bump.
        assert collide
        args.update(Tag='"HammRotor"',BasePos=vec((x,y,z)),DrawType='DT_StaticMesh',
                    Physics='PHYS_Rotating',bFixedRotationDir=True,RotationRate='(Pitch=13000)',
                    InitialState='TriggerOpenTimed',MoverEncroachType='ME_StopWhenEncroach',
                    bWorldGeometry=True,bProjTarget=True,bUseCylinderCollision=False,
                    bCollideActors=True,bBlockActors=True,bBlockZeroExtentTraces=True,
                    bBlockNonZeroExtentTraces=True,bShadowCast=False)
    actor('Mover' if rotate else 'StaticMeshActor',**args)

def sign(x,y,z,side,ref,scale=1):
    w=512*scale;h=128*scale
    mats=[BK]*6
    mats[2 if side==1 else 3]=(ref,(-side*(.5 if ref.endswith('Target') else 1)/scale,0,0),(0,0,-1/scale),LED)
    box(x,y,z,w,8,h,mats)
def player(x,y,yaw):
    actor('PlayerStart',Location=vec((x,y,52)),Rotation='(Yaw=%d)'%yaw)
def nav(x,y):actor('PathNode',Location=vec((x,y,52)))
def ring(x,y,z,outer,inner,thick,mat,flags=0,n=16):
    for i in range(n):
        def p(j,rad,d):
            a=2*math.pi*j/n
            return (x+rad*math.cos(a),y+d,z+rad*math.sin(a))
        u=(1,0,0);v=(0,0,-1);q=(0,1,0)
        a,b,c,d=[p(j,rad,-thick/2) for j,rad in [(i,outer),(i+1,outer),(i+1,inner),(i,inner)]]
        e,f,g,h=[p(j,rad,thick/2) for j,rad in [(i,outer),(i+1,outer),(i+1,inner),(i,inner)]]
        tangent=(-math.sin((i+.5)*2*math.pi/n),0,math.cos((i+.5)*2*math.pi/n))
        radial=(tangent[2],0,-tangent[0])
        brush([([a,b,c,d],mat,flags,u,v),([e,h,g,f],mat,flags,u,v),([a,e,f,b],mat,flags,q,tangent),([d,c,g,h],mat,flags,tangent,q),
               ([a,d,h,e],mat,flags,q,radial),([b,f,g,c],mat,flags,q,radial)])

def wordmark(center,normal,width):
    """Convex letter strokes, in wall-local coordinates with Y down."""
    nx,ny=normal
    right=(ny,-nx,0)
    x,y,z=center
    metal='AW-Metals.Shaders.JunkShiny2'
    cyan=pkg+'Line2'
    # Stroke widths and tracking are shared between the three installations.
    ink='HAMM SOFTWARE'
    advances={'M':16,'W':16,' ':6}
    length=24+sum(advances.get(ch,12) for ch in ink)-2
    unit=width/length
    def stroke(points,face,edge=metal,depth=4,base=0):
        def world(u,v,d):
            s=(u-length/2)*unit
            return (x+right[0]*s+nx*d*unit,y+right[1]*s+ny*d*unit,z+(7-v)*unit)
        front=[world(u,v,depth) for u,v in points]
        back=[world(u,v,base) for u,v in points]
        down=(0,0,-1)
        sides=[(front,face,LED if face in (cyan,WH) else 0,right,down),
               (back[::-1],GT,0,right,down)]
        for i,(a,b) in enumerate(zip(front,front[1:]+front[:1])):
            along=tuple((q-p)/math.dist(a,b) for p,q in zip(a,b))
            sides.append(([a,back[i],back[(i+1)%len(back)],b],edge,
                          LED if edge==cyan else 0,along,(nx,ny,0)))
        brush(sides,'Letter')

    # Split H emblem. The live metal shows the opposite side of the hall.
    # An animated molten bridge and cyan returns edge the two uprights.
    for dx in (0,12):
        stroke([(dx+3,-2),(dx+9,-2),(dx+6,16),(dx,16)],metal,cyan,5)
        # A luminous inlay keeps the silhouette legible when the metal
        # reflects an unlit wall. Leave a polished rail along both edges.
        stroke([(dx+4.5,-2),(dx+7.5,-2),(dx+4.5,16),(dx+1.5,16)],cyan,GT,5.5,5)
    stroke([(8,4),(14,4),(13,10),(7,10)],'AW-Shaders.Steel.MoltenSteel1',GT,4)
    pen=24
    def bar(left,top,w,h):
        shape([(left,top),(left+w,top),(left+w,top+h),(left,top+h)])
    def shape(poly):
        stroke([(pen+u,v) for u,v in poly],face,metal,depth)
    face,depth=WH,4
    for ch in ink:
        if ch==' ':
            face,depth=cyan,3
        elif ch=='H':
            bar(0,0,3,14);bar(7,0,3,14);bar(3,5,4,3)
        elif ch=='A':
            bar(0,3,3,11);bar(7,3,3,11);bar(3,7,4,3)
            shape([(2,0),(8,0),(10,3),(0,3)])
        elif ch in 'MW':
            bar(0,0,3,14);bar(11,0,3,14)
            for poly in [[(3,0),(7,6),(7,11),(3,5)],[(7,6),(11,0),(11,5),(7,11)]]:
                shape(poly if ch=='M' else [(u,14-v) for u,v in reversed(poly)])
        elif ch=='S':
            bar(0,0,10,3);bar(0,3,3,3);bar(0,6,10,2.5)
            bar(7,8.5,3,2.5);bar(0,11,10,3)
        elif ch=='O':
            bar(0,0,10,3);bar(0,3,3,8);bar(7,3,3,8);bar(0,11,10,3)
        elif ch in 'FE':
            bar(0,0,3,14);bar(3,0,7,3);bar(3,5.5,6,3)
            if ch=='E':bar(3,11,7,3)
        elif ch=='T':
            bar(0,0,10,3);bar(3.5,3,3,11)
        elif ch=='R':
            bar(0,0,3,14);bar(3,0,7,3);bar(7,3,3,3);bar(3,6,7,3)
            shape([(4,9),(7.5,9),(10,14),(6.5,14)])
        pen+=advances.get(ch,12)

def branding():
    # Double-ended concourse. The instructions are a single unlit face per
    # end so the text is readable even without ray queries or the plugin.
    for side in (-1,1):
        box(side*3056,0,36,32,566,390,BK)
        for z in (44,416):
            box(side*3037,0,z,6,556,4,pkg+'Line2','Add',LED)
        for y in (-272,272):
            box(side*3037,y,48,6,8,368,GT)
        mats=[GT]*6
        mats[0 if side>0 else 1]=(pkg+'SetupGuide',(0,2*side,0),(0,0,-2),LED)
        box(side*3036,0,60,8,512,256,mats)
        wordmark((side*3040,0,365),(-side,0),520)
        light(side*2840,0,364,143,160,91,16)
    # The mirror's lintel carries both the room number and the maker's mark.
    box(0,1740,576,1040,24,144,BK)
    box(0,1724,578,1032,8,5,pkg+'Line2','Add',LED)
    sign(348,1724,610,1,pkg+'Sign2',.5625)
    wordmark((-152,1728,648),(0,-1),672)
    light(0,1512,732,143,190,103,19)

# The builder brush is the required second actor. A single main volume
# avoids coincident room cuts. The large outdoor sightline is its own cut.
box(0,0,0,64,64,64,W,'Builder')
box(0,0,0,6144,4736,896,[IA]*4+[PL,BK],'Subtract')
# The Target Painter needs 5,000 clear units plus room for its bomber.
# Leave the six indoor chambers and the gallery's horizontal footprint alone.
box(2048,-5520,0,1920,6336,6208,[GT,GT,GT,GT,PL,BK],'Subtract')
# Solid backing behind the mirror. No additional room or portal.
box(0,2088,0,1984,560,896,BK)
# Main concourse with soffit and full-height room dividers.
box(0,0,512,6144,640,384,BK)
for side in [-1,1]:
    for x in [-1024,1024]:
        box(x,side*1344,0,64,2048,896,GT)
    for x in [-2048,0,2048]:
        box(x,side*320,480,2048,64,416,BK)
        for t in [-1,1]:
            box(x+t*796,side*320,0,456,64,480,IA)
box(0,0,0,6144,224,5,GT)
for t in [-1,1]:
    box(0,t*122,0,6144,8,2,WH,'Add',LED)
    box(0,t*240,462,6144,56,50,GT)
    box(0,t*240,458,6144,18,4,WH,'Add',LED)
for i in range(-5,6):
    x=512*i
    box(x,0,484,52,424,28,GT)
    if i%2==0:light(x,0,380,155,216,104,34)
    if i%2:nav(x,0)
actor('ZoneInfo',Location=vec((0,0,384)),AmbientBrightness=22,AmbientHue=154,AmbientSaturation=208)
cr='Albatross_architecture.Misc.Alb_crate1'
sphere='DemoMeshes.KarmaPrimitives.AW-KSphere'
for idx,(x,k,hue) in enumerate([(-2048,1,19),(0,1,143),(2048,1,38),(2048,-1,96),(0,-1,225),(-2048,-1,186)],1):
    def slab(dx,dist,z,w,d,h,mat,flags=0):
        box(x+dx,k*dist,z,w,d,h,mat,'Add',flags)
    def bulb(dx,dist,z,bri,rad,color=hue,sat=180):
        light(x+dx,k*dist,z,color,sat,bri,rad)
    accent=pkg+'Line'+str(idx)
    # A good view for normal players as well as a repeatable camera path.
    player(x,k*524,16384*k)
    nav(x,k*950)
    if k==1:nav(x,0)
    sign(x,280*k,480-128,k,pkg+'Sign'+str(idx),.625)
    for side in (-1,1):
        a=side*560
        slab(a,320,0,24,80,480,GT)
        slab(a,274,0,10,12,460,accent,LED)
        slab(side*508,1344,0,10,1984,2,accent,LED)
        slab(side*704,1350,0,328,1972,8,GT)
        for b in (582,1056,1530,2004):
            if idx==2 and b>1780:continue
            slab(side*936,b,0,104,82,896,BK)
            slab(side*877,b,130,14,30,576,accent,LED)
            slab(side*799,b,740,170,82,156,GT)
            slab(side*452,b,839,664,54,57,GT)
            slab(side*452,b,830,480,24,9,WH,LED)
        end=1740 if idx==2 else 2236
        # Frame the mirror sign without crossing its lettering at eye height.
        rail=side*(608 if idx==2 else 346)
        slab(rail,(524+end)/2,560,12,end-524,10,GT)
        slab(rail,(524+end)/2,556,8,end-524,4,accent,LED)
        for b in (582,1530,2004):
            if b<end:slab(rail,b,570,8,8,269,GT)
        if idx not in (2,4):
            slab(side*726,2320,0,248,96,896,BK)
            slab(side*646,2260,44,24,24,773,accent,LED)
        bulb(side*598,1016,472,125,34,hue,151)
        bulb(side*680,1552 if idx==2 else 1996,429,132,34,hue,135)
    if idx not in (2,3,4,5):
        slab(0,2342,644,1168,52,188,GT)
        slab(0,2302,644,1152,28,8,accent,LED)
        sign(x,k*2310,674,k,pkg+'Sign'+str(idx))
    bulb(0,732,338,95,32,144,223)
    bulb(0,1550,668,126,42,144,231)
    if idx==1:
        # White baffles, a stepped alcove and opposed warm/cool emitters.
        slab(0,1750,0,952,864,38,IA)
        slab(0,1880,38,720,470,40,WH)
        for side,color,lin in [(-1,4,1),(1,147,2)]:
            slab(side*452,1760,38,50,844,522,IA)
            slab(side*424,1816,118,6,544,340,pkg+'Line'+str(lin),LED)
            slab(side*242,2070,78,246,66,294,WH)
            bulb(side*280,1652,224,176,27,color,24)
            bulb(side*340,1968,430,132,24,color,62)
        slab(0,2130,78,170,80,405,IA)
        slab(0,2048,435,540,84,38,WH)
        mesh(sphere,x,1742,195,14.7,skin='Texture:'+WH,collide=True)
        for a,b,h in [(-306,1402,141),(310,1518,213),(-154,1360,80)]:
            slab(a,b,38,121,125,h,WH)
        slab(0,1734,556,752,62,18,WH,LED)
    elif idx==2:
        # The front of a solid panel carries the opaque reflection marker.
        for side in (-1,1):slab(760*side,1766,0,464,28,896,BK)
        slab(0,1766,540,1056,28,356,BK)
        slab(0,1766,0,1056,28,48,BK)
        panel=[BK]*6
        panel[2]=(pkg+'RayMirror',(-256/1056,0,0),(0,0,-128/492),0)
        slab(0,1794,48,1056,28,492,panel)
        # Keep movement protection behind the actual BSP. Weapon traces
        # must hit the renderable panel to create UE2 impact projectors.
        box(0,1794,42,1050,20,504,BK,'Barrier')
        actors.append('') # Keep subsequent T3D names stable after removing the scripted actor.
        for z in (28,540):
            slab(0,1776,z,1096,40,20,GT)
            slab(0,1752,z+6,1072,8,8,accent,LED)
        for side in (-1,1):
            slab(538*side,1776,48,20,40,492,GT)
            slab(532*side,1752,48,8,8,492,accent,LED)
            slab(566*side,1462,8,9,580,358,'AW-Metals.Shaders.SafetyGlassShader')
            slab(566*side,1462,366,14,580,10,WH,LED)
        # Behind the benchmark camera. Its six colour bars and fine lines
        # must appear in the mirror, at a different depth from the two posts.
        sign(x,288,352,-k,pkg+'Target',.625)
        slab(0,1460,0,984,592,16,GT)
        slab(0,1460,16,960,576,3,'SC_Water.SC_WaterShader1')
        for side,number,height,tone in [(-1,1,199,1),(1,3,283,4)]:
            a=side*312
            slab(a,1344,19,116,116,18,BK)
            slab(a,1344,37,110,110,8,pkg+'Line'+str(tone),LED)
            slab(a,1344,45,82,82,height,IA)
            for j in range(number):
                slab(a,1344,45+height+16*j,82,82,10,pkg+'Line'+str(tone),LED)
                slab(a,1344,55+height+16*j,82,82,6,BK)
            bulb(a,1186,337,78,22,18 if side<0 else 96,150)
    elif idx==3:
        slab(0,1890,565,1096,52,174,BK)
        sign(x,1860,595,k,pkg+'Sign3')
        slab(0,1860,565,1072,14,9,accent,LED)
        for side in (-1,1):slab(464*side,1890,739,12,12,157,GT)
        # Deep contact shadows, repeated narrow slits and occluded corners.
        slab(0,1670,0,962,1040,24,IA)
        for i in range(8):
            slab(-397+60*i,1670,24,15,470,274+i*21,GT)
        for i in range(3):
            for j in range(3-i):
                mesh(cr,x+212+j*122,1712+i*3,84+i*120,.47,collide=True)
        for i in range(6):
            slab(390-i*94,2070,24,56,114,80+60*i,BK)
        bulb(-398,1940,440,208,37,29,177)
        bulb(278,1150,172,78,22,153,163)
    elif idx==4:
        # Long planted shooting gallery. 1,024 small independent objects,
        # no large CPU-side particle emitters, a fixed deterministic scatter.
        slab(0,1932,706,1860,138,150,BK)
        sign(x,-1858,716,k,pkg+'Sign4')
        for side in [-1,1]:
            slab(side*770,1880,0,100,136,706,GT)
            slab(side*714,1880,0,12,114,697,accent,LED)
        nav(x,-1725)
        for i in range(8):
            d=2500+i*752
            nav(x,-d)
            bulb(0,d,512,123,47,135,210)
            for side in [-1,1]:
                a=side*(615+72*(i%3))
                mesh('AntalusStatic.AntTree',x+a,-d,-2,1.05+.19*(i%4),r.randrange(65536))
                slab(side*334,d,0,18,736,7,WH,LED)
                slab(side*347,d,0,66,66,148,GT)
                slab(side*347,d,148,66,66,20,accent,LED)
                for j in range(64):
                    x0=x+side*r.randint(401,890);y0=-d-r.randint(0,621)
                    mesh('AW-2004Crystals.Crops.CrystalSpire1',x0,y0,-1,.12+r.random()*.57,r.randrange(65536))
        slab(0,8656,0,1900,64,952,GT)
        sign(x,-8618,291,k,pkg+'Target',3)
        slab(0,5540,6144,1920,6296,64,[(pkg+'Horizon',(.25,0,0),(0,.08,0),LED)]*6)
        for side in [-1,1]:
            slab(side*956,5540,560,8,6296,5584,[(pkg+'Horizon',(0,.17,0),(0,0,-512/5584),LED)]*6)
    elif idx==5:
        slab(0,1780,611,1168,54,164,BK)
        slab(0,1746,614,1152,16,10,accent,LED)
        sign(x,-1748,639,k,pkg+'Sign5',.89)
        for side in (-1,1):
            slab(496*side,1780,773,12,12,123,GT)
        # Pitch about world Y. The benchmark can reset its phase by tag.
        slab(0,2050,0,850,264,562,BK)
        slab(0,1900,0,664,76,609,GT)
        ring(x,-1780,289,281,246,98,IA,n=24)
        ring(x,-1724,289,268,255,15,accent,LED,n=24)
        mesh('ShiptechHardware.Miscellaneous.Miscfan01CS',x,-1780,289,4.4,collide=True,rotate=True)
        mesh(sphere,x,-1744,289,2.4,skin='Texture:'+accent,collide=True,unlit=True)
        for side in [-1,1]:
            for i in range(8):
                slab(side*(360+32*(i%2)),1180+i*100,0,14,29,88+46*i,WH if i%2 else accent,LED)
        bulb(130,1310,414,140,26,29,203)
        bulb(-224,1420,236,117,25,142,107)
    elif idx==6:
        # Reference gratings, animated materials, alpha and opaque surfaces.
        materials=['HumanoidArchitecture.Grates.Grt01HA-finalblend','AW-Shaders.Steel.MoltenSteel1',WH,
                   'AW-Shaders.Shaders.HiShineGlass','HumanoidArchitecture.Floors.flr03HA','AW-Metals.Shaders.JunkShiny2']
        sign(x,-2216,287,k,pkg+'Target',2)
        for i,m in enumerate(materials):
            a=i*202-505
            slab(a,1712,0,184,218,58,GT)
            slab(a,1712,58,168,198,16,pkg+'Line'+str(i+1),LED)
            slab(a,1712,74,148,158,148,m)
            slab(a,2220,32,161,42,166,m)
            if i in (0,5):slab(a,2244,287,156,96,300,m)
        bulb(0,1344,328,122,33,150,240)

# Station 05. The rotor and the two rows of luminous fins reflect in a
# walk-through pool. Cut the floor, leaving the spawn, navigation point,
# two weapon aisles and the rotor housing clear. A 20 UU step is low
# enough to walk out anywhere. No swimming volume or change of physics.
bed=[GT]*4+[(PL,(3.2,0,0),(0,32/9,0),0),GT]
box(0,-1328,-20,640,576,28,bed,'Subtract')
for side in [-1,1]:
    # A thin steel lip, cyan inlays and depth marks beneath the surface.
    box(328*side,-1328,0,16,576,2,GT)
    box(0,-1328+side*296,0,672,16,2,GT)
    box(328*side,-1328,2,4,544,1,pkg+'Line2','Add',LED)
    for i in [-1,0,1]:
        box(side*294,-1328+i*144,-20,32,5,1,pkg+'Line2','Add',LED)
# Square grid extends 8 UU under each rim. The map already uses the
# animated SC_Water material for the shallow tray below the wall mirror.
actor('FluidSurfaceInfo',Name='MotionPool',Location=vec((0,-1328,-5)),
      FluidGridType='FGT_Square',FluidGridSpacing=16,FluidXSize=42,FluidYSize=38,
      FluidHeightScale=.4,FluidSpeed=144,FluidDamping=.48,UpdateRate=72,
      FluidNoiseFrequency=0,FluidNoiseStrength='(Min=0,Max=0)',
      UTiles=2,VTiles=2,**{'Skins(0)':"Shader'"+tex('SC_Water.SC_WaterShader1')+"'"})
branding()
for kind,position,fields in supplies():
    actor(kind,Location=vec(position),**fields)
actor('IonCannon',Location=vec((2048,-5520,5800)))
# Two broad, out-of-phase disturbances instead of random single-cell impulses.
for name,p,hz,phase,strength,radius in (
        ('MotionWaveA',(-204,-1480,-5),.44,0,1.8,96),
        ('MotionWaveB',(184,-1168,-5),.61,80,1.3,112)):
    actor('FluidSurfaceOscillator',Name=name,Location=vec(p),
          FluidInfo="FluidSurfaceInfo'MyLevel.MotionPool'",Frequency=hz,
          Phase=phase,Strength=strength,Radius=radius)
# Keep the original actor names and pickup positions. PATHS DEFINE
# computes native reach specs for these anchors on a full editor bake.
walks,_=layout()
for i,((x,y),floor) in enumerate(walks.items()):
    actor('PathNode',Name=f'LabWalk{i}',Location=vec((x,y,floor+52)))
save()
print('Actors:',sum(bool(a) for a in actors),'packages:',sorted(uses))
