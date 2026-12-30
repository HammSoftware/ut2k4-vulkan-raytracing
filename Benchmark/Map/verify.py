"""Verify the UT2004 map, native textures, lookup graph and benchmark dependencies offline."""
from collections import Counter, defaultdict
from pathlib import Path
import struct
import argparse
from preview import AUTHOR, BMP, DESCRIPTION, PREVIEW, cache_record, compact, mipmaps, pixels
from hammtiles import instructions, raster
from loadout import supplies
from navigation import actors, clear, layout, leaf, level_bsp, navfields, path_list

class Package:
    def __init__(self,path):
        self.data=path.read_bytes()
        magic,version,license,flags,names,nt,exports,et,imports,it=struct.unpack_from('<IHH7I',self.data)
        if magic != 0x9E2A83C1 or version!=128:
            raise ValueError(f'Unexpected package header in {path}')
        self.q=nt
        self.names=[]
        for i in range(names):
            n=self.index()
            b=self.read(n if n>0 else -2*n)
            self.names.append(b.decode('cp1252' if n>0 else 'utf-16le',errors='replace').rstrip('\0'))
            self.read(4)
        self.name_table=self.data[nt:self.q]
        self.q=it
        self.imports=[(self.name(),self.name(),self.integer(),self.name()) for i in range(imports)]
        self.import_table=self.data[it:self.q]
        self.q=et
        self.exports=[]
        self.prefixes=[]
        for i in range(exports):
            start=self.q
            typ=self.index()
            self.index()
            self.integer()
            name=self.name()
            self.read(4)
            self.prefixes.append(self.data[start:self.q])
            size=self.index()
            offset=self.index() if size else 0
            if size<0 or offset<0 or size+offset>len(self.data):raise ValueError(name)
            self.exports.append((self.imports[-1-typ][-1] if typ<0 else '',name,offset,size))
    def read(self,n):
        b=self.data[self.q:self.q+n]
        self.q+=n
        if len(b)!=n:raise EOFError()
        return b
    def integer(self):
        return struct.unpack('<i',self.read(4))[0]
    def index(self):
        first=self.read(1)[0]
        n=first&63
        if first&64:
            for shift in range(6,28,7):
                b=self.read(1)[0]
                n|=(b&127)<<shift
                if b<128:break
        return -n if first&128 else n
    def name(self):
        return self.names[self.index()]
    def properties(self,kind,name):
        """Tagged fields and their original byte ranges for map objects."""
        (i,offset,size),=[(j,o,s) for j,(k,n,o,s) in enumerate(self.exports,1)
                         if k==kind and n==name]
        self.q=offset
        if int.from_bytes(self.prefixes[i-1][-4:],'little')&0x02000000:
            # RF_HasStack places FStateFrame before the actor properties.
            node,state=self.index(),self.index()
            if node!=state:raise ValueError('Unexpected script state on '+name)
            self.read(12)
            if node and self.index()!=-1:raise ValueError('Active script on '+name)
        fields={}
        while True:
            start=self.q
            field=self.name()
            if field=='None':break
            info=self.read(1)[0]
            tag=info&15
            if tag==10:self.name()
            code=(info>>4)&7
            length=(1,2,4,12,16)[code] if code<5 else int.from_bytes(self.read(1<<(code-5)),'little')
            if info&128 and tag!=3:
                first=self.read(1)[0]
                if first&128:self.read(3 if first&64 else 1)
            end=self.q+(0 if tag==3 else length)
            if tag==13:
                n=self.index()
                value=self.read(n if n>=0 else -2*n).decode('cp1252' if n>=0 else 'utf-16le').rstrip('\0')
            elif tag==5:value=self.index()
            elif tag==3:value=bool(info&128)
            elif tag in (1,2):value=int.from_bytes(self.read(length),'little',signed=tag==2)
            else:value=self.read(end-self.q)
            if self.q!=end or end>offset+size:raise ValueError(field)
            fields[field]=(value,start,end)
        if self.q>offset+size or (kind!='Texture' and self.q!=offset+size):
            raise ValueError('Invalid property boundary in '+name)
        return i,fields
    def spec(self,offset,size):
        self.q=offset
        fields={}
        while True:
            field=self.name()
            if field=='None':break
            tag=self.read(1)[0]
            if tag==34:v=self.integer()
            elif tag in (0x15,0x05,0x55):
                if tag==0x55:self.read(1)
                v=self.exports[self.index()-1][1]
            elif tag&15==3:v=bool(tag&128)
            else:raise ValueError((field,tag))
            fields[field]=v
        assert self.q==offset+size
        return fields

