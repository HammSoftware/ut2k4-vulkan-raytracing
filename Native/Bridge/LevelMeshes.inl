// SPDX-License-Identifier: MPL-2.0
// UE2 level geometry. Include after Renderer.h and LevelBsp.inl.
#pragma once
#include <map>

namespace utvk::level::meshes {

struct Point {
    float x=0, y=0, z=0;
};
inline Point point(Reader& r) {
    Point p{r.f32(),r.f32(),r.f32()};
    check(std::abs(p.x)<1e7f && std::abs(p.y)<1e7f && std::abs(p.z)<1e7f);
    return p;
}

struct Placement {
    int mesh=0, lighting=0;
    bool hidden=false, unlit=false;
    bool castsShadow=true, worldGeometry=true;
    bool staticLighting=false, dynamicLights=true;
    int mover=0;
    int zone=0;
    Point location, pivot, scale{1,1,1};
    float yaw=0, pitch=0, roll=0;
    std::vector<int> skins;
};

inline Placement placement(const LevelPackage& map, const Entry& entry,bool locker=false) {
    auto r=map.reader(entry);
    if(entry.flags & 0x02000000u) { // RF_HasStack: node, state, probe mask, latent action, code offset
        int node=r.compact();
        r.compact();
        r.skip(12);
        if(node) r.compact();
    }
    Placement a;
    float scale=1;
    if(locker){
        // XWeapons.WeaponLocker defaults live in XWeapons.u. Individual
        // UT2 actors serialize only properties changed from these values.
        scale=.5f;
        a.scale={1.25f,1.25f,1.f};
        a.pivot={0,0,105};
    }
    properties(map,r,[&](const std::string& field,unsigned type,Reader data) {
        if(field=="StaticMesh"){
            a.mesh=data.compact();
            if(locker&&!a.mesh)a.hidden=true; // Explicitly cleared override.
        }
        else if(locker&&field=="DrawType")a.hidden|=data.u8()!=8; // DT_StaticMesh
        else if(locker&&field=="bStatic")a.hidden|=(type&128u)==0;
        else if(field=="StaticMeshInstance") a.lighting=data.compact();
        // A saved map can still export deleted actors (including a whole
        // obsolete cave floor on Lostfaith). Never put those in the BLAS.
        else if(field=="bHidden" || field=="bOnlyOwnerSee" || field=="bDeleteMe" || field=="bPendingDelete")
            a.hidden|=(type&128u)!=0;
        else if(field=="bUnlit") a.unlit=(type&128u)!=0;
        else if(field=="bShadowCast") a.castsShadow=(type&128u)!=0;
        else if(field=="bStaticLighting") a.staticLighting=(type&128u)!=0;
        else if(field=="bUseDynamicLights") a.dynamicLights=(type&128u)!=0;
        else if(field=="bWorldGeometry") a.worldGeometry=(type&128u)!=0;
        else if(field=="Location") a.location=point(data);
        else if(field=="Region"){
            try{
                properties(map,data,[&](const std::string& name,unsigned,Reader r){
                    if(name=="Zone")a.zone=r.compact();
                });
            }catch(const std::exception&){} // Region can be absent or stale.
        }
        else if(field=="PrePivot") a.pivot=point(data);
        else if(field=="DrawScale") scale=data.f32();
        else if(field=="DrawScale3D") a.scale=point(data);
        else if(field=="Rotation") {
            constexpr float unit=6.28318530718f/65536.f;
            a.pitch=float(data.u32()&65535u)*unit;
            a.yaw=float(data.u32()&65535u)*unit;
            a.roll=float(data.u32()&65535u)*unit;
        } else if(field=="Skins") {
            auto n=data.count(1);
            check(n<=256);
            a.skins.resize(n);
            for(auto& ref:a.skins) ref=data.compact();
        }
    });
    a.scale={a.scale.x*scale,a.scale.y*scale,a.scale.z*scale};
    check(std::abs(a.scale.x)<1e5f && std::abs(a.scale.y)<1e5f && std::abs(a.scale.z)<1e5f);
    return a;
}

// A FluidSurfaceInfo can simulate blood, lava, grates or sludge. Register
// the actual water skins and the placement of each horizontal sheet once
// per map. A shared texture or a similarly named particle is not enough.
template<class Add>
void waterSurfaces(const LevelPackage& map,Add add) {
    using D=utvk::Draw;
    for(size_t i=0;i<map.exports.size();++i){
        try {
            const auto& kind=map.className(int(i+1));
            const bool river=kind=="xProcMesh";
            if(!river&&kind!="FluidSurfaceInfo")continue;
            const auto a=placement(map,map.exports[i]);
            if(a.hidden||a.skins.empty()||!a.skins.front()||
               std::abs(std::sin(a.pitch))>.12f||std::abs(std::sin(a.roll))>.12f)continue;
            const int ref=a.skins.front();
            const auto& type=map.className(ref);
            const bool glacier=ref>0&&map.object(ref).outer>0&&map.objectName(map.object(ref).outer)=="Base"&&
                               !_wcsicmp(map.path.stem().wstring().c_str(),L"AS-Glacier");
            if(!(glacier&&type=="ColorModifier")&&type!="Shader"&&type!="FinalBlend"&&type!="TexScaler"&&type!="TexRotator"&&
               type!="TexPanner"&&type!="TexOscillator")continue;
            const auto& token=map.objectName(ref);
            std::string id=token;
            for(auto& c:id)if(c>='A'&&c<='Z')c=char(c+32);
            auto contains=[&](const char* text){return id.find(text)!=std::string::npos;};
            if(river){
                if(id!="river-finalblend")continue;
            }else if(!contains("water")||contains("fall")||contains("mist")||contains("spray")||
                     contains("steam")||contains("splash")||contains("lava")||contains("blood")||
                     contains("slime")||contains("oil")||contains("fog")||contains("vapor"))continue;
            unsigned flags=D::ReflectWater;
            if(id=="pc_azwatershader")flags|=D::FoamWater;
            else if(glacier&&(id=="darkwater"||id=="myoscwater"))flags|=D::IceMaterial|D::RiverWater;
            else if(id=="cp_watertest1"&&ref<0&&map.object(ref).outer<0&&
                    map.objectName(map.object(ref).outer)=="Shaders"&&
                    map.objectName(map.object(map.object(ref).outer).outer)=="H_E_L_Ltx"&&
                    !_wcsicmp(map.path.stem().wstring().c_str(),L"DM-Icetomb"))flags|=D::IceMaterial;
            else if(id=="grenshinwater"){
                const int group=map.object(ref).outer;
                if(group&&map.objectName(group)=="Cubes"&&
                   map.objectName(map.object(group).outer)=="DEBonusTextures")flags|=D::ShallowWater;
            }
            else if(id=="finalwater"&&ref>0&&map.object(ref).outer>0&&
                    map.objectName(map.object(ref).outer)=="fluid")flags|=D::RiverWater|D::SewerWater;
            else if(river||contains("river")||contains("dark")||contains("mud")||contains("murk")||
                    contains("swamp")||contains("sewage"))flags|=D::RiverWater;
            add(token,flags,a.location);
        }catch(const std::exception&){continue;} // Ignore an unsupported skin, keep the rest of the level.
    }
}

struct Section {
    bool strip;
    std::size_t start, triangles;
    std::uint32_t color;
    bool blended;
    const Coverage* coverage=nullptr;
    RayUV tile{};
};
struct UV { float u,v; };
struct Mesh {
    std::vector<Point> positions;
    std::vector<std::uint16_t> indices;
    std::vector<Section> sections;
    std::vector<UV> uv;
};

// Read the same render streams used by UE2. Collision hulls, raw editor
// triangles and the optional padding after the last section are irrelevant.
inline Mesh geometry(const LevelPackage& p,const Entry& entry,MaterialColors& colors,bool textured=false) {
    auto r=p.reader(entry);
    std::vector<int> materials;
    properties(p,r,[&](const std::string& key,unsigned,Reader data){
        if(key!="Materials") return;
        auto n=data.count(1);
        check(n<=256);
        materials.resize(n);
        for(auto& material:materials) {
            properties(p,data,[&](const std::string& name,unsigned,Reader field){
                if(name=="Material") material=field.compact();
            });
        }
    });
    r.skip(41); // UPrimitive bounds
    Mesh m;
    auto sections=r.count(14);
    check(sections && sections<=256);
    for(std::size_t i=0;i<sections;++i) {
        auto strip=r.u32();
        check(strip<=1);
        auto first=r.u16();
        r.skip(6); // min/max vertex and original face count
        auto primitives=r.u16();
        int material=i<materials.size()?materials[i]:0;
        bool blended=false;
        const Coverage* coverage=nullptr;
        RayUV tile{};
        auto color=colors.color(p,material,textured?&tile:nullptr,&blended,&coverage);
        m.sections.push_back({strip!=0,first,primitives,color,blended,coverage,tile});
    }
    r.skip(25); // FBox
    const auto n=r.count(24);
    check(n && n<=131072);
    m.positions.reserve(n);
    for(std::size_t i=0;i<n;++i) {
        m.positions.push_back(point(r));
        r.skip(12); // vertex normal
    }
    r.skip(4); // stream revision
    for(int i=0;i<2;++i) r.skip(4*r.count(4)+4); // colours with and without alpha
    auto channels=r.count(9);
    check(channels<=8);
    for(std::size_t i=0;i<channels;++i){
        const auto count=r.count(8);
        const auto* data=r.take(8*count);
        if(!i&&count==n){
            m.uv.resize(n);
            std::memcpy(m.uv.data(),data,n*sizeof(UV));
        }
        r.skip(8); // coordinate set and revision
    }
    auto count=r.count(2);
    check(count && count<=1'000'000);
    m.indices.resize(count);
    std::memcpy(m.indices.data(),r.take(2*count),2*count);
    for(const auto& section:m.sections) {
        auto length=section.strip?section.triangles+2:section.triangles*3;
        check(section.start<=count && length<=count-section.start);
        for(std::size_t i=0;i<length;++i) check(m.indices[section.start+i]<n);
    }
    return m;
}

// Simplify the opaque raster surface at load time. All indices keep pointing
// to original corners so we can reproduce the actual skin and vertex lighting
// of a matching draw, including instances with negative scale.
inline void distantSection(RayMaterials::Section& part,const RayVertex* p,
                           const uint16_t* source,bool flipped,const UV* uv=nullptr){
    part.lod={};
    const unsigned n=part.count;
    if(n<240||n>65535||n%3)return;
    auto id=[&](unsigned i){return source[flipped&&i%3?i/3*3+3-i%3:i];};
    auto next=[](unsigned i){return i%3==2?i-2:i+1;};
    auto dist2=[&](unsigned i,unsigned j){
        float x=p[i].x-p[j].x,y=p[i].y-p[j].y,z=p[i].z-p[j].z;
        return x*x+y*y+z*z;
    };
    float lo[3]={p->x,p->y,p->z},hi[3]={p->x,p->y,p->z};
    bool small=false;
    for(unsigned i=0;i<n;++i){
        small|=dist2(i,next(i))<=64.f;
        float pos[]={p[i].x,p[i].y,p[i].z};
        for(unsigned k=0;k<3;++k){lo[k]=std::min(lo[k],pos[k]);hi[k]=std::max(hi[k],pos[k]);}
    }
    if(!small)return;
    for(unsigned k=0;k<3;++k){
        part.centre[k]=(lo[k]+hi[k])*.5f;
        part.extent[k]=(hi[k]-lo[k])*.5f;
    }

    // Open edges, split UV/normal seams and non-manifold edges never move.
    // Key by source index, never just position. Preserve both edge directions.
    struct Node {
        unsigned head=~0u,degree=0;
        uint16_t dest=65535;
        bool boundary=false,locked=false;
        float error=0;
    };
    std::vector<Node> nodes(1u+*std::max_element(source,source+n));
    std::vector<uint64_t> edges;
    std::vector<uint16_t> active(n);
    edges.reserve(n);
    for(unsigned i=0;i<n;++i){
        active[i]=uint16_t(i);
        uint64_t a=id(i),b=id(next(i));
        edges.push_back((std::min(a,b)<<17)|(std::max(a,b)<<1)|(a>b));
    }
    std::sort(edges.begin(),edges.end());
    for(unsigned i=0,j;i<n;i=j){
        for(j=i+1;j<n&&(edges[i]>>1)==(edges[j]>>1);++j){}
        if(j!=i+2||edges[i]==edges[i+1])
            nodes[edges[i]>>17].boundary=nodes[(edges[i]>>1)&65535u].boundary=true;
    }
    auto normal=[&](unsigned a,unsigned b,unsigned c){
        const auto x=p[b].x-p[a].x,y=p[b].y-p[a].y,z=p[b].z-p[a].z;
        const auto u=p[c].x-p[a].x,v=p[c].y-p[a].y,w=p[c].z-p[a].z;
        return Point{y*w-z*v,z*u-x*w,x*v-y*u};
    };
    auto area=[&](unsigned a,unsigned b,unsigned c){
        const auto& x=uv[id(a)];const auto& y=uv[id(b)];const auto& z=uv[id(c)];
        return (y.u-x.u)*(z.v-x.v)-(y.v-x.v)*(z.u-x.u);
    };
    std::vector<unsigned> link(n);
    auto node=[&](unsigned i)->Node&{return nodes[id(active[i])];};
    // Measure displacement normal to the incident planes. Short tangential
    // moves on a rounded cushion can cost much less than moving a sharp
    // corner by the same amount. Cap the tangential travel as well.
    auto deviation=[&](unsigned from,unsigned to,float d2){
        float worst=.0625f*d2;
        const auto& a=p[active[from]];const auto& b=p[active[to]];
        for(auto i=node(from).head;i!=~0u;i=link[i]){
            auto f=normal(active[i],active[next(i)],active[next(next(i))]);
            float h=f.x*(b.x-a.x)+f.y*(b.y-a.y)+f.z*(b.z-a.z);
            float len2=f.x*f.x+f.y*f.y+f.z*f.z;
            if(len2>0)worst=std::max(worst,h*h/len2);
        }
        return std::sqrt(worst);
    };
    // Keep the topology of each one-ring. Exactly the two incident faces
    // should disappear, with no pinched neighbours or flipped triangles.
    auto safe=[&](unsigned from,unsigned to){
        unsigned common=0,removed=0;
        for(auto i=node(from).head;i!=~0u;i=link[i]){
            auto b=next(i),c=next(b);
            for(auto j=node(to).head;j!=~0u;j=link[j]){
                auto r=next(j);
                if(id(active[b])==id(active[r])||id(active[b])==id(active[next(r)])){
                    if(++common>2)return false;
                    break;
                }
            }
            if(id(active[b])==id(active[to])||id(active[c])==id(active[to])){
                ++removed;continue;
            }
            auto a=active[i],t=active[to],u=active[b],v=active[c];
            const auto o=normal(a,u,v),r=normal(t,u,v);
            // Reject near-collinear slivers too. A nominally flat triangle
            // can otherwise pass a strict sign test by roundoff alone.
            if(!(o.x*r.x+o.y*r.y+o.z*r.z>.05f*(o.x*o.x+o.y*o.y+o.z*o.z)))return false;
            if(uv){
                float old=area(a,u,v);
                if(old!=0&&!(old*area(t,u,v)>.05f*old*old))return false;
            }
        }
        return common==2&&removed==2;
    };
    float error=0;
    for(unsigned level=0;level<2;++level){
        // Count is a target. Stop early if the displacement bound, topology
        // or seams preclude a safe collapse. The bound includes all passes.
        const float limit=level?2.f:.96f;
        const unsigned target=n*(level?15:48)/100;
        for(unsigned pass=0;pass<8&&active.size()>target;++pass){
            for(auto& a:nodes){a.head=~0u;a.degree=0;a.locked=false;a.dest=65535;}
            for(unsigned i=0;i<active.size();++i){
                auto& a=node(i);
                link[i]=a.head;a.head=i;++a.degree;
            }
            unsigned removed=0;
            for(unsigned k=0;k<active.size()&&active.size()-removed>target;++k){
                auto& a=node(k);
                if(a.boundary||a.locked||a.degree<3||a.degree>32)continue;
                float best=limit;
                unsigned dest=~0u;
                for(auto i=a.head;i!=~0u;i=link[i]){
                    unsigned j=next(i);
                    auto& b=node(j);
                    if(&a==&b||b.locked||b.degree>32||(a.degree==3&&b.degree==3&&!b.boundary))continue;
                    float d2=dist2(active[i],active[j]);
                    if(!(d2>0&&d2<=16.f*limit*limit))continue;
                    float d=deviation(i,j,d2)+a.error;
                    if(d<=best&&safe(k,j)){best=d;dest=j;}
                }
                if(dest==~0u){a.locked=true;continue;}
                a.dest=active[dest];a.locked=true;
                auto& b=node(dest);
                b.error=std::max(b.error,best);
                error=std::max(error,best);
                // No other collapse in this pass can alter an affected face.
                for(auto i=a.head;i!=~0u;i=link[i]){
                    node(next(i)).locked=true;
                    node(next(next(i))).locked=true;
                }
                removed+=6;
            }
            if(!removed)break;
            unsigned out=0;
            for(unsigned i=0;i<active.size();i+=3){
                uint16_t tri[3];
                for(unsigned j=0;j<3;++j){
                    auto d=node(i+j).dest;
                    tri[j]=d==65535?active[i+j]:d;
                }
                if(id(tri[0])==id(tri[1])||id(tri[1])==id(tri[2])||id(tri[2])==id(tri[0]))continue;
                for(auto t:tri)active[out++]=t;
            }
            if(!out||out+removed!=active.size())return;
            active.resize(out);
        }
        const auto prior=level&&!part.lod[0].corners.empty()?part.lod[0].corners.size():n;
        if(active.size()*100<=prior*95){
            part.lod[level].corners=active;
            part.lod[level].error=error+.016f;
        }
    }
}

// Instance colours are BGRA. Use a gentle per-channel tint. Fully black
// entries are also emitted for meshes with missing baked lighting.
inline const std::uint8_t* lighting(const LevelPackage& map,const Placement& a,std::size_t count) {
    if(a.unlit || a.lighting<=0) return nullptr;
    try {
        if(map.className(a.lighting)!="StaticMeshInstance") return nullptr;
        auto r=map.reader(map.object(a.lighting));
        skipProperties(map,r);
        if(r.count(4)==count) return r.take(count*4);
    } catch(const std::exception&) {}
    return nullptr;
}
inline std::uint32_t tint(std::uint32_t rgb,const std::uint8_t* light) {
    if(!light || !(light[0]|light[1]|light[2])) return rgb;
    auto channel=[&](unsigned i) {
        unsigned c=(rgb>>(8*i))&255u;
        return std::min(255u,(c*(192u+light[2-i]/2u)+128u)/256u)<<(8*i);
    };
    return 0xff000000u|channel(0)|channel(1)|channel(2);
}

// Approximate the silhouette of a masked leaf card once at level load.
// Split only triangles spanning several mask texels. Adjacent covered
// children collapse back into the parent to keep the solid BLAS small.
struct CardPoint { RayVertex p; UV uv; };
inline CardPoint middle(const CardPoint& a,const CardPoint& b){
    return {{(a.p.x+b.p.x)*.5f,(a.p.y+b.p.y)*.5f,(a.p.z+b.p.z)*.5f,a.p.color},
            {(a.uv.u+b.uv.u)*.5f,(a.uv.v+b.uv.v)*.5f}};
}
inline bool card(const Coverage& mask,CardPoint a,CardPoint b,CardPoint c,unsigned depth,
                 std::vector<RayVertex>& out,std::size_t limit,std::size_t& splits){
    if(limit-out.size()<3)return false;
    const auto span=[](UV x,UV y){return std::max(std::abs(x.u-y.u),std::abs(x.v-y.v));};
    if(depth&&splits&&std::max({span(a.uv,b.uv),span(b.uv,c.uv),span(c.uv,a.uv)})>7.f/32.f){
        --splits;
        const auto start=out.size();
        const auto ab=middle(a,b),bc=middle(b,c),ca=middle(c,a);
        bool full=card(mask,a,ab,ca,depth-1,out,limit,splits);
        full&=card(mask,ab,b,bc,depth-1,out,limit,splits);
        full&=card(mask,ca,bc,c,depth-1,out,limit,splits);
        full&=card(mask,ab,bc,ca,depth-1,out,limit,splits);
        if(!full)return false;
        out.resize(start);
    }else if(!mask.visible((a.uv.u+b.uv.u+c.uv.u)/3.f,(a.uv.v+b.uv.v+c.uv.v)/3.f))return false;
    out.push_back(a.p);out.push_back(b.p);out.push_back(c.p);
    return true;
}

inline void append(const LevelPackage& map,const Placement& a,const Mesh& mesh,
                   std::vector<RayVertex>& out,std::size_t limit,MaterialColors& colors,
                   std::size_t& splits,RayMaterials* mirrorSurface=nullptr,RayMaterials* wall=nullptr,
                   RayMaterials* sections=nullptr,bool rasterOnly=false) {
    // UE2 applies PrePivot in local space before non-uniform scaling and rotation.
    float sp=std::sin(a.pitch),cp=std::cos(a.pitch),sy=std::sin(a.yaw),cy=std::cos(a.yaw);
    float sr=std::sin(a.roll),cr=std::cos(a.roll);
    Point x{cp*cy,cp*sy,sp}, y{sr*sp*cy-cr*sy,sr*sp*sy+cr*cy,-sr*cp},
          z{-cr*sp*cy-sr*sy,cy*sr-cr*sp*sy,cr*cp};
    auto light=lighting(map,a,mesh.positions.size());
    auto vertex=[&](std::uint16_t index,std::uint32_t color){
        const auto& p=mesh.positions[index];
        float u=(p.x-a.pivot.x)*a.scale.x, v=(p.y-a.pivot.y)*a.scale.y, w=(p.z-a.pivot.z)*a.scale.z;
        return RayVertex{a.location.x+x.x*u+y.x*v+z.x*w,
                       a.location.y+x.y*u+y.y*v+z.y*w,
                       a.location.z+x.z*u+y.z*v+z.z*w,
                       tint(color,light?light+4*index:nullptr)};
    };
    if(mirrorSurface&&mesh.positions.size()==4&&mesh.indices.size()==6){
        // PaydorHof.BadSpiegel is an opaque rectangular insert. The front
        // faces local +X. Use the actual actor transform, including pivot.
        SurfaceMapping plane;
        const auto sign=a.scale.x<0?-1.f:1.f;
        for(std::uint16_t i=0;i<4;i++)
            plane.extend(mirrorSurface->mirrors,{sign*x.x,sign*x.y,sign*x.z},vertex(i,0));
        return;
    }
    const bool mirror=a.scale.x*a.scale.y*a.scale.z<0;
    for(std::size_t i=0;i<mesh.sections.size();++i) {
        const auto& sec=mesh.sections[i];
        bool blended=sec.blended;
        auto coverage=sec.coverage;
        const bool overrideSkin=i<a.skins.size() && a.skins[i];
        auto tile=overrideSkin?RayUV{}:sec.tile;
        auto color=overrideSkin?colors.color(map,a.skins[i],wall?&tile:nullptr,&blended,&coverage):sec.color;
        if(a.unlit)tile.offset|=0x80000000u;
        else if(wall&&colors.textured()&&!tile.shape)tile.offset|=0x10000000u;
        // A translucent decal mesh (e.g. a baked shadow following the terrain)
        // must never become a solid occluder in the opaque acceleration structure.
        if(blended)continue;
        // Grass clumps have intersecting masked cards and explicitly opt
        // out of shadows. Retain the solid sections of mixed props.
        if(!a.castsShadow&&!a.worldGeometry&&(!coverage||coverage->masked))continue;
        const bool cutout=coverage&&!coverage->alpha.empty()&&mesh.uv.size()==mesh.positions.size();
        const auto n=std::min(sec.triangles,(limit-out.size())/3);
        const auto first=out.size();
        for(std::size_t t=0;t<n&&limit-out.size()>=3;++t) {
            auto j=sec.start+(sec.strip?t:3*t);
            bool reverse=mirror!=(sec.strip && (t&1));
            auto a=mesh.indices[j],b=mesh.indices[j+(reverse?2:1)],c=mesh.indices[j+(reverse?1:2)];
            if(cutout){
                card(*coverage,{vertex(a,color),mesh.uv[a]},{vertex(b,color),mesh.uv[b]},
                     {vertex(c,color),mesh.uv[c]},2,out,limit,splits);
            }else{
                out.push_back(vertex(a,color));
                out.push_back(vertex(b,color));
                out.push_back(vertex(c,color));
                if(wall&&out.size()<=MaterialColors::uvLimit&&mesh.uv.size()==mesh.positions.size()&&tile.shape){
                    // Unlike BSP basis vectors, USX coordinates are already
                    // normalized and do not depend on the chosen mip.
                    // Cutout subdivision can insert extra triangles between
                    // textured sections. Leave their own material tint intact.
                    wall->coords.resize(out.size()-3);
                    for(auto index:{a,b,c}){
                        auto uv=mesh.uv[index];
                        wall->coords.push_back({uv.u,uv.v,tile.offset,tile.shape});
                    }
                }else if(wall&&out.size()<=MaterialColors::uvLimit){
                    wall->coords.resize(out.size(),{0,0,tile.offset,0});
                }
            }
        }
        if(sections&&!cutout&&!sec.strip&&n>=32&&n==sec.triangles&&
           out.size()<=MaterialColors::uvLimit&&
           out.size()-first==n*3&&sections->sections.size()<8192){
            RayMaterials::Section part{uint32_t(first),uint32_t(n*3),{}};
            part.rasterOnly=rasterOnly;
            distantSection(part,out.data()+first,mesh.indices.data()+sec.start,mirror,
                           mesh.uv.size()==mesh.positions.size()?mesh.uv.data():nullptr);
            if(!rasterOnly||!part.lod[0].corners.empty()||!part.lod[1].corners.empty()){
                sections->sections.push_back(std::move(part));
                if(!rasterOnly)sections->sectionEnd=uint32_t(out.size());
            }
        }
    }
}
inline void append(const LevelPackage& map,const Placement& a,const Mesh& mesh,
                   std::vector<RayVertex>& out,std::size_t limit,MaterialColors& colors) {
    std::size_t splits=65536;
    append(map,a,mesh,out,limit,colors,splits);
}

// Imported meshes have a package root plus optional groups. Preserve the
// group path so two meshes of the same name cannot resolve to each other.
inline std::string qualified(const LevelPackage& p,int ref,std::string& package) {
    std::string key=p.objectName(ref);
    for(int depth=0,outer=p.object(ref).outer;outer;outer=p.object(outer).outer) {
        check(++depth<=8);
        if(outer<0 && !p.object(outer).outer) {
            package=p.objectName(outer);
            check(safeName(package));
            break;
        }
        key=p.objectName(outer)+"."+key;
    }
    for(char& c:key) if(c>='A'&&c<='Z') c=char(c+32);
    return key;
}
} // namespace utvk::level::meshes

