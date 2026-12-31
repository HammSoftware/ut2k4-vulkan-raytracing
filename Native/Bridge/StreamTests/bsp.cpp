// SPDX-License-Identifier: MPL-2.0
// Compile as a standalone MSVC executable. Accepts read-only .ut2 paths.
#include "../../../external/UrGLDrv/include/ue2_abi_3374_win64.h"
#include "../../Renderer.h"
#include "../LevelBsp.inl"
#include "../LevelMeshes.inl"
#include "../LevelTerrain.inl"
#include "../FixtureLights.inl"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <map>
using namespace utvk::level;

#ifdef UTVK_MAP_PACKAGES
// WinUtil.cpp also contains the DLL entry point. This test never loads UE2.
bool RegisterVulkanDevice() { return false; }

static void checkMappedPackage(const std::filesystem::path& path) {
    const auto size=std::size_t(std::filesystem::file_size(path));
    std::size_t length=size;
    assert(!utvk::platform::MapPackage(path.c_str(),size-1,length)&&length==0);
    auto view=utvk::platform::MapPackage(path.c_str(),size,length);
    assert(view&&length==size);
    std::ifstream stream(path,std::ios::binary);
    char page[8192];
    for(std::size_t offset=0;offset<size;offset+=sizeof(page)){
        const auto count=std::min(sizeof(page),size-offset);
        stream.read(page,std::streamsize(count));
        assert(stream&&std::memcmp(page,view.get()+offset,count)==0);
    }
}
#endif

// Real terrain-following shadow geometry must not occlude light as if it
// were a raised opaque floor. Also exercise the per-instance skin override.
static void checkShadowMesh(const LevelPackage& map,MaterialColors& colors) {
    // Both grass and fence are decoration in Paydor. Only the fence casts
    // shadows. Exercise the serialized actor flags independently of USX files.
    Coverage cutout{true,2,2,{255,0,0,0}},solid;
    assert(cutout.visible(-.9f,-.9f)&&!cutout.visible(.6f,.2f));
    meshes::Mesh triangle{{{0,0,0},{1,0,0},{0,1,0}}, {0,1,2},
                          {{false,0,1,0xffffffffu,false,&cutout}},{{0,0},{1,0},{0,1}}};
    int checked=0;
    for(std::size_t j=0;j<map.exports.size();++j) {
        const auto name=map.objectName(int(j+1));
        const bool grass=name=="PaydorGroundGrass001";
        if(!grass&&name!="PDParkzaun")continue;
        auto actor=meshes::placement(map,map.exports[j]);
        assert(!actor.worldGeometry && actor.castsShadow==!grass);
        actor.location={};
        std::vector<utvk::RayVertex> vertices;
        meshes::append(map,actor,triangle,vertices,48,colors);
        assert(vertices.empty()==grass);
        if(grass){
            triangle.sections[0].coverage=&solid;
            meshes::append(map,actor,triangle,vertices,48,colors);
            assert(vertices.size()==3);
            triangle.sections[0].coverage=&cutout;
        }else{
            for(const auto& v:vertices)assert(v.x<=.5f&&v.y<=.5f);
            vertices.clear();
            meshes::append(map,actor,triangle,vertices,4,colors);
            assert(vertices.size()==3);
        }
        ++checked;
    }
    assert(checked==2);
    auto flora=map.path.parent_path().parent_path()/"StaticMeshes"/"X_BG-FloraGen.usx";
    if(std::filesystem::is_regular_file(flora)&&
       std::filesystem::is_regular_file(flora.parent_path().parent_path()/"Textures"/"X_BG-FloraGen_tex.utx")){
        LevelPackage package(flora);
        bool leaves=false;
        for(std::size_t j=0;j<package.exports.size();++j){
            if(package.objectName(int(j+1))!="BG-Tree004MedF")continue;
            const auto crown=meshes::geometry(package,package.exports[j],colors);
            assert(crown.sections.size()==1&&crown.uv.size()==crown.positions.size());
            const auto* mask=crown.sections[0].coverage;
            assert(mask&&mask->masked&&!mask->alpha.empty());
            const auto visible=std::count_if(mask->alpha.begin(),mask->alpha.end(),[](auto a){return a>=128;});
            assert(visible>0&&std::size_t(visible)<mask->alpha.size());
            std::vector<utvk::RayVertex> vertices;
            meshes::append(map,{},crown,vertices,6'000'000,colors);
            assert(!vertices.empty()&&vertices.size()<=48*crown.sections[0].triangles);
            printf("Verified %zu masked canopy triangles from %zu source triangles\n",
                   vertices.size()/3,crown.sections[0].triangles);
            leaves=true;
        }
        assert(leaves);
    }
    auto file=map.path.parent_path().parent_path()/"StaticMeshes"/"PDAbend.usx";
    if(!std::filesystem::is_regular_file(file))return;
    LevelPackage package(file);
    for(std::size_t i=0;i<package.exports.size();++i) {
        if(package.objectName(int(i+1))!="AbendParkNord")continue;
        auto sheet=meshes::geometry(package,package.exports[i],colors);
        assert(sheet.sections.size()==1 && sheet.sections[0].blended);
        meshes::Placement instance;
        std::vector<utvk::RayVertex> vertices;
        meshes::append(map,instance,sheet,vertices,6'000'000,colors);
        assert(vertices.empty());
        for(std::size_t j=0;j<map.exports.size();++j) {
            if(map.objectName(int(j+1))!="PaydorLawn")continue;
            instance.skins={int(j+1)};
            meshes::append(map,instance,sheet,vertices,6'000'000,colors);
            assert(vertices.size()==3*sheet.sections[0].triangles);
            printf("Verified %zu shadow triangles excluded, opaque skin override retained\n",vertices.size()/3);
            return;
        }
    }
    assert(false && "Missing expected Paydor materials");
}

