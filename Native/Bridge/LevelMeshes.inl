// SPDX-License-Identifier: MPL-2.0
// Win64 UE2 level geometry. Include after Renderer.h and LevelBsp.inl.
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
                               !_wcsicmp(map.path.stem().c_str(),L"AS-Glacier");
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
                    !_wcsicmp(map.path.stem().c_str(),L"DM-Icetomb"))flags|=D::IceMaterial;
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

// Build a small index-only LOD during package import. Lock all open
// edges (including material and UV seams). Each vertex moves at most
// once. The full section stays in the level BLAS and collision is untouched.
inline void distantSection(RayMaterials::Section& part,const RayVertex* p,
                           const uint16_t* source,bool flipped){
    const unsigned n=part.count;
    if(n<240||n>65535)return;
    auto corner=[&](unsigned i){return flipped&&i%3?i/3*3+3-i%3:i;};
    auto id=[&](unsigned i){return source[corner(i)];};
    auto next=[](unsigned i){return i%3==2?i-2:i+1;};
    auto length2=[&](unsigned i,unsigned j){
        float x=p[i].x-p[j].x,y=p[i].y-p[j].y,z=p[i].z-p[j].z;
        return x*x+y*y+z*z;
    };
    bool small=false;
    for(unsigned i=0;i<n;++i)if(length2(i,next(i))<=2.25f){small=true;break;}
    if(!small)return;
    struct Node {uint16_t dest=65535;bool boundary=false,locked=false;};
    std::vector<Node> nodes(1u+*std::max_element(source,source+n));
    std::vector<uint32_t> edges;
    edges.reserve(n);
    for(unsigned i=0;i<n;++i){
        uint32_t a=id(i),b=id(next(i));
        edges.push_back((std::min(a,b)<<16)|std::max(a,b));
    }
    std::sort(edges.begin(),edges.end());
    for(unsigned i=0,j;i<n;i=j){
        for(j=i+1;j<n&&edges[i]==edges[j];++j){}
        if(j!=i+2)nodes[edges[i]>>16].boundary=nodes[edges[i]&65535u].boundary=true;
    }
    float error2=0;
    for(unsigned i=0;i<n;++i){
        auto j=next(i);
        auto& a=nodes[id(i)];auto& b=nodes[id(j)];
        // The destination can be a boundary vertex. Keep it fixed, never
        // contract a seam or an open edge, and use each vertex only once.
        if(a.boundary||a.locked||b.locked||id(i)==id(j))continue;
        const auto d=length2(i,j);
        if(!(d>0&&d<=2.25f))continue;
        a.dest=uint16_t(j);
        a.locked=b.locked=true;
        error2=std::max(error2,d);
    }
    if(!error2)return;
    auto normal=[&](unsigned a,unsigned b,unsigned c){
        const auto x=p[b].x-p[a].x,y=p[b].y-p[a].y,z=p[b].z-p[a].z;
        const auto u=p[c].x-p[a].x,v=p[c].y-p[a].y,w=p[c].z-p[a].z;
        return Point{y*w-z*v,z*u-x*w,x*v-y*u};
    };
    auto remap=[&](unsigned i){
        auto dest=nodes[id(i)].dest;
        return dest==65535?uint16_t(i):dest;
    };
    std::vector<uint16_t> reduced;
    reduced.reserve(n);
    float lo[3]={p->x,p->y,p->z},hi[3]={p->x,p->y,p->z};
    for(unsigned i=0;i<n;i+=3){
        auto a=remap(i),b=remap(i+1),c=remap(i+2);
        for(unsigned j=i;j<i+3;++j){
            float pos[]={p[j].x,p[j].y,p[j].z};
            for(unsigned k=0;k<3;++k){lo[k]=std::min(lo[k],pos[k]);hi[k]=std::max(hi[k],pos[k]);}
        }
        if(id(a)==id(b)||id(a)==id(c)||id(b)==id(c))continue;
        if(a!=i||b!=i+1||c!=i+2){
            const auto o=normal(i,i+1,i+2),r=normal(a,b,c);
            if(!(o.x*r.x+o.y*r.y+o.z*r.z>0))return;
        }
        reduced.insert(reduced.end(),{a,b,c});
    }
    if(reduced.empty()||reduced.size()>n*95/100)return;
    for(unsigned k=0;k<3;++k){
        part.centre[k]=(lo[k]+hi[k])*.5f;
        part.extent[k]=(hi[k]-lo[k])*.5f;
    }
    part.error=std::sqrt(error2)+.016f;
    part.distant=std::move(reduced);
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
                   RayMaterials* sections=nullptr) {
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
            sections->sections.push_back({uint32_t(first),uint32_t(n*3),{}});
            sections->sectionEnd=uint32_t(out.size());
            distantSection(sections->sections.back(),out.data()+first,mesh.indices.data()+sec.start,mirror);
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
    std::map<std::string,Instances> groups;
    for(std::size_t i=0;i<map.exports.size();++i) {
        try {
            const auto& kind=map.className(int(i+1));
            const bool locker=kind=="WeaponLocker";
            if(!locker&&kind!="StaticMeshActor"&&(!movers||kind!="Mover"))continue;
            if(locker){
                const int ref=map.exports[i].type;
                if(ref>=0||map.className(ref)!="Class")continue;
                const int pkg=map.object(ref).outer;
                if(pkg>=0||map.object(pkg).outer||map.objectName(pkg)!="XWeapons")continue;
            }
            auto actor=meshes::placement(map,map.exports[i],locker);
            if(actor.hidden)continue;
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
            if(kind=="Mover"){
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
            groups[pack][actor.mesh].push_back(std::move(actor));
        } catch(const std::exception&) {} // Unsupported actor, keep the rest of the level.
    }
    std::size_t splits=65536; // At most three extra triangles per split across the entire level.
    std::size_t moverBudget=131072;
    const int bathroom=surfaces?bathroomMesh(map):0;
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
            if(maxVertices-out.size()<3) return;
            try {
                std::string ignored;
                int id=ref>0?ref:index.at(ref?meshes::qualified(map,ref,ignored):"weaponlockerm");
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
                    if(surfaces&&!actor.castsShadow&&(studio||chandelier||(ignored=="PDInterieur"&&
                       (package.objectName(id)=="Wohnleuchte"||package.objectName(id)=="Schlafleuchte")))){
                        const float drop=chandelier?40.5f:30.65f;
                        for(std::size_t j=0;j<surfaces->lights.size();++j){
                            const auto& l=surfaces->lights[j];
                            if(l.radius>0.f&&std::abs(l.position[0]-actor.location.x)<1.f&&
                               std::abs(l.position[1]-actor.location.y)<1.f&&
                               std::abs(l.position[2]+drop-actor.location.z)<1.f){
                                surfaces->flameLights.resize(surfaces->lights.size());
                                surfaces->flameLights[j]=1;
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
                                   bathroom&&!plaster?surfaces:nullptr);
                    if(plaster&&wall&&wall->coords.size()!=out.size())wall->coords.resize(start);
                }
            } catch(const std::exception&) {}
        }
    };
    auto directory=map.path.parent_path().parent_path()/"StaticMeshes";
    std::uintmax_t remaining=384u<<20;
    unsigned packages=0;
    auto load=[&](const std::string& name,const Instances& instances,bool house=false){
        if(name.empty()) { process(map,instances); return; }
        ++packages;
        try {
            auto file=directory/(name+".usx");
            if(!std::filesystem::is_regular_file(std::filesystem::symlink_status(file))) return;
            auto bytes=std::filesystem::file_size(file);
            if(bytes>remaining || bytes>(64u<<20)) return;
            remaining-=bytes;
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
}
} // namespace utvk::level