#include "../../RayTracing/sky.inl"

namespace utvk::level {
struct MoverMesh {
    std::string name;
    std::vector<RayVertex> vertices;
    std::vector<RayUV> coords;
};
inline void appendStaticMeshes(const LevelPackage& map,std::vector<RayVertex>& out,
                               std::size_t maxVertices,MaterialColors& colors,RayMaterials* surfaces=nullptr,
                               std::vector<MoverMesh>* movers=nullptr) {
    if(out.size()>=maxVertices) return;
    // Batch by package and resource. Only one USX and one decoded mesh need
    // to reside in memory even in levels with thousands of identical props.
    using Instances=std::map<int,std::vector<meshes::Placement>>;
    std::map<std::string,Instances> groups,skyGroups;
    SkyProbe sky(map,surfaces&&colors.textured());
    for(std::size_t i=0;i<map.exports.size();++i) {
        try {
            const auto& kind=map.className(int(i+1));
            const bool locker=kind=="WeaponLocker";
            const bool worldKind=locker||kind=="StaticMeshActor"||(movers&&kind=="Mover");
            // Sky traffic can be an ordinary game-specific Actor with an
            // authored mesh. Only inspect actors belonging to this level.
            if(!worldKind&&(!sky.zone||map.exports[i].outer!=map.object(sky.zone).outer))continue;
            if(locker){
                const int ref=map.exports[i].type;
                if(ref>=0||map.className(ref)!="Class")continue;
                const int pkg=map.object(ref).outer;
                if(pkg>=0||map.object(pkg).outer||map.objectName(pkg)!="XWeapons")continue;
            }
            auto actor=meshes::placement(map,map.exports[i],locker);
            if(actor.hidden)continue;
            const bool inSky=sky.zone&&actor.zone==sky.zone;
            if(!worldKind&&!inSky)continue;
            if(locker){
                // Zero denotes the implicit resource from the class defaults.
                // Explicit replacements still use the ordinary pose path.
                std::string package;
                if(actor.mesh&&(actor.mesh>0||meshes::qualified(map,actor.mesh,package)!="weaponlockerm"||
                                package!="NewWeaponStatic"))continue;
                groups["NewWeaponStatic"][0].push_back(std::move(actor));
                continue;
            }
            if(map.className(actor.mesh)!="StaticMesh")continue;
            if(inSky){
                actor.worldGeometry=true;
                if(kind!="StaticMeshActor")actor.mover=int(i+1);
            }else if(kind=="Mover"){
                if(!actor.staticLighting||actor.dynamicLights)continue;
                // Bake only the asset's scale and pivot. The live actor
                // supplies its location and rotation on every pose pass.
                actor.mover=int(i+1);
                actor.location={};
                actor.pitch=actor.yaw=actor.roll=0;
            }
            std::string pack;
            if(actor.mesh<0) {
                meshes::qualified(map,actor.mesh,pack);
                if(pack.empty()) continue;
            }
            if(inSky)skyGroups[pack][actor.mesh].push_back(std::move(actor));
            else groups[pack][actor.mesh].push_back(std::move(actor));
        } catch(const std::exception&) {} // Unsupported actor, keep the rest of the level.
    }
    std::size_t splits=65536; // At most three extra triangles per split across the entire level.
    std::size_t moverBudget=131072;
    const int bathroom=surfaces?bathroomMesh(map):0;
    std::unique_ptr<MaterialColors> skyColors;
    std::shared_ptr<MovingSky> movingSky;
    auto process=[&](const LevelPackage& package,const Instances& instances,bool house=false) {
        std::map<std::string,int> index;
        if(&package!=&map) {
            for(std::size_t i=0;i<package.exports.size();++i) {
                int ref=int(i+1);
                if(package.className(ref)!="StaticMesh") continue;
                std::string ignored;
                index.emplace(meshes::qualified(package,ref,ignored),ref);
            }
        }
        for(const auto& [ref,actors]:instances) {
            if(!skyColors&&maxVertices-out.size()<3) return;
            try {
                std::string ignored;
                int id=ref>0?ref:index.at(ref?meshes::qualified(map,ref,ignored):"weaponlockerm");
                if(skyColors){
                    auto mesh=meshes::geometry(package,package.object(id),*skyColors,true);
                    for(auto& actor:actors){
                        std::vector<RayVertex> vertices;
                        RayMaterials uv;
                        size_t budget=0;
                        auto local=actor;
                        if(actor.mover){
                            local.location={};
                            local.pitch=local.yaw=local.roll=0;
                        }
                        meshes::append(map,local,mesh,vertices,131072,*skyColors,budget,nullptr,&uv);
                        if(actor.mover) movingSky->add(map.objectName(actor.mover),actor,std::move(vertices),std::move(uv.coords));
                        else sky.capture(vertices,uv.coords,skyColors->texels());
                    }
                    continue;
                }
                bool plaster=house&&package.objectName(id)=="HausInnenputzHof";
                const bool textured=surfaces&&colors.textured()&&out.size()<MaterialColors::uvLimit;
                auto mesh=meshes::geometry(package,package.object(id),colors,plaster||textured);
                for(const auto& actor:actors) {
                    if(maxVertices-out.size()<3) return;
                    if(actor.mover){
                        // Never leave a second, permanently closed door in
                        // the world BLAS. The pose uses the same level UVs.
                        MoverMesh moving{map.objectName(actor.mover)};
                        RayMaterials uv;
                        if(moverBudget<3||movers->size()>=128)continue;
                        meshes::append(map,actor,mesh,moving.vertices,moverBudget+3,colors,splits,
                                       nullptr,textured?&uv:nullptr);
                        if(moving.vertices.empty()||moving.vertices.size()>moverBudget)continue;
                        moverBudget-=moving.vertices.size();
                        uv.coords.resize(moving.vertices.size());
                        moving.coords=std::move(uv.coords);
                        movers->push_back(std::move(moving));
                        continue;
                    }
                    // Allow for the different suspension heights of the
                    // opal lamps and the chandelier above their light sources.
                    const bool chandelier=ignored=="PDWohnwelt"&&package.objectName(id)=="Eichenkrone";
                    const bool studio=ignored=="PDWerkraum"&&package.objectName(id)=="Atelierlicht";
                    if(surfaces&&!actor.castsShadow){
                        // Multiple luminaires can share a draw. Match only a light
                        // at the actual bulb offset, never every light in a room.
                        auto bulb=[&](float x,float y,float drop){
                            for(std::size_t j=0;j<surfaces->lights.size();++j){
                                const auto& l=surfaces->lights[j];
                                if(l.radius>0.f&&std::abs(l.position[0]-actor.location.x-x)<1.f&&
                                   std::abs(l.position[1]-actor.location.y-y)<1.f&&
                                   std::abs(l.position[2]+drop-actor.location.z)<1.f){
                                    surfaces->flameLights.resize(surfaces->lights.size());
                                    surfaces->flameLights[j]=1;
                                }
                            }
                        };
                        const auto& fixture=package.objectName(id);
                        if(studio||chandelier||(ignored=="PDInterieur"&&
                           (fixture=="Wohnleuchte"||fixture=="Schlafleuchte"))){
                            bulb(0,0,chandelier?40.5f:30.65f);
                        }else if(ignored=="PDKontor"){
                            if(fixture=="Dielenkrone")bulb(0,0,17);
                            else if(fixture=="Kontorschirm")bulb(0,0,19);
                            else if(fixture=="BadMFassung"){
                                bulb(13,10,14);
                                bulb(-63,-32,27);
                            }
                        }else if(ignored=="PDLinden"){
                            if(fixture=="SchlafSKrone")bulb(0,0,34);
                            else if(fixture=="Salonleuchte")bulb(0,0,26);
                            else if(fixture=="Messingring"){
                                bulb(0,0,25);
                                bulb(-3,-242,27);
                            }else if(fixture=="KochpendelM"){
                                bulb(18,-95,17);
                                bulb(-20,144,40);
                            }
                        }
                    }
                    bool mirror=false;
                    if(bathroom&&ref==bathroom&&actor.skins.size()==1&&actor.skins.front()){
                        std::string skin;
                        mirror=meshes::qualified(map,actor.skins.front(),skin)=="walls.texenvmap2"&&skin=="Chrome_cp";
                    }
                    auto start=out.size();
                    auto* wall=textured||(plaster&&start==surfaces->coords.size()&&mesh.indices.size()<=8192)?
                        surfaces:nullptr;
                    meshes::append(map,actor,mesh,out,maxVertices,colors,splits,mirror?surfaces:nullptr,wall,
                                   !plaster&&!actor.mover?surfaces:nullptr,!bathroom);
                    if(plaster&&wall&&wall->coords.size()!=out.size())wall->coords.resize(start);
                }
            } catch(const std::exception&) {}
        }
    };
    auto directory=map.path.parent_path().parent_path()/"StaticMeshes";
    unsigned packages=0;
    auto load=[&](const std::string& name,const Instances& instances,bool house=false){
        if(name.empty()) { process(map,instances); return; }
        ++packages;
        try {
            auto file=directory/(name+".usx");
            if(!std::filesystem::is_regular_file(std::filesystem::symlink_status(file))) return;
            // LevelPackage bounds and maps one file at a time. Counting embedded
            // textures against a cumulative file budget silently dropped later
            // shadow casters when they left the raster view. Limit the actual
            // scene by maxVertices and the number of opened packages instead.
            process(LevelPackage(file),instances,house);
        } catch(const std::exception&) {} // Optional/missing package, keep BSP and other meshes.
    };
    // The bathroom window surround is USX plaster adjoining the BSP.
    // Import it first so its UVs extend the existing compact BSP stream
    // and share the plaster bitmap without allocating UVs for all props.
    if(bathroom){
        auto house=groups.extract("PaydorHaus");
        if(house)load(house.key(),house.mapped(),true);
    }
    for(const auto& [name,instances]:groups) {
        if(maxVertices-out.size()<3||packages>=256) break;
        load(name,instances);
    }
    if(sky.zone){
        // A separate atlas prevents a high-resolution star
        // field from displacing walls, actors or pickups in the ray atlas.
        if(!skyGroups.empty()){
            movingSky=std::make_shared<MovingSky>();
            skyColors=std::make_unique<MaterialColors>(map,true,true);
            unsigned left=8;
            for(auto& [name,instances]:skyGroups){
                if(!left--||packages>=256)break;
                load(name,instances);
            }
        }
        sky.capture(out,surfaces->coords,colors.texels());
        if(movingSky){
            movingSky->setBackdrop(std::move(sky));
            if(movingSky->init(*skyColors,*surfaces))surfaces->skySource=std::move(movingSky);
        }else sky.finish(*surfaces);
    }
}
} // namespace utvk::level