def check_motion(m):
    """Verify the active actors, including a real rotating, collision-enabled fan."""
    _,_,start,length=next(e for e in m.exports if e[0]=='Level' and e[1]=='MyLevel')
    m.q=start
    assert m.name()=='None'
    count=m.integer()
    assert 0<count<=m.integer()
    actors=[m.index() for _ in range(count)]
    assert m.q<=start+length and all(0<=a<=len(m.exports) for a in actors)
    def active(kind,name):
        i,fields=m.properties(kind,name)
        assert actors.count(i)==1 and not fields.get('bHidden',(False,))[0] and not fields.get('bDeleteMe',(False,))[0]
        return i,fields
    def collision(fields):
        # UE2 omits properties equal to the class defaults.
        for key in ('bCollideActors','bBlockActors','bBlockZeroExtentTraces','bBlockNonZeroExtentTraces'):
            assert fields.get(key,(True,))[0] is True,key
        assert not fields.get('bUseCylinderCollision',(False,))[0]
    def mesh(fields):
        obj=fields['StaticMesh'][0]
        path=[]
        while obj<0:
            _,_,obj,name=m.imports[-1-obj]
            path.insert(0,name)
        return '.'.join(path)
    rotor,=[n for k,n,_,_ in m.exports if k=='Mover']
    _,f=active('Mover',rotor)
    collision(f)
    assert mesh(f)=='ShiptechHardware.Miscellaneous.Miscfan01CS'
    assert f['Tag'][0]==compact(m.names.index('HammRotor'))
    assert f['Location'][0]==f['BasePos'][0]==struct.pack('<fff',0,-1780,289)
    assert f['DrawScale'][0]==struct.pack('<f',4.4)
    assert f['bWorldGeometry'][0] and f['bProjTarget'][0]
    assert f['Physics'][0]==5 and f['bFixedRotationDir'][0]
    assert f['RotationRate'][0]==struct.pack('<iii',13000,0,0)
    assert f['InitialState'][0]==compact(m.names.index('TriggerOpenTimed'))
    assert f.get('MoverEncroachType',(0,))[0]==0
    caps=[]
    for kind,name,_,_ in m.exports:
        if kind!='StaticMeshActor':continue
        _,fields=m.properties(kind,name)
        if fields.get('Location',(None,))[0]==struct.pack('<fff',0,-1744,289):
            caps.append(name)
    cap,=caps
    _,f=active('StaticMeshActor',cap)
    assert mesh(f)=='DemoMeshes.KarmaPrimitives.AW-KSphere'
    collision(f)
    print('Verified rotating Mover, stock fan mesh, hub, pawn and trace collision flags.')

    check_pool(m,active)

def check_pool(m,active):
    """A real horizontal UE2 fluid grid, distinct from the mirror's BSP tray."""
    assert [n for k,n,_,_ in m.exports if k=='FluidSurfaceInfo']==['MotionPool']
    pool,fields=active('FluidSurfaceInfo','MotionPool')
    assert struct.unpack('<3f',fields['Location'][0])==(0,-1328,-5)
    assert (fields['FluidXSize'][0],fields['FluidYSize'][0])==(42,38)
    assert struct.unpack('<f',fields['FluidGridSpacing'][0])==(16.,)
    assert fields['FluidGridType'][0]==0 # FGT_Square
    assert not any(fields.get(k,(False,))[0] for k in ('bHidden','bHighDetail','bDeleteMe'))
    package=-1-m.imports.index(('Core','Package',0,'SC_Water'))
    shader=-1-m.imports.index(('Engine','Shader',package,'SC_WaterShader1'))
    assert fields['Skins'][0]==compact(1)+compact(shader)
    for k,value in dict(FluidHeightScale=.4,FluidSpeed=144,FluidDamping=.48,
                        FluidNoiseFrequency=0,UpdateRate=72).items():
        assert fields[k][0]==struct.pack('<f',value),k
    assert sum(k=='FluidSurfaceOscillator' for k,n,_,_ in m.exports)==2
    for name,p,hz,phase,strength,radius in (
            ('MotionWaveA',(-204,-1480,-5),.44,0,1.8,96),
            ('MotionWaveB',(184,-1168,-5),.61,80,1.3,112)):
        _,wave=active('FluidSurfaceOscillator',name)
        assert wave['FluidInfo'][0]==pool and wave['Location'][0]==struct.pack('<fff',*p)
        assert wave.get('Phase',(0,))[0]==phase
        for k,value in dict(Frequency=hz,Strength=strength,Radius=radius).items():
            assert wave[k][0]==struct.pack('<f',value),k
    print('Verified Motion pool, 42 x 38 fluid grid at Z=-5, two wave sources and SC_WaterShader1.')