// Osiris2's main sun is almost overhead. The tip projects *inside* the
// plinth. Check the actual shadow geometry, including the narrow strip
// from its raised rim, before interpreting a short shadow as a missing mesh.
static void checkObelisk(const LevelPackage& map,MaterialColors& colors,
                         std::vector<utvk::RayVertex> scene,const utvk::RayMaterials& data){
    appendStaticMeshes(map,scene,6'000'000,colors);
    appendTerrain(map,scene,6'000'000,colors);
    std::vector<utvk::RayLight> suns;
    for(const auto& l:data.lights)if(!l.radius)suns.push_back(l);
    assert(suns.size()==5);
    const auto& sun=*std::max_element(suns.begin(),suns.end(),[](const auto& a,const auto& b){
        return a.strength*a.position[2]<b.strength*b.position[2];
    });
    const auto& dir=sun.position;
    assert(dir[2]>.9999f&&dir[2]<1.f);
    auto plinth=[&](size_t i){
        return std::all_of(scene.begin()+i,scene.begin()+i+3,[](const auto& v){
            return std::abs(v.x)<109&&std::abs(v.y+96)<120&&v.z>-510&&v.z<610;
        });
    };
    size_t triangles=0;
    float bottom=0,top=0,edge=0,shadow=0;
    for(size_t i=0;i<scene.size();i+=3)if(plinth(i)){
        ++triangles;
        for(size_t k=i;k<i+3;++k){
            const auto& v=scene[k];
            bottom=std::min(bottom,v.z);
            top=std::max(top,v.z);
            edge=std::min(edge,v.y);
            shadow=std::min(shadow,v.y-(v.z+512)*dir[1]/dir[2]);
        }
    }
    assert(triangles==246&&bottom<-509&&top>605);
    const float shift=(top+512)*std::hypot(dir[0],dir[1])/dir[2];
    assert(shift>12&&shift<13&&edge-shadow>3&&edge-shadow<3.1f);
    // Project the imported triangles onto the receiver, using the same
    // 0.12 UU normal bias as lighting(). Also test the court without the
    // obelisk: all four fill suns are already blocked by other structures.
    auto blocked=[&](const utvk::RayLight& light,float x,float y,bool includeObelisk){
        const auto& d=light.position;
        assert(d[2]>0);
        auto project=[&](const auto& v){
            const float t=(v.z+511.88f)/d[2];
            return meshes::Point{v.x-x-t*d[0],v.y-y-t*d[1],t};
        };
        auto cross=[](auto a,auto b){return a.x*b.y-a.y*b.x;};
        for(size_t i=0;i<scene.size();i+=3){
            if(!includeObelisk&&plinth(i))continue;
            const auto a=project(scene[i]),b=project(scene[i+1]),c=project(scene[i+2]);
            const float u=cross(b,c),v=cross(c,a),w=cross(a,b);
            if(std::min({u,v,w})<0&&std::max({u,v,w})>0)continue;
            if(u+v+w!=0&&(a.z*u+b.z*v+c.z*w)/(u+v+w)>.01f)return true;
        }
        return false;
    };
    assert(blocked(sun,4,-217,true)&&!blocked(sun,4,-217,false));
    assert(!blocked(sun,4,-219,true)&&!blocked(sun,128,-95.4f,true));
    for(const auto& l:suns)if(&l!=&sun)assert(blocked(l,128,-95.4f,false));
}

static void checkLightCones(const LevelPackage& map,MaterialColors& colors){
    const auto root=map.path.parent_path().parent_path();
    const auto fixtures=root/"StaticMeshes"/"JWDecember.usx";
    if(!std::filesystem::is_regular_file(fixtures)||
       !std::filesystem::is_regular_file(root/"Textures"/"TowerTerrain.utx"))return;
    LevelPackage package(fixtures);
    int checked=0;
    for(size_t i=0;i<package.exports.size();++i){
        const auto& id=package.objectName(int(i+1));
        if(id!="OutsideLightCone"&&id!="jw_LongLightCone"&&id!="jw_RedLightFixture")continue;
        auto mesh=meshes::geometry(package,package.exports[i],colors);
        std::vector<utvk::RayVertex> vertices;
        meshes::append(map,{},mesh,vertices,100000,colors);
        assert(vertices.empty()==(id!="jw_RedLightFixture"));
        ++checked;
    }
    assert(checked==3);
    // The full DOCK spotlight has a solid body and a separate translucent
    // beam on the same actor. Only the latter should leave the shadow scene.
    const auto spot=root/"StaticMeshes"/"TowerStatic.usx";
    if(!std::filesystem::is_regular_file(spot))return;
    LevelPackage tower(spot);
    for(size_t i=0;i<tower.exports.size();++i){
        if(tower.objectName(int(i+1))!="TowerSpotLight")continue;
        auto mesh=meshes::geometry(tower,tower.exports[i],colors);
        assert(mesh.sections.size()==3&&!mesh.sections[0].blended&&mesh.sections[2].blended);
        return;
    }
    assert(false&&"Missing DOCK spotlight");
}

static void checkCaveMeshes(const LevelPackage& map,MaterialColors& colors) {
    const auto root=map.path.parent_path().parent_path();
    const bool cave=map.path.filename()=="CTF-Lostfaith.ut2";
    const auto lamps=root/"StaticMeshes"/"AlienTech.usx";
    const bool crystals=std::filesystem::is_regular_file(root/"Textures"/"MikeDemoLevel.utx");
    if(!cave&&(!crystals||!std::filesystem::is_regular_file(lamps)))return;
    std::vector<utvk::RayVertex> vertices;
    appendStaticMeshes(map,vertices,6'000'000,colors);
    assert(!vertices.empty()&&vertices.size()<6'000'000);
    int removed=0,checked=0;
    for(std::size_t i=0;i<map.exports.size();++i){
        if(map.className(int(i+1))!="StaticMeshActor")continue;
        auto actor=meshes::placement(map,map.exports[i]);
        const auto& mesh=map.objectName(actor.mesh);
        if(cave&&mesh=="StaticMesh36"){
            // Obsolete terrain shell still serialized but removed from ULevel.
            assert(actor.hidden);
            ++removed;
        }
        if(!cave&&mesh=="HanginLight2"){
            LevelPackage package(lamps);
            for(std::size_t j=0;j<package.exports.size();++j){
                if(package.objectName(int(j+1))!=mesh)continue;
                auto lamp=meshes::geometry(package,package.exports[j],colors);
                assert(lamp.sections.size()==3&&actor.skins.size()==3);
                assert(map.objectName(actor.skins[2])=="CrystalTranslucent");
                vertices.clear();
                meshes::append(map,actor,lamp,vertices,6'000'000,colors);
                // Keep both opaque mounting sections around the luminous insert.
                assert(!vertices.empty()&&vertices.size()==3*(lamp.sections[0].triangles+lamp.sections[1].triangles));
                return;
            }
            assert(false && "Missing hanging light");
        }
        if(!cave||actor.skins.size()!=1||actor.mesh<=0)continue;
        const auto& skin=map.objectName(actor.skins.front());
        const bool red=skin=="RedCrystalFinal";
        if(red||skin=="BlueCrystalFinal"){
            if(!std::filesystem::is_regular_file(root/"Textures"/"AWGlobal.utx"))continue;
        }else if(skin=="CrystalTranslucent"){
            if(!crystals)continue;
        }else if(skin=="water04AR-finalblend"){
            if(!std::filesystem::is_regular_file(root/"Textures"/"FireEngine.utx"))continue;
        }else continue;
        const auto geometry=meshes::geometry(map,map.object(actor.mesh),colors);
        vertices.clear();
        meshes::append(map,actor,geometry,vertices,6'000'000,colors);
        assert(vertices.empty()!=red);
        ++checked;
    }
    assert(cave&&removed==1);
    if(crystals)assert(checked>=5);
}

