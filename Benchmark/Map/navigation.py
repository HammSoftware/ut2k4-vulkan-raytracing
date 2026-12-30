"""Walking routes for DM-VulkanLab. Use the same positions for T3D and offline baking."""
import math
from pathlib import Path
import struct
import tempfile
from preview import compact, i32, string, embed

HERE=Path(__file__).resolve().parent


def layout():
    """New positions with deck height, plus two-way links to existing anchors."""
    points={}
    edges=[]
    def point(x,y,h=0):
        assert (x,y) not in points
        points[x,y]=h
        return (x,y)
    def walk(*path):
        for a,b in zip(path,path[1:]):
            assert a!=b and (b,a) not in edges and (a,b) not in edges
            edges.append((a,b))

    # A second approach on either side of the main strip. Enter each
    # room inside the clear opening, never diagonally through a jamb.
    for sign in (-1,1):
        for side in (-1,1):
            a,b,c=(point(side*x,196*sign) for x in (384,1024,1664))
            walk((0,524*sign),a,b,c,(2048*side,524*sign))
            walk(a,(512*side,0))
            walk(c,(1536*side,0))

    # From the last pickup on either deck around the back of LIGHT,
    # SHADOW and MOTION. The narrowest part is behind the 38 UU plinth,
    # the stair blocks and the rotor housing. Stay below the back sign.
    for x,sign in ((-2048,1),(2048,1),(0,-1)):
        rear=point(x,2272*sign)
        for side in (-1,1):
            def deck(y):return point(x+704*side,y*sign,8)
            walk((x+704*side,940*sign),deck(1472),deck(2112),
                 point(x+448*side,2296*sign),rear)

    # MIRROR: cross the shallow tray between its posts. Keep to the
    # inside of the glass panels, approaching from their open ends.
    for side in (-1,1):
        approach=point(side*144,1220,19)
        walk((704*side,940),point(side*410,1032),approach,point(side*144,1560,19))
        walk((0,950),approach)
    walk((-144,1560),(144,1560))

    # SURFACE: a loop behind the material blocks. The display cases
    # leave room on both sides but not between individual samples.
    front=point(-2048,-1300)
    rear=point(-2048,-2008)
    walk((-2048,-950),front)
    for side in (-1,1):
        x=-2048+740*side
        a=point(x,-1320,8)
        walk((-2048+704*side,-940),a,point(x,-2008,8),rear)
        walk(a,front)

    # MOTION: stay forward of the vanes and inside both rows of fins.
    pool=point(0,-1360,-20)
    walk((0,-950),pool)
    for side in (-1,1):
        walk((704*side,-940),point(404*side,-946),pool)

    # RANGE: pass inside the gateposts, then use an offset lane
    # between the pairs of lamps. Rejoin the original centreline in
    # each segment, with a final turnaround in front of the target.
    for side in (-1,1):
        approach=point(2048+704*side,-1408,8)
        walk((2048+704*side,-940),approach,
             point(2048+368*side,-2080),(2048,-2500))
        walk(approach,(2048,-1725))
    previous=None
    for i in range(7):
        y=-2500-i*752
        p=point(2048+176,y-376)
        walk((2048,y),p,(2048,y-752))
        if previous:walk(previous,p)
        previous=p
    target=point(2048,-8376)
    walk((2048,-7764),target)
    walk(previous,point(2048+176,-7976),target)
    return points,tuple(edges)


def level_bsp(m):
    """The level model's splitting planes, children and zone leaves."""
    _,_,m.q,_=max((e for e in m.exports if e[0]=='Model'),key=lambda e:e[3])
    assert m.name()=='None'
    m.read(41)
    for _ in range(2):m.read(12*m.index())
    planes=[]
    for _ in range(m.index()):
        plane=struct.unpack('<4f',m.read(16))
        m.read(9)
        _,_,back,front,_,_,_=[m.index() for j in range(7)]
        m.read(16)
        zones=m.read(2)
        m.read(1)
        leaves=struct.unpack('<ii',m.read(8))
        m.read(12)
        planes.append((plane,(back,front),zones,leaves))
    return planes


def leaf(bsp,pos):
    x,y,z=pos
    i=0
    while i>=0:
        (a,b,c,d),children,zones,leaves=bsp[i]
        side=int(x*a+y*b+z*c>=d)
        i=children[side]
    return zones[side],leaves[side]


def clear(bsp,start,end,bottom,top,radius,inside=True):
    """Conservative cylinder sweep. Both sides of a touched plane must be clear."""
    todo=[(0,0.,1.)]
    x,y=start[:2]
    dx,dy=end[0]-x,end[1]-y
    while todo:
        i,t0,t1=todo.pop()
        (a,b,c,d),children,zones,leaves=bsp[i]
        extent=math.hypot(a,b)*radius+abs(c)*(top-bottom)*.5
        initial=a*x+b*y+c*(bottom+top)*.5-d
        slope=a*dx+b*dy
        for side,sign in enumerate((-1,1)):
            # Intersect the interval with sign*distance(t) >= -extent.
            off=extent+sign*initial
            rate=sign*slope
            lo,hi=t0,t1
            if rate>0:lo=max(lo,-off/rate)
            elif rate<0:hi=min(hi,-off/rate)
            elif off<0:continue
            if lo>hi:continue
            if children[side]>=0:todo.append((children[side],lo,hi))
            elif bool(zones[side])!=inside:return False
    return True


def actors(m):
    level=next(i for i,e in enumerate(m.exports,1) if e[:2]==('Level','MyLevel'))
    _,_,m.q,_=m.exports[level-1]
    assert m.name()=='None'
    count=m.integer()
    assert 0<count<=m.integer()
    active=[m.index() for _ in range(count)]
    return level,active,m.q