def check_mirror(m,tex,materials):
    """Inspect the cooked level BSP, not just the editable source brush."""
    film,=[-i-1 for i,(_,k,o,n) in enumerate(m.imports)
           if o==materials and k=='Texture' and n=='RayMirror']
    guide,=[-i-1 for i,(_,k,o,n) in enumerate(m.imports)
            if o==materials and k=='Texture' and n=='SetupGuide']
    track,=[-i-1 for i,(_,k,o,n) in enumerate(m.imports)
            if o==materials and k=='Texture' and n=='Track']
    assert ('BlockingVolume','MirrorBarrier') in [(k,n) for k,n,_,_ in m.exports]
    old={'WallMirror','WallMirror0','LiveImage','PanelUV','DrawPortal','ScriptedTexture','TexEnvMap'}
    for package in (m,tex):
        used={k for _,k,_,_ in package.imports}|{n for _,_,_,n in package.imports}
        used.update(name for kind,name,_,_ in package.exports)
        used.update(kind for kind,name,_,_ in package.exports)
        assert not used&old,used&old
    assert not any(kind=='Function' for kind,_,_,_ in tex.exports)
    # The editor splits this face into several BSP nodes. Validate their
    # actual coverage in the lab world model, including internal seams.
    _,_,offset,size=max((e for e in m.exports if e[0]=='Model'),key=lambda e:e[3])
    m.q=offset
    assert m.name()=='None'
    m.read(41) # FBox, FSphere
    m.read(12*m.index()) # surface vectors
    points=[struct.unpack('<3f',m.read(12)) for _ in range(m.index())]
    nodes=defaultdict(list)
    for _ in range(m.index()):
        m.read(25) # plane, zone mask and flags
        first,surface=m.index(),m.index()
        for _ in range(5):m.index()
        m.read(18)
        count=m.read(1)[0]
        m.read(20)
        if count>=3:nodes[surface].append(range(first,first+count))
    mirrors=[]
    guides=[]
    bed=[]
    for i in range(m.index()):
        material,flags=m.index(),m.integer()
        _,_,_,_,face,brush=[m.index() for _ in range(6)]
        plane=struct.unpack('<4f',m.read(16))
        m.read(4)
        if material==guide:
            assert nodes[i] and flags&4194304
            guides.append(plane)
        if material==track and plane==(0.,0.,1.,-20.):bed.extend(nodes[i])
        if material==film:
            assert plane==(0.,-1.,0.,-1780.) and flags==0 # Lit BSP receives weapon marks
            assert face==2 and 0<brush<=len(m.exports) and m.exports[brush-1][0]=='Brush'
            mirrors.append(i)
    assert sorted(guides)==[(-1,0,0,-3032),(1,0,0,-3032)],guides
    mirror,=mirrors
    parts=nodes[mirror]
    pool_size=m.index()
    assert bed and parts and all(0<=part.start<part.stop<=pool_size for part in parts+bed)
    refs=[]
    for _ in range(max(part.stop for part in parts+bed)):
        refs.append(m.index())
        m.index() # shared edge index
    assert m.q<=offset+size
    area=0
    for part in bed:
        vertices=[points[refs[i]] for i in part]
        assert all(abs(x)<=320 and -1616<=y<=-1040 and z==-20 for x,y,z in vertices)
        area+=abs(sum(a[0]*b[1]-a[1]*b[0] for a,b in zip(vertices,vertices[1:]+vertices[:1])))/2
    # Six 32 x 5 cyan depth marks occupy the rest of the bed.
    assert abs(area-(640*576-6*32*5))<1,area
    strips=[]
    for part in parts:
        assert all(0<=refs[i]<len(points) for i in part)
        vertices=[points[refs[i]] for i in part]
        # A T-junction can add a collinear point to the bottom of the
        # panel. Verify the complete boundary and area, including seams.
        xs=[v[0] for v in vertices]
        left,right=min(xs),max(xs)
        corners={(x,1780,z) for x in (left,right) for z in (48,540)}
        assert left<right and corners<=set(vertices),vertices
        assert all(y==1780 and 48<=z<=540 and (x in (left,right) or z in (48,540))
                   for x,y,z in vertices),vertices
        edges=list(zip(vertices,vertices[1:]+vertices[:1]))
        assert all(a[0]==b[0] or a[2]==b[2] for a,b in edges)
        assert abs(sum(a[0]*b[2]-a[2]*b[0] for a,b in edges))==2*(right-left)*492
        strips.append((left,right))
    end=-528
    for left,right in sorted(strips):
        assert left==end,('Mirror gap or overlap',strips)
        end=right
    assert end==528
    print('Verified contiguous opaque 1056 x 492 RayMirror panel at Y=1780, collision and absence of scripted reflections.')