static void checkBathroom(const LevelPackage& map,MaterialColors& palette,
                          std::vector<utvk::RayVertex>& vertices,utvk::RayMaterials& data) {
    const auto root=map.path.parent_path().parent_path();
    assert(!mirrorTexture(map)&&bathroomMesh(map)<0);
    // The bedroom insert is BSP, the bathroom panel is a separate USX.
    // The metal trim and the two wooden rails must stay outside the panel.
    assert(data.mirrors.size()==1&&data.coords.size()==vertices.size());
    const auto& bedroom=data.mirrors.front();
    assert(bedroom.finish==utvk::RayMirror::Silver&&bedroom.normal[0]==1&&
           bedroom.normal[1]==0&&bedroom.normal[2]==0);
    assert(std::abs(bedroom.d+1626.26f)<.01f&&bedroom.lo[0]==bedroom.hi[0]);
    assert(std::abs(bedroom.lo[1]+788.12f)<.01f&&std::abs(bedroom.hi[1]+753.96f)<.01f);
    assert(std::abs(bedroom.lo[2]-165.92f)<.01f&&std::abs(bedroom.hi[2]-265.96f)<.01f);
    const bool room=std::filesystem::is_regular_file(root/"Textures"/"PaydorMaterials.utx");
    const bool details=std::filesystem::is_regular_file(root/"Textures"/"PaydorDetail.utx");
    assert(data.texels.size()<=(1u<<20));
    unsigned wall=0,metal=0,trim=0;
    for(std::size_t i=0;i<vertices.size();i+=3){
        const auto& t=data.coords[i];
        const auto w=t.shape&65535,h=t.shape>>16,offset=t.offset&0xffffffu;
        if(!w)continue;
        assert(w<=256&&h<=256&&offset+std::size_t(w)*h<=data.texels.size());
        const auto& a=vertices[i];const auto& b=vertices[i+1];const auto& c=vertices[i+2];
        const auto x=(a.x+b.x+c.x)/3,y=(a.y+b.y+c.y)/3,z=(a.z+b.z+c.z)/3;
        if(y<-655||y>-430||x<2205||x>2400||z<200||z>315)continue;
        if(w==256&&std::abs(x-2396.08f)<.01f&&y<-474){
            // Plaster directly opposite the mirror. Both UV gradients
            // and the unlit flag matter for the offscreen shadow query.
            assert((t.offset&0x80000000u)==0&&h==256);
            assert(std::abs(t.u-a.y*.55f/256)<1.e-5f&&std::abs(t.v+a.z*.55f/256)<1.e-5f);
            assert(data.texels[offset]==0xff919b9cu&&data.texels[offset+1]==0xff8e989cu);
            ++wall;
        }
        if(w==256&&std::abs(z-204.96f)<.01f&&data.texels[offset]==0xff423c39u)++metal;
        // A smaller PaydorDetail mip must retain the 256-wide UV period.
        if(w==128&&std::abs(z-298.35f)<.01f&&data.texels[offset]==0xff8e989cu){
            assert(std::abs(t.u-a.x*.55f/256)<1.e-5f&&std::abs(t.v-a.y*.55f/256)<1.e-5f);
            ++trim;
        }
    }
    if(room)assert(wall>=2&&metal);
    if(details)assert(trim);
    const auto bsp=vertices.size();
    const auto meshes=root/"StaticMeshes";
    bool wardrobe=false,hall=false,shower=false,west=false,board=false;
    bool eastLeft=false,eastRight=false;
    for(std::size_t i=0;i<map.exports.size();++i){
        const auto& name=map.objectName(int(i+1));
        wardrobe|=name=="PDSchrankspiegel1";
        hall|=name=="PDFlurspiegelglas";
        shower|=name=="PDBadSGlas";
        west|=name=="PDLindenSpiegelglas";
        eastLeft|=name=="PDSchlafSGlas1";
        eastRight|=name=="PDSchlafSGlas2";
        board|=name=="PDBridgeBoard";
    }
    assert(eastLeft==eastRight);
    const bool panels=std::filesystem::is_regular_file(meshes/"PaydorHof.usx");
    const bool checkBoard=board&&std::filesystem::is_regular_file(meshes/"PaydorTransit.usx");
    if(panels||checkBoard)
        appendStaticMeshes(map,vertices,6'000'000,palette,&data);
    if(checkBoard){
        // PaydorTransit sorts after the large furniture packages. Their
        // embedded textures used to exhaust the import budget before this
        // opaque sign could enter the static ray scene.
        const auto count=std::count_if(vertices.begin()+bsp,vertices.end(),[](const auto& v){
            return std::abs(std::abs(v.x+3528.24f)-5.f)<.02f &&
                   std::abs(std::abs(v.y-2791.36f)-140.f)<.02f &&
                   std::abs(std::abs(v.z-315.2f)-35.f)<.02f;
        });
        printf("PDBridgeBoard: %zu/36 static vertices\n",std::size_t(count));
        assert(count==36);
    }
    if(panels){
        assert(data.mirrors.size()==2u+3u*wardrobe+hall+shower+west+2u*eastLeft);
        assert(data.coords.size()>=bsp&&data.coords.size()-bsp<=8192);
        // The wardrobe inserts, the hall and the two bathrooms use
        // PaydorHof.BadSpiegel. Export order can change between map builds.
        auto checkPanel=[&](float x,float y,float width,float bottom,float top,float nx=-1.f){
            const auto& all=data.mirrors;
            assert(std::count_if(all.begin(),all.end(),[&](const auto& m){
                return m.finish==utvk::RayMirror::Silver&&m.normal[0]*nx>.9999f&&
                       std::abs(m.normal[1])<.0001f&&m.normal[2]==0&&std::abs(m.d+nx*x)<.01f&&
                       std::abs(m.lo[0]-x)<.01f&&std::abs(m.hi[0]-x)<.01f&&
                       std::abs(m.lo[1]-y)<.01f&&std::abs(m.hi[1]-m.lo[1]-width)<.01f&&
                       std::abs(m.lo[2]-bottom)<.01f&&std::abs(m.hi[2]-top)<.01f;
            })==1);
        };
        if(hall)checkPanel(2573.20f,-1031.78f,114.f,230.5f,296.5f);
        if(shower)checkPanel(2571.33f,-878.53f,57.6f,387.83f,445.43f);
        if(west)checkPanel(2194.16f,-630.24f,60.f,387.19f,441.19f,1.f);
        if(eastLeft){
            checkPanel(2608.05f,-898.02f,49.f,343.30f,446.30f,1.f);
            checkPanel(2608.05f,-839.46f,49.f,343.30f,446.30f,1.f);
        }
        if(wardrobe){
            if(std::filesystem::is_regular_file(root/"StaticMeshes"/"PDInterieur.usx")){
                int shades=0;
                for(std::size_t j=0;j<data.flameLights.size();++j){
                    const auto& l=data.lights.at(j);
                    if(data.flameLights[j]&&l.position[0]==2584&&l.position[1]==-1232&&
                       (std::abs(l.position[2]-446.24f)<.01f||std::abs(l.position[2]-612.16f)<.01f))++shades;
                }
                assert(shades==2);
            }
            for(int i=0;i<3;++i)
                checkPanel(2826.46f,-1489.72f+i*58.56f,49.f,507.26f,610.26f);
        }
        if(details&&std::filesystem::is_regular_file(root/"StaticMeshes"/"PaydorHaus.usx")){
            // This plaster triangle adjoins the window. Returning the raw
            // thumbnail colour here produced a bright rectangle in the mirror.
            bool jamb=false;
            for(auto i=bsp;i+2<data.coords.size();i+=3){
                const auto& a=vertices[i];const auto& t=data.coords[i];
                if(std::abs(a.x-2335.508f)>.01f||std::abs(a.y+443.606f)>.01f||
                   std::abs(a.z-298.f)>.01f)continue;
                assert(t.shape==0x00800080u&&t.offset+128*128<=data.texels.size());
                assert(data.texels[t.offset]==0xff8e989cu);
                assert(std::isfinite(t.u)&&std::isfinite(t.v));
                assert(t.u!=data.coords[i+1].u||t.v!=data.coords[i+1].v);
                jamb=true;
            }
            assert(jamb);
        }
        const auto& m=data.mirrors[1];
        assert(m.finish==utvk::RayMirror::Silver&&m.normal[0]==1&&m.normal[1]==0&&m.normal[2]==0);
        assert(std::abs(m.d+2208.68f)<.01f&&m.lo[0]==m.hi[0]);
        assert(std::abs(m.lo[1]+562.45f)<.01f&&std::abs(m.hi[1]+468.6f)<.01f);
        assert(std::abs(m.lo[2]-225.18f)<.01f&&std::abs(m.hi[2]-290.06f)<.01f);
    }
    vertices.resize(bsp);
    data.coords.resize(bsp);
    printf("BadSpiegel: %u plaster, %u metal, %u trim triangles, %zu texels\n",
           wall,metal,trim,data.texels.size());
}