def navfields(m):
    return {i:m.properties(k,n)[1] for i,(k,n,_,_) in enumerate(m.exports,1)
            if k in ('PathNode','PlayerStart','InventorySpot')}


def path_list(m,f):
    data,_,end=f['PathList']
    m.q=end-len(data)
    links=[m.index() for _ in range(m.index())]
    assert m.q==end
    return links


def bake(m):
    """Add walks to the already lit map. Keep all existing UE object indices."""
    points,edges=layout()
    bsp=level_bsp(m)
    nav=navfields(m)
    positions={i:struct.unpack('<3f',f['Location'][0]) for i,f in nav.items()}
    at={p[:2]:i for i,p in positions.items()}
    if points.keys()<=at.keys():return m.data
    assert len(at)==len(nav)==76 and not points.keys()&at.keys()
    level,active,tail=actors(m)
    info,meta=m.properties('LevelInfo','LevelInfo0')
    head=meta['NavigationPointList'][0]
    # The source contains one embedded preview at the very end. embed()
    # will restore it with corrected absolute offsets and refresh the GUID.
    pic=next(o for k,n,o,s in m.exports if k=='Texture' and n=='VulkanLabPreview')
    assert all(o+s<=pic for k,n,o,s in m.exports if k!='Texture')
    buf=bytearray(m.data[:pic])
    original=m.exports.copy()
    def key(name):return compact(m.names.index(name))
    def body(i):
        _,_,o,s=original[i-1]
        return m.data[o:o+s]
    def put(i,data):
        kind,name,_,_=m.exports[i-1]
        m.exports[i-1]=(kind,name,len(buf),len(data))
        buf.extend(data)
    def create(template,name):
        kind,old,_,_=original[template-1]
        assert name not in m.names
        m.names.append(name)
        m.name_table+=string(name)+i32(0x70010)
        prefix=m.prefixes[template-1]
        assert prefix.endswith(key(old)+prefix[-4:])
        m.prefixes.append(prefix[:-len(key(old))-4]+key(name)+prefix[-4:])
        m.exports.append((kind,name,0,0))
        return len(m.exports)
    def rewrite(i,fields,changes):
        data=body(i)
        offset=original[i-1][2]
        for k in sorted(changes,key=lambda k:-fields[k][1]):
            _,start,end=fields[k]
            data=data[:start-offset]+key(k)+changes[k]+data[end-offset:]
        return data
    def ref(i):
        value=compact(i)
        assert len(value)==2
        return b'\x15'+value
    node=at[0,950]
    spec=path_list(m,nav[node])[0]
    first=len(m.exports)+1
    for j,(xy,h) in enumerate(points.items()):
        i=create(node,f'LabWalk{j}')
        at[xy]=i
        positions[i]=(*xy,h+47)
        active.append(i)
    distances={i:m.spec(o,s)['Distance'] for i,(k,n,o,s) in enumerate(original,1) if k=='ReachSpec'}
    links={}
    for a,b in edges:
        for i,j in ((at[a],at[b]),(at[b],at[a])):
            r=create(spec,'LabReach'+str(len(m.exports)+1))
            d=int(math.dist(positions[i],positions[j]))
            assert 0<d<=1024
            distances[r]=d
            put(r,key('Distance')+b'\x22'+i32(d)+key('Start')+ref(i)+key('End')+ref(j)+
                key('CollisionRadius')+b'\x22'+i32(48)+key('CollisionHeight')+b'\x22'+i32(80)+
                key('reachFlags')+b'\x22'+i32(1)+key('None'))
            links.setdefault(i,[]).append(r)
    for i in sorted(links):
        extra={}
        if i<first:
            source=i
            links[i]=path_list(m,nav[i])+links[i]
        else:
            source=node
            # This room uses a single ZoneInfo. Copy its reference, but
            # resolve the BSP leaf for each new NavigationPoint individually.
            zone,index=leaf(bsp,positions[i])
            assert zone==1 and index>=0
            raw=nav[node]['Region'][0]
            assert raw[4:6]==key('iLeaf')+b'\x22' and raw[10:]==key('ZoneNumber')+b'\x01\x01\x00'
            extra['Region']=b'\x5a'+key('PointRegion')+bytes([len(raw)])+raw[:6]+i32(index)+raw[10:]
            extra['Location']=b'\x3a'+key('Vector')+struct.pack('<3f',*positions[i])
            extra['nextNavigationPoint']=ref(head)
            head=i
        links[i].sort(key=distances.get)
        data=compact(len(links[i]))+b''.join(map(compact,links[i]))
        extra['PathList']=b'\x59'+bytes([len(data)])+data
        put(i,rewrite(source,nav[source],extra))
    put(info,rewrite(info,meta,{'NavigationPointList':ref(head)}))
    put(level,key('None')+i32(len(active))*2+b''.join(map(compact,active))+
        m.data[tail:sum(original[level-1][2:])])
    m.data=bytes(buf)
    return embed(m)


def update(path):
    from verify import Package,verify
    if not __debug__:raise RuntimeError('Run without -O so path checks are enabled')
    with tempfile.TemporaryDirectory(dir=path.parent) as tmp:
        candidate=Path(tmp)/path.name
        candidate.write_bytes(bake(Package(path)))
        verify(candidate,HERE/'HammLabMaterials.utx')
        if candidate.read_bytes()!=path.read_bytes():candidate.replace(path)


if __name__=='__main__':
    update(HERE/'DM-VulkanLab.ut2')