def check_signs(m,tex):
    assert 'HammSoftware' in m.names
    _,fields=tex.properties('Texture','SetupGuide')
    assert tuple(fields[k][0] for k in ('Format','USize','VSize'))==(5,1024,512)
    assert tex.index()==8
    end=tex.integer()
    assert tex.index()==1024*512*4
    pixels=tex.read(1024*512*4)
    assert tex.q==end
    # UCC changes bottom-up BGR into top-down BGRA. Compare all glyphs,
    # including both URLs, to catch stale or accidentally cropped tiles.
    bgr=raster('SetupGuide',1024,512,instructions)
    expected=b''.join(bgr[i:i+3072] for i in reversed(range(0,len(bgr),3072)))
    assert all(pixels[k::4]==expected[k::3] for k in range(3))
    print('Verified both illuminated setup boards and the full guide texture.')

def check_preview(m,cache,bitmap=BMP):
    pic,texture=m.properties('Texture',PREVIEW)
    _,_,start,size=m.exports[pic-1]
    assert tuple(texture[k][0] for k in ('Format','USize','VSize','UBits','VBits','UClamp','VClamp'))==(
        5,1024,512,10,9,1024,512)
    top=pixels(bitmap)
    assert texture['MipZero'][0]==bytes(sum(top[k::4])//(1024*512) for k in range(3))+b'\x3f'
    assert m.index()==8
    for level,expected in enumerate(mipmaps(top)):
        w,h=1024>>level,512>>level
        end=m.integer()
        assert m.index()==w*h*4
        body=m.read(w*h*4)
        assert m.q==end and struct.unpack('<iiBB',m.read(10))==(w,h,10-level,9-level)
        assert body==expected,f'Embedded image differs from Preview.bmp at mip {level}'
    assert m.q==start+size
    summary,menu=m.properties('LevelSummary','LevelSummary')
    _,actor=m.properties('LevelInfo','LevelInfo0')
    assert actor['Summary'][0]==summary and actor['DefaultGameType'][0]=='XGame.xDeathMatch'
    assert actor['Song'][0]=='CTF-Orbital-Outpost'
    for fields in (menu,actor):
        assert fields['Screenshot'][0]==pic
        assert fields['Title'][0]=='Vulkan Lab' and fields['Description'][0]==DESCRIPTION
        assert fields['Author'][0]==AUTHOR=='Hamm Software'
        assert fields['IdealPlayerCountMin'][0]==1 and fields['IdealPlayerCountMax'][0]==6
    assert cache.read_bytes()==cache_record(),f'Stale browser metadata in {cache}'
    print('Verified LevelInfo, LevelSummary and UCL with embedded 1024 x 512 preview, 8 mipmaps and description.')

def check_supplies(m):
    """Verify baked stock classes, positions and navigation markers."""
    inventory=list(supplies())
    expected={pos:(kind,fields) for kind,pos,fields in inventory}
    kinds={kind for kind,_,_ in inventory}
    assert len(expected)==len(inventory)
    markers=set()
    weapons=set()
    ammo=set()
    cannon=False
    for kind,name,_,_ in m.exports:
        if kind not in kinds and kind!='IonCannon':continue
        actor,fields=m.properties(kind,name)
        pos=struct.unpack('<3f',fields['Location'][0])
        if kind=='IonCannon':
            assert not cannon and pos==(2048,-5520,5800)
            cannon=True
            continue
        assert pos in expected,(kind,name,pos)
        wanted,props=expected.pop(pos)
        assert kind==wanted,(kind,wanted,pos)
        marker=fields['myMarker'][0]
        assert marker>0 and marker not in markers and m.exports[marker-1][0]=='InventorySpot',name
        _,spot=m.properties(*m.exports[marker-1][:2])
        assert spot.get('markedItem',spot.get('myPickupBase'))[0]==actor,name
        assert struct.unpack('<3f',spot['Location'][0])[:2]==pos[:2],name
        markers.add(marker)
        for field in ('WeaponType','PowerUp'):
            if field not in props:continue
            ref=fields[field][0]
            assert ref<0
            _,cls,parent,weapon=m.imports[-1-ref]
            assert cls=='Class' and parent<0
            path=m.imports[-1-parent][3]+'.'+weapon
            assert f"Class'{path}'".casefold()==props[field].casefold(),(name,path)
            weapons.add(path)
        if kind.endswith('Charger') and kind!='NewHealthCharger':
            assert fields['bDelayedSpawn'][0] is False,name
        if kind.endswith('AmmoPickup'):ammo.add(kind)
    assert not expected and cannon,expected
    assert len(weapons)==18 and len(ammo)==12,(weapons,ammo)
    assert len(markers)==sum(k=='InventorySpot' for k,_,_,_ in m.exports)
    print(f'Verified {len(weapons)} weapons, {len(ammo)} ammo types, 7 power-up types and {len(markers)} inventory markers.')

def check_paths(m):
    """Follow the lists used by UE2 at runtime, not just exported ReachSpecs."""
    _,active,_=actors(m)
    info,meta=m.properties('LevelInfo','LevelInfo0')
    assert meta['bPathsRebuilt'][0] and meta['bHasPathNodes'][0]
    nav=navfields(m)
    head=meta['NavigationPointList'][0]
    seen=set()
    while head:
        assert head in nav and head not in seen and active.count(head)==1
        seen.add(head)
        head=nav[head].get('nextNavigationPoint',(0,))[0]
    assert seen==set(nav)
    pos={i:struct.unpack('<3f',f['Location'][0]) for i,f in nav.items()}
    at={p[:2]:i for i,p in pos.items()}
    additions,links=layout()
    assert len(at)==len(nav) and additions.keys()<=at.keys()
    bsp=level_bsp(m)
    for xy,h in additions.items():
        i=at[xy]
        assert m.exports[i-1][0]=='PathNode' and abs(pos[i][2]-h-47)<1
        region,_,end=nav[i]['Region']
        m.q=end-len(region)
        assert m.name()=='Zone' and m.read(1)[0] in (5,21)
        assert m.exports[m.index()-1][0]=='ZoneInfo'
        assert m.name()=='iLeaf' and m.read(1)==b'\x22'
        assert leaf(bsp,pos[i])==(1,m.integer())
    specs={i:m.spec(o,s) for i,(k,n,o,s) in enumerate(m.exports,1) if k=='ReachSpec'}
    names={m.exports[i-1][1]:i for i in nav}
    adj=defaultdict(set)
    used=set()
    for i,f in nav.items():
        p=pos[i]
        h=p[2]-47
        assert clear(bsp,p,p,h+.5,h+96,25) and clear(bsp,p,p,h-.5,h-.5,25,False),p
        assert f['Level'][0]==info and not f.get('bBlocked',(False,))[0]
        distances=[]
        for r in path_list(m,f):
            assert r in specs and r not in used
            used.add(r)
            spec=specs[r]
            j=names[spec['End']]
            assert names[spec['Start']]==i and i!=j and spec['Distance']>0
            distances.append(spec['Distance'])
            # R_WALK without jumps, swimming, lifts or forced paths.
            if spec['reachFlags']==1 and spec['CollisionRadius']>=25 and spec['CollisionHeight']>=44:
                adj[i].add(j)
        assert distances==sorted(distances),p
    assert used==set(specs)
    # Confirm that every node can reach the entire graph, in both
    # directions, using only links walkable by the regular player.
    for i in nav:
        todo=[i]
        seen=set()
        while todo:
            j=todo.pop()
            if j in seen:continue
            seen.add(j)
            todo.extend(adj[j]-seen)
        assert seen==set(nav),(pos[i],set(nav)-seen)
    # The editor may prune a direct edge in favour of shorter segments.
    # Check the designed corridors against the cooked BSP independently.
    offline=any(n.startswith('LabReach') for k,n,_,_ in m.exports if k=='ReachSpec')
    for a,b in links:
        if offline:assert at[a] in adj[at[b]] and at[b] in adj[at[a]],(a,b)
        # Pool floor and lip span 23 units. The tallest step touched
        # elsewhere is 24. No jumping or swimming is required.
        low,high=(-21,3.5) if (0,-1360) in (a,b) else (-.5,24.5)
        assert clear(bsp,a,b,low,low,48,False) and clear(bsp,a,b,high,185,48),(a,b)
        # Entirely avoid the swept rotor and hub, the LIGHT sphere,
        # the SHADOW crate stack and the mirror's blocking volume.
        for left,right,bottom,top in ((-260,260,-1820,-1710),(-2166,-1930,1624,1860),
                                     (2199,2565,1651,1780),(-525,525,1784,1804)):
            assert (max(a[0],b[0])+48<left or min(a[0],b[0])-48>right or
                    max(a[1],b[1])+48<bottom or min(a[1],b[1])-48>top),(a,b)
    print(f'{len(nav)} active navigation points, {sum(map(len,adj.values()))} walking links, '
          f'{len(links)} checked corridors.')


def verify(mappath,texturepath,cache=Path(__file__).with_name('DM-VulkanLab.ucl'),*,bitmap=BMP):
    m=Package(mappath)
    tex=Package(texturepath)
    deps={name:-i-1 for i,(pkg,typ,o,name) in enumerate(m.imports) if o==0}
    assert set(deps)=={'HammLabMaterials','Engine','AW-2004Crystals','HumanoidArchitecture','AW-Metals',
                       'AW-Shaders','SC_Water','AntalusStatic','Albatross_architecture','DemoMeshes',
                       'ShiptechHardware','XGame','XPickups','XWeapons','UTClassic','Onslaught','OnslaughtFull'},deps
    required={n for a,b,o,n in m.imports if b=='Texture' and o==deps['HammLabMaterials']}
    available={name for kind,name,idx,size in tex.exports if kind=='Texture'}
    assert required<=available and len(required)>=21,(required-available,len(required))
    check_preview(m,cache,bitmap)
    check_motion(m)
    check_mirror(m,tex,deps['HammLabMaterials'])
    check_signs(m,tex)
    check_supplies(m)
    count=Counter(row[0] for row in m.exports)
    assert count['PlayerStart']==6 and not count['ClientMover']
    assert count['StaticMeshActor']>=1024 and count['Light']>=50
    check_paths(m)
    print(f"Verified {len(required)} material tiles, {count['Light']} lights, {count['StaticMeshActor']} static meshes, 1 rotor.")
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('map',type=Path,nargs='?',default=Path(__file__).with_name('DM-VulkanLab.ut2'))
    p.add_argument('materials',type=Path,nargs='?',default=Path(__file__).with_name('HammLabMaterials.utx'))
    p.add_argument('cache',type=Path,nargs='?',default=Path(__file__).with_name('DM-VulkanLab.ucl'))
    args=p.parse_args()
    verify(args.map,args.materials,args.cache)