static void checkFixtureLights(const utvk::RayMaterials& data,bool magma) {
    assert(data.flameLights.size()==data.lights.size());
    auto marked=[&](float x,float y,float z){
        for(std::size_t i=0;i<data.lights.size();++i){
            const auto* p=data.lights[i].position;
            if(std::abs(x-p[0])<1 && std::abs(y-p[1])<1 && std::abs(z-p[2])<1)
                return data.flameLights[i]!=0;
        }
        throw std::runtime_error("Fixture light missing");
    };
    const auto count=std::count(data.flameLights.begin(),data.flameLights.end(),1);
    if(magma){
        assert(count==51);
        assert(marked(-102,-3862,1904)); // Light39 on the upper bridge by banner_red5.
        assert(!marked(100,-6961,1849)); // Light104 over the actual red flag.
        assert(!marked(1638,-3982,306)); // Light37 over the lava.
    }else{
        // Of the 26 swinging LampHeads in Lostfaith, only 13 have a
        // steady light in or immediately below the metal housing.
        assert(count==13);
        assert(marked(-1006,-5247,869)); // Light60 inside KActor17.
        assert(marked(4137,-3242,754));  // Light32 at the tunnel entrance.
        assert(marked(-248,3295,756));   // Light17 on the opposite side.
        assert(!marked(-1017,5002,842)); // Light78 well below KActor46.
        assert(!marked(1953,-10,690));   // Light136 on a static crystal stand.
    }
}

static void checkLab(const std::vector<utvk::RayVertex>& vertices,const utvk::RayMaterials& data,bool signLights) {
    // The BSP cuts the physical panel into several nodes. The receiver
    // must cover the entire rectangle with the normal facing into the room.
    for(auto& m:data.mirrors)std::printf("Receiver %d plane %.1f %.1f %.1f %.1f\n",int(m.finish),m.normal[0],m.normal[1],m.normal[2],m.d);
    assert(data.mirrors.size()==4);
    assert(data.mirrors[1].finish==utvk::RayMirror::Water && data.mirrors[1].d==-19);
    for(int k=2;k<4;k++)assert(data.mirrors[k].finish==utvk::RayMirror::Glass && data.mirrors[k].d==561.5f);
    auto& mirror=data.mirrors.front();
    assert(mirror.normal[0]==0 && mirror.normal[1]==-1 && mirror.normal[2]==0 && mirror.d==1780);
    assert(mirror.lo[0]==-528 && mirror.hi[0]==528 && mirror.lo[1]==1780 && mirror.hi[1]==1780);
    assert(mirror.lo[2]==48 && mirror.hi[2]==540);
    assert(data.coords.size()==vertices.size());
    std::size_t chart=0;
    for(std::size_t i=0;i<vertices.size();++i) {
        const auto& v=vertices[i];
        const auto& tc=data.coords[i];
        const auto w=tc.shape&65535,h=tc.shape>>16,offset=tc.offset&0x7fffffffu;
        if(w)assert(offset+std::size_t(w)*h<=data.texels.size());
        if(v.y!=292 || std::abs(v.x)>160 || v.z<352 || v.z>432 ||
           !(tc.offset&0x80000000u))continue;
        // The calibration chart faces the mirror from behind the camera.
        // Left to right after wrap is orange through violet, with fine
        // vertical bars below the luminance ramp.
        assert(w==256 && h==128);
        assert(std::abs(tc.u-(v.x-160)/320.f)<1e-5f && std::abs(tc.v-(352-v.z)/80.f)<1e-5f);
        assert(data.texels[offset+20*w+20]==0xff4075ffu);
        assert(data.texels[offset+20*w+232]==0xffff84a0u);
        assert(data.texels[offset+100*w+240]==0xfff4f3eeu);
        ++chart;
    }
    assert(chart>=6);
    assert(data.lights.size()==(signLights?63u:60u));
    int posts=0,signs=0;
    for(const auto& l:data.lights) {
        assert(l.radius>0 && l.strength>0);
        for(float c:l.color)assert(c>=0 && c<=1);
        const auto* p=l.position;
        if(std::abs(p[0])==2840 && p[1]==0 && p[2]==364)signs|=p[0]<0?1:2;
        if(p[0]==0 && p[1]==1512 && p[2]==732)signs|=4;
        if(std::abs(p[0])<1000 && p[1]>0)
            printf("Mirror light (%g,%g,%g) R=%g RGB=(%.4f,%.4f,%.4f) strength=%.4f\n",
                   p[0],p[1],p[2],l.radius,l.color[0],l.color[1],l.color[2],l.strength);
        if(std::abs(p[0])!=312 || p[1]!=1186 || p[2]!=337)continue;
        assert(l.radius==575 && std::abs(l.strength-78.f/255.f)<.00001f);
        const bool green=p[0]>0;
        assert(std::abs(l.color[0]-(green?.5882f:.9128f))<.0001f);
        assert(std::abs(l.color[1]-(green?.9467f:.6754f))<.0001f);
        assert(std::abs(l.color[2]-(green?.6415f:.5882f))<.0001f);
        posts|=green?1:2;
    }
    assert(posts==3);
    assert(signs==(signLights?7:0));
    printf("Lab mirror verified, %zu chart vertices, %zu texels\n",chart,data.texels.size());
}

static void checkBatchedMeshes(const LevelPackage& map) {
    const auto root=map.path.parent_path().parent_path();
    const bool thrust=map.path.filename()=="AS-BP2-Thrust.ut2";
    if(!thrust&&map.path.filename()!="ONS-Adara.ut2")return;
    MaterialColors colors(map,true);
    std::vector<utvk::RayVertex> vertices;
    utvk::RayMaterials rays;
    appendBsp(map,vertices,6'000'000,colors,&rays);
    const auto bsp=vertices.size();
    std::vector<MoverMesh> movers;
    appendStaticMeshes(map,vertices,6'000'000,colors,&rays,&movers);
    if(std::filesystem::is_regular_file(root/"StaticMeshes"/"NewWeaponStatic.usx")&&
       std::filesystem::is_regular_file(root/"Textures"/"UT2004Weapons.utx")){
        // Locate WeaponLocker0 by its first vertex, including the inherited
        // half scale, 1.25 XY multipliers and 105 UU vertical PrePivot.
        const float x=thrust?5883.232f:1491.f,y=thrust?7053.616f:-167.f,z=thrust?5685.f:-4237.5f;
        auto first=std::find_if(vertices.begin()+bsp,vertices.end(),[&](const auto& v){
            return std::abs(v.x-x-26.5654f*.625f)<.01f&&std::abs(v.y-y-37.7303f*.625f)<.01f&&
                   std::abs(v.z-z-(118.9122f-105)*.5f)<.01f;
        });
        assert(first!=vertices.end());
        const auto start=first-vertices.begin();
        const auto a=rays.coords.at(start),b=rays.coords.at(start+3*630);
        assert(a.shape&&b.shape&&a.offset!=b.offset);
        const auto count=[&](const auto& tile){
            return std::count_if(rays.coords.begin()+bsp,rays.coords.end(),[&](const auto& uv){
                return uv.offset==tile.offset&&uv.shape==tile.shape;
            });
        };
        const int n=thrust?12:16;
        assert(count(a)==n*630*3&&count(b)==n*16*3);
        printf("%d static WeaponLocker housings with both texture layers\n",n);
    }
    if(!thrust||!std::filesystem::is_regular_file(root/"StaticMeshes"/"XceptOneObjA.usx")||
       !std::filesystem::is_regular_file(root/"Textures"/"AlleriaArchitecture.utx"))return;
    assert(movers.size()==5);
    std::unordered_set<std::string> expected{"Mover6","Mover14","Mover15","Mover16","Mover18"};
    for(const auto& m:movers){
        assert(expected.erase(m.name)==1);
        const bool garage=m.name=="Mover14"||m.name=="Mover18";
        assert(m.vertices.size()==3*(garage?272:182)&&m.vertices.size()==m.coords.size());
        for(const auto& uv:m.coords)assert(uv.shape&&
            (uv.offset&0xffffffu)+(uv.shape&65535u)*(uv.shape>>16)<=colors.texels().size());
    }
    // The closed positions must not leak into the permanent level geometry.
    std::vector<utvk::RayVertex> plain;
    MaterialColors untextured(map);
    appendStaticMeshes(map,plain,6'000'000,untextured);
    assert(plain.size()==vertices.size()-bsp);
    puts("Thrust: 5 textured moving doors excluded from static geometry");
}

static void checkStaticMaterials(const LevelPackage& map) {
    const auto file=map.path.filename();
    const bool cliffs=file=="DM-1on1-Albatross.ut2";
    const bool sewer=file=="DM-Corrugation.ut2",ducts=file=="DM-Compressed.ut2";
    if(!cliffs&&!sewer&&!ducts&&file!="CTF-Face3.ut2"&&file!="CTF-Grendelkeep.ut2")return;
    if(!std::filesystem::is_directory(map.path.parent_path().parent_path()/"Textures"))return;
    MaterialColors colors(map,true);
    std::vector<utvk::RayVertex> vertices;
    utvk::RayMaterials rays;
    appendBsp(map,vertices,6'000'000,colors,&rays);
    const auto bsp=vertices.size();
    appendStaticMeshes(map,vertices,6'000'000,colors,&rays);
    const auto terrain=vertices.size();
    if(sewer||ducts){
        // Verify the actual texture references after the full level load,
        // with shaders in packages bigger than 64 MiB competing for space.
        std::unordered_set<unsigned> required;
        for(size_t k=0;k<map.imports.size();++k){
            int ref=-1-int(k);
            auto name=map.objectName(ref);
            if(sewer?(name!="bas28go"&&name!="bas08AL_Shiny"):name!="bas40CS_shiney")continue;
            utvk::RayUV tile{};
            colors.color(map,ref,&tile);
            assert(tile.shape);
            assert(rays.coords.size()>bsp&&std::any_of(rays.coords.begin()+bsp,rays.coords.end(),[&](const auto& a){
                return a.shape==tile.shape&&(a.offset&0xffffffu)==tile.offset;
            }));
            required.insert(tile.offset);
        }
        assert(required.size()==(sewer?2u:1u));
    }
    if(file=="CTF-Face3.ut2"){
        const auto plants=map.path.parent_path().parent_path()/"StaticMeshes"/"ArboreaHardware.usx";
        const auto palette=map.path.parent_path().parent_path()/"Textures"/"ArboreaHardwareBrush.utx";
        if(std::filesystem::is_regular_file(plants)&&std::filesystem::is_regular_file(palette)){
            LevelPackage package(plants);
            // Point the optional texture lookup below a regular file, so
            // missing indirect packages are exercised without removing one.
            package.path=plants/"StaticMeshes"/plants.filename();
            MaterialColors missing(package);
            int checked=0;
            for(size_t j=0;j<package.exports.size();++j){
                const auto& id=package.objectName(int(j+1));
                if(id!="AbFernB"&&id!="AbTreeA")continue;
                for(auto* source:{&colors,&missing}){
                    auto mesh=meshes::geometry(package,package.exports[j],*source);
                    assert(mesh.sections.size()==(id=="AbFernB"?1u:2u));
                    assert(mesh.sections.back().blended);
                    if(id=="AbTreeA")assert(!mesh.sections.front().blended);
                }
                ++checked;
            }
            assert(checked==2);
        }
        // The Oasis has four opposing Sunlight actors. Both banks of the
        // pool need them even when the tower hides their source positions.
        assert(std::count_if(rays.lights.begin(),rays.lights.end(),
            [](const auto& light){return !light.radius;})==4);
        // Loading tiling bitmaps for the paving must not push masks
        // of unrelated props out of the static geometry budget.
        std::vector<utvk::RayVertex> plain;
        MaterialColors untextured(map);
        appendBsp(map,plain,6'000'000,untextured);
        appendStaticMeshes(map,plain,6'000'000,untextured);
        assert(plain.size()==terrain);
        for(size_t i=0;i<terrain;i++)assert(plain[i].x==vertices[i].x&&
            plain[i].y==vertices[i].y&&plain[i].z==vertices[i].z);
        std::unordered_set<unsigned> paving;
        for(size_t i=0;i<map.imports.size();++i){
            int ref=-int(i)-1;
            const auto& name=map.objectName(ref);
            if(name!="RedHalfSunLM"&&name!="RedSunHalfShade")continue;
            utvk::RayUV tile{};
            colors.color(map,ref,&tile);
            assert(tile.shape);
            paving.insert(tile.offset);
        }
        assert(paving.size()==2);
    }
    appendTerrain(map,vertices,6'000'000,colors,&rays);
    colors.finish(rays);
    assert(!rays.texels.empty()&&rays.texels.size()<=(4u<<20));
    assert(rays.coords.size()<=vertices.size()&&rays.coords.size()<=MaterialColors::uvLimit);
    assert(rays.coords.size()%3==0);
    std::unordered_set<unsigned> ground;
    size_t textured[3]{};
    for(size_t i=0;i<rays.coords.size();i+=3){
        const auto& a=rays.coords[i];
        if(!a.shape)continue;
        const auto w=a.shape&65535u,h=a.shape>>16;
        assert(w&&h&&w<=128&&h<=128&&size_t(a.offset&0xffffffu)+w*h<=rays.texels.size());
        for(size_t j=i;j<i+3;++j){
            const auto& uv=rays.coords[j];
            assert(uv.offset==a.offset&&uv.shape==a.shape&&std::isfinite(uv.u)&&std::isfinite(uv.v));
        }
        textured[i<bsp?0:i<terrain?1:2]+=3;
        if(i>=terrain){
            const auto& b=rays.coords[i+1];
            const auto& c=rays.coords[i+2];
            assert(a.u!=b.u||a.v!=b.v||a.u!=c.u||a.v!=c.v);
            ground.insert(a.offset);
        }
    }
    printf("Static texture coverage: %zu/%zu BSP, %zu/%zu meshes, %zu/%zu terrain (%zu layers)\n",
        textured[0]/3,bsp/3,textured[1]/3,(terrain-bsp)/3,textured[2]/3,(vertices.size()-terrain)/3,ground.size());
    std::fflush(stdout);
    const auto minimum=cliffs?99u:(sewer||ducts)?98u:80u;
    assert(textured[0]*100>bsp*minimum&&textured[1]*100>(terrain-bsp)*minimum);
    if(cliffs)assert(textured[2]==vertices.size()-terrain&&ground.size()>=2);
}

static void checkWater(const LevelPackage& map,const std::filesystem::path& file) {
    using D=utvk::Draw;
    unsigned clear=0,river=0,ice=0,shallow=0,cold=0;
    meshes::waterSurfaces(map,[&](const std::string& token,unsigned flags,meshes::Point p){
        assert(!token.empty()&&(flags&D::ReflectWater));
        if(file=="DM-VulkanLab.ut2")assert(token=="SC_WaterShader1"&&flags==D::ReflectWater&&
            p.x==0&&p.y==-1328&&p.z==-5);
        if(file=="DM-Corrugation.ut2")assert(token=="finalwater"&&(flags&D::SewerWater));
        if(flags&D::SewerWater)assert(token=="finalwater");
        if(flags&D::IceMaterial)++cold;
        if(flags&D::ShallowWater){assert(token=="grenshinwater");++shallow;}
        else if(flags&D::RiverWater)++river;
        else if(flags&D::FoamWater)++ice;
        else ++clear;
        if(file=="CTF-1on1-Joust.ut2")
            assert(token=="cp_watertest1"&&std::abs(p.z+3239.f)<1.f);
        if(file=="CTF-Lostfaith.ut2"&&flags==D::ReflectWater)assert(std::abs(p.z-195.f)<1.f);
    });
    printf("Water: %u clear, %u turbid, %u foam, %u shallow\n",clear,river,ice,shallow);
    if(file=="DM-VulkanLab.ut2"&&std::find(map.names.begin(),map.names.end(),"MotionPool")!=map.names.end())
        assert(clear==1);
    if(file=="CTF-Grendelkeep.ut2")assert(shallow==2&&river==6&&!clear&&!ice);
    if(file=="CTF-1on1-Joust.ut2")assert(clear==1&&!river&&!ice);
    if(file=="CTF-Lostfaith.ut2")assert(clear==2&&river&&!ice);
    if(file=="CTF-Avaris.ut2")assert(!clear&&river&&!ice);
    if(file=="CTF-AbsoluteZero.ut2")assert(!clear&&!river&&ice);
    if(file=="DM-Deck17.ut2")assert(!clear&&!river&&!ice);
    if(file=="DM-Corrugation.ut2")assert(river==1&&!clear&&!ice);
    if(file=="DM-Icetomb.ut2")assert(cold==5);
    if(file=="AS-Glacier.ut2")assert(cold==4);
    if(file=="CTF-1on1-Joust.ut2")assert(!cold);
}

static void checkDistantSections(){
    // Twenty separate fans. Each centre may collapse onto a fixed corner.
    // The four outer edges must survive, even with mirrored winding.
    for(bool flip:{false,true}){
        std::vector<utvk::RayVertex> vertices;
        std::vector<uint16_t> indices;
        for(unsigned fan=0;fan<20;++fan){
            float x=8.f*fan;
            utvk::RayVertex p[]={{x,0,0,0},{x+4,0,0,0},{x+4,4,0,0},{x,4,0,0},{x+.25f,.25f,0,0}};
            for(unsigned face=0;face<4;++face){
                unsigned ids[]={4,face,(face+1)%4};
                for(auto i:ids)indices.push_back(uint16_t(fan*5+i));
                if(flip)std::swap(ids[1],ids[2]);
                for(auto i:ids)vertices.push_back(p[i]);
            }
        }
        utvk::RayMaterials::Section part{0,uint32_t(vertices.size()),{}};
        meshes::distantSection(part,vertices.data(),indices.data(),flip);
        const auto& first=part.lod[0];
        assert(first.corners.size()==120&&first.error>.10f&&first.error<.11f);
        assert(part.lod[1].corners.empty());
        for(unsigned fan=0;fan<20;++fan){
            float area=0;
            for(unsigned i=fan*6;i<fan*6+6;i+=3){
                auto point=[&](unsigned j){
                    const auto k=first.corners[j];
                    assert(k/12==fan&&k%3!=0);
                    return vertices[k];
                };
                const auto a=point(i),b=point(i+1),c=point(i+2);
                const float cross=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
                assert(flip?cross<0:cross>0);
                area+=cross;
            }
            assert(area==(flip?-32.f:32.f));
        }
        // Splitting the original indices at each seam locks every vertex.
        for(unsigned i=0;i<indices.size();++i)indices[i]=uint16_t(i);
        part.lod[0]={};
        meshes::distantSection(part,vertices.data(),indices.data(),flip);
        assert(part.lod[0].corners.empty()&&part.lod[1].corners.empty());

        // A dense sheet should survive two reductions. The source index
        // list keeps its winding even when the actor transform flips it.
        constexpr int cells=22,stride=cells+1;
        vertices.clear();
        indices.clear();
        std::vector<int> expanded;
        auto triangle=[&](int a,int b,int c){
            for(int id:{a,b,c})indices.push_back(uint16_t(id));
            if(flip)std::swap(b,c);
            for(int id:{a,b,c}){
                expanded.push_back(id);
                vertices.push_back({.3f*(id%stride),.3f*(id/stride),0,0});
            }
        };
        for(int y=0;y<cells;++y)for(int x=0;x<cells;++x){
            const int a=y*stride+x;
            triangle(a,a+1,a+stride+1);
            triangle(a,a+stride+1,a+stride);
        }
        utvk::RayMaterials::Section grid{0,uint32_t(vertices.size()),{}};
        meshes::distantSection(grid,vertices.data(),indices.data(),flip);
        size_t previous=vertices.size();
        for(const auto& lod:grid.lod){
            assert(!lod.corners.empty()&&lod.corners.size()%3==0&&lod.corners.size()<previous);
            assert(std::isfinite(lod.error)&&lod.error>0);
            previous=lod.corners.size();
            std::map<std::pair<int,int>,unsigned> edges;
            auto edge=[&](int a,int b){++edges[{std::min(a,b),std::max(a,b)}];};
            auto point=[&](size_t i){
                assert(lod.corners[i]<expanded.size());
                return expanded[lod.corners[i]];
            };
            // Integer grid units make the signed area and winding exact.
            int area=0;
            for(size_t i=0;i<lod.corners.size();i+=3){
                const int a=point(i),b=point(i+1),c=point(i+2);
                const int cross=(b%stride-a%stride)*(c/stride-a/stride)
                               -(b/stride-a/stride)*(c%stride-a%stride);
                assert(flip?cross<0:cross>0);
                area+=cross;
                edge(a,b);edge(b,c);edge(c,a);
            }
            assert(area==(flip?-2:2)*cells*cells);
            // Every original boundary segment occurs once. All internal
            // edges must be shared, with no cracks or non-manifold joins.
            int border=0;
            for(const auto& [ends,count]:edges){
                const auto [a,b]=ends;
                const bool horizontal=b==a+1&&a/stride==b/stride&&(a/stride==0||a/stride==cells);
                const bool vertical=b==a+stride&&(a%stride==0||a%stride==cells);
                if(horizontal||vertical){assert(count==1);++border;}
                else assert(count==2);
            }
            assert(border==4*cells);
        }
    }
}

int wmain(int argc, wchar_t** argv) {
    checkDistantSections();
    assert(!safeName("..") && !safeName("x:y") && !safeName("../a") && safeName("DM-Example"));
    assert(!safeName("NUL") && !safeName("com1.ut2") && !safeName("LPT2") &&
           !safeName("\\\\server") && !safeName("bad.") && !safeName("bad "));
    assert(!levelToken(nullptr) && mapName(nullptr).empty());
    const std::uint8_t sample[]={0x42,1,0xc1,1,0x80,0x40};
    Reader reader(sample,sizeof(sample));
    assert(reader.compact()==66 && reader.compact()==-65 && reader.compact()==0);
    try { reader.compact(); return 2; } catch(const std::runtime_error&) {}
    const auto rejects=[](auto operation) {
        try { operation(); }
        catch(const std::runtime_error&) { return true; }
        return false;
    };
    const std::uint8_t truncated[]={0x40,0x80,0x80,0x80,0x80};
    assert(rejects([&] { Reader(truncated,5).compact(); }));
    assert(rejects([&] { Reader(sample,2).take(std::size_t(-1)); }));
    assert(rejects([&] { Reader(sample,2).count(0); }));
    assert(rejects([&] { Reader(sample,2).count(4); }));
    assert(rejects([&] { Reader(sample,2).nameString(); }));
    assert(rejects([&] { Reader(sample,4).slice(3).u32(); }));
    assert(rejects([&] { mapPath(L"../Unexpected"); }));
    const std::uint8_t mask[]={1,1,0,0,128};
    terrain::Bits bits;
    bits.read(Reader(mask,5));
    assert(bits.at(0) && bits.at(31) && !bits.at(30) && !bits.at(32) && bits.at(32,true));
    assert(rejects([&] { bits.read(Reader(mask,4)); }));
    int errors=0;
    for(int i=1;i<argc;++i) {
        const std::filesystem::path file=argv[i];
        const auto start=std::chrono::steady_clock::now();
        try {
            LevelPackage p(file);
            checkWater(p,file.filename());
            checkBatchedMeshes(p);
            checkStaticMaterials(p);
            Entry invalid;
            invalid.offset=-1;
            assert(rejects([&]{p.reader(invalid);}));
            invalid.offset=1;invalid.size=INT32_MAX;
            assert(rejects([&]{p.reader(invalid);}));
            MaterialColors palette(p);
            if(file.filename()=="CTF-Paydor-Alpha-2.ut2")checkShadowMesh(p,palette);
            std::vector<utvk::RayVertex> vertices;
            utvk::RayMaterials materials;
            appendBsp(p,vertices,6'000'000,palette,&materials);
            if(file.filename()=="DM-Gael.ut2"){
                const auto& grid=materials.lights.back();
                assert(grid.cone[3]==-3&&grid.cone[0]==320&&grid.cone[1]==384&&
                       grid.position[0]==0&&grid.position[1]==0&&grid.position[2]==-560&&grid.cone[2]==64);
                assert(std::count_if(materials.lights.begin(),materials.lights.end(),
                    [](const auto& l){return l.cone[3]==-3;})==1);
                // The translucent sheet cannot occlude its own light.
                // Keep the solid grates on both sides of the plane.
                bool upper=false,lower=false;
                for(size_t i=0;i<vertices.size();i+=3){
                    const auto& a=vertices[i];const auto& b=vertices[i+1];const auto& c=vertices[i+2];
                    if(a.z==-560&&b.z==-560&&c.z==-560)
                        assert(std::abs(a.x+b.x+c.x)>=960||std::abs(a.y+b.y+c.y)>=1152);
                    if(a.x==320&&b.x==320&&c.x==320){
                        upper|=std::max({a.z,b.z,c.z})>-560;
                        lower|=std::min({a.z,b.z,c.z})<-560;
                    }
                }
                assert(upper&&lower);
            }
            if(file.filename()=="DM-DE-Osiris2.ut2")checkObelisk(p,palette,vertices,materials);
            if(file.filename()=="CTF-December.ut2")checkLightCones(p,palette);
            if(file.filename()=="CTF-Lostfaith.ut2"||file.filename()=="CTF-Avaris.ut2")
                checkCaveMeshes(p,palette);
            if(file.filename()=="CTF-Magma.ut2")checkFixtureLights(materials,true);
            if(file.filename()=="CTF-Lostfaith.ut2")checkFixtureLights(materials,false);
            {
                utvk::RayMaterials fixtures;
                appendFixtureLights(p,fixtures);
                std::vector<utvk::RayLight> extra,spots;
                for(const auto& l:fixtures.lights){
                    if(!l.cone[3]){extra.push_back(l);continue;}
                    assert(l.cone[0]==0&&l.cone[1]==0&&l.cone[2]==-1);
                    assert(l.cone[3]>.7f&&l.cone[3]<.9f&&l.radius>180.f&&l.strength>0);
                    spots.push_back(l);
                }
                assert(fixtures.weaponSpots.size()==spots.size());
                for(auto i:fixtures.weaponSpots)
                    assert(i<fixtures.lights.size()&&fixtures.lights[i].cone[3]>.7f);
                auto spotAt=[&](float x,float y,float z){
                    return std::any_of(spots.begin(),spots.end(),[&](const auto& l){
                        return std::abs(l.position[0]-x)<.1f&&std::abs(l.position[1]-y)<.1f&&
                               std::abs(l.position[2]-z)<.1f;
                    });
                };
                if(file.filename()=="CTF-Paydor-Alpha-2.ut2"){
                    assert(spots.size()==22);
                    assert(spotAt(1776,-2128,131.88f+27.2f+96)); // hidden xWeaponBase
                    assert(spotAt(1761.91f,-924.93f,188.54f+50+96)); // NewWeaponBase
                    assert(spotAt(1436.09f,-2569.82f,860.18f+50+96)); // default locker
                }
                if(file.filename()=="DM-VulkanLab.ut2"){
                    assert(spots.size()==18&&spotAt(-2752,-804,158));
                    assert(spotAt(1344,-804,170)&&spotAt(2752,-500,170)&&spotAt(1344,-500,170));
                    assert(!spotAt(2752,804,170)); // standard Double Damage
                }
                if(file.filename()=="ONS-Torlan.ut2")assert(spots.size()==17); // 7 + 10 racks
                if(file.filename()=="CTF-Lostfaith.ut2")assert(spots.size()==12);
                if(file.filename()=="DM-Insidious.ut2"){
                    assert(extra.size()==5&&fixtures.embers.size()==3);
                    for(auto k:fixtures.embers)assert(fixtures.lights.at(k).position[2]==32);
                    assert(std::count_if(extra.begin(),extra.end(),[](auto& l){
                        return l.position[2]==144&&l.color[1]>.8f&&l.color[2]>.9f;
                    })==2);
                }
                if(file.filename()=="CTF-Smote.ut2"){
                    // Four bridge jets. No additional light for the 147
                    // smoke, wall sconce, brazier and backdrop xEmitters.
                    assert(extra.size()==4);
                    assert(std::count(fixtures.flameLights.begin(),fixtures.flameLights.end(),utvk::jetAnchor)==4);
                    for(const auto& l:extra){
                        assert(std::abs(std::abs(l.position[1])-1950)<150);
                        assert(l.position[2]>1250&&l.position[2]<1420);
                        assert(l.color[0]>l.color[1]&&l.color[1]>l.color[2]&&l.strength>0);
                    }
                }
                if(file.filename()=="CTF-Grendelkeep.ut2"||file.filename()=="DM-DE-Grendelkeep.ut2"){
                    // Both packages still export deleted weapon pedestals.
                    assert(spots.size()==(file.filename()=="CTF-Grendelkeep.ut2"?16u:7u));
                    assert(extra.size()==(file.filename()=="CTF-Grendelkeep.ut2"?90u:45u));
                    for(const auto& l:extra)assert(l.cone[3]==0&&l.color[2]>.75f&&l.radius>=165.f);
                }
                if(file.filename()=="DM-1on1-Crash.ut2"){
                    assert(extra.size()==1&&extra.front().color[1]>.6f&&extra.front().color[2]<.2f);
                    assert(std::abs(extra.front().position[2]+246)<.5f);
                }
                // Five yellow pads among nineteen fields. Chrome uses red and blue.
                if(file.filename()=="DM-Plunge.ut2")assert(extra.size()==5);
                if(file.filename()=="CTF-Chrome.ut2")assert(extra.empty());
            }
            if(file.filename()=="DM-VulkanLab.ut2" || file.filename()=="DM-HammLab.ut2"){
                assert(mirrorTexture(p)<0);
                checkLab(vertices,materials,file.filename()=="DM-VulkanLab.ut2");
                if(std::filesystem::is_regular_file(file.parent_path().parent_path()/"Textures"/"AW-Shaders.utx")){
                    bool warm=false;
                    for(std::size_t k=0;k<p.imports.size();++k){
                        const int ref=-1-int(k);
                        if(p.objectName(ref)!="MoltenSteel1")continue;
                        const auto rgb=palette.color(p,ref);
                        warm=(rgb&255)>210&&((rgb>>8)&255)>120&&((rgb>>16)&255)<155;
                        assert(std::count_if(vertices.begin(),vertices.end(),
                            [&](const auto& v){return v.color==rgb;})>=6);
                    }
                    assert(warm);
                }
            }
            if(file.filename()=="CTF-Paydor-Alpha-2.ut2")checkBathroom(p,palette,vertices,materials);
            if(!mirrorTexture(p)&&!bathroomMesh(p))assert(materials.coords.empty() && materials.texels.empty() &&
                                        materials.mirrors.empty());
            const auto cones=std::count_if(materials.lights.begin(),materials.lights.end(),
                [](const auto& l){return l.cone[3]>0.f;});
            printf("%zu steady lights, %zu spotlights\n",materials.lights.size(),std::size_t(cones));
            if(file.filename()=="DM-DE-Ironic.ut2")
                assert(std::count_if(materials.lights.begin(),materials.lights.end(),
                    [](const auto& l){return l.cone[3]==-2.f&&l.radius==3225.f;})==3);
            if(file.filename()=="CTF-AbsoluteZero.ut2")assert(cones==510);
            if(file.filename()=="CTF-Avaris.ut2")assert(cones==12);
            if(file.filename()=="CTF-Lostfaith.ut2"){
                assert(cones==2);
                assert(std::count_if(materials.lights.begin(),materials.lights.end(),
                    [](const auto& l){return l.cone[3]<0.f;})==10);
            }
            for(const auto& l:materials.lights){
                assert(l.strength>0 && std::isfinite(l.strength) && l.radius>=0);
                if(l.cone[3]>0.f)assert(l.cone[3]<1.f&&std::abs(l.cone[0]*l.cone[0]+
                    l.cone[1]*l.cone[1]+l.cone[2]*l.cone[2]-1.f)<.0001f);
            }
            if(file.filename()=="CTF-Paydor-Alpha-2.ut2")
                assert(std::any_of(materials.lights.begin(),materials.lights.end(),
                    [](const auto& l){return !l.radius&&l.position[2]>.5f;}));
            assert(vertices.size()%3==0);
            std::size_t tinted=0;
            for(const auto& v:vertices) {
                assert(std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z));
                tinted+=v.color!=0xff777777u;
            }
            const auto triangles=vertices.size()/3;
            std::vector<utvk::RayVertex> terrains;
            const bool imported=appendTerrain(p,terrains,6'000'000,palette);
            assert(imported==!terrains.empty());
            assert(terrains.size()%6==0);
            std::size_t active=0, actors=0;
            for(std::size_t j=0;j<p.exports.size();++j) {
                if(p.className(int(j+1))!="TerrainInfo")continue;
                ++actors;
                vertices.clear();
                terrain::append(p,p.exports[j],vertices,6'000'000,palette);
                active+=vertices.size();
            }
            assert(active==terrains.size());
            if(active) {
                terrains.resize(3);
                assert(!appendTerrain(p,terrains,8,palette));
                assert(terrains.size()==3);
            }
            const auto dt=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
            printf("%s version=%d triangles=%zu colored=%zu terrain=%zu actors=%zu ms=%.1f\n",file.filename().string().c_str(),p.version,
                triangles,tinted/3,active/3,actors,dt);
#ifdef UTVK_MAP_PACKAGES
            checkMappedPackage(file);
#endif
            if(triangles){
                vertices.resize(3);
                appendBsp(p,vertices,8,palette);
                assert(vertices.size()==6);
            }
        } catch(const std::exception& e) {
            fprintf(stderr,"%s: %s\n",file.filename().string().c_str(),e.what());
            ++errors;
        }
    }
    return errors?1:0;
}
