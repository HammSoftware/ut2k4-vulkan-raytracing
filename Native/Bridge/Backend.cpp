// Native Vulkan implementation of the UE2 material/stream adapter API.
// No GL functions or graphics contexts are linked. The common adapter types
// are from UrGLDrv, MPL-2.0, pinned in Packaging/bridge-deps.ps1.
#include "../../external/UrGLDrv/src/gl/gl_backend.h"
#include "../Renderer.h"
#include "../Profile.h"
#include <memory>
#include <cstdio>
#include <cwchar>
#include <cstdarg>
#include <cstring>
#include <algorithm>
#include <cmath>
#include <limits>
#include <chrono>
#include <string>
#include <fstream>
#include <stdexcept>
#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#endif

#ifndef _WIN32
#include <wchar.h>
#define _wcsnicmp wcsncasecmp
#define _wcsicmp wcscasecmp
#endif

namespace urgl {
#include "ViewHistory.inl"
#include "VertexHistory.inl"
#include "Batch.inl"
#include "Hud.inl"
#include "../../Lighting/finishes.inl"
struct Block {
    GLuint handle=0;
    int revision=0,stride=0;
    bool cube=false,opaque=false,bakedShadow=false,groundFade=false,roadOverlay=false,contactMask=false;
    uint32_t tint=0;
    enum Finish : uint8_t { None, Clear, Window, Rankin, Tank, Laminate, Polished, Magnifier, StageLED, StageBeam } glass=None;
    bool hud=false,crt=false,fern=false,bakedFloor=false,hyperblast=false,iceMask=false;
    utvk::Emission emission{};
    utvk::Finish finish{};
    bool classified=false;
    // Size of the immutable data allocated for a cached index/vertex stream.
    // FlushResource removes the block and its allocation together.
    uint32_t streamBytes=0;
};
struct Skin {
    std::vector<uint32_t> pixels;
    uint32_t shape=0,offset=~0u;
    uint32_t playerShape=0,playerOffset=0;
    bool playerUnavailable=false;
};
// Cache the decoded, lit geometry of unchanged indexed draws. No view or
// projection result is cached. Key collisions are checked byte for byte.
struct PreparedBatch {
    uint64_t rayStamp=0,lastRayFrame=0;
    size_t rayUses=0;
    struct Visibility { unsigned consecutive=0,slot=~0u; bool resident=false; };
    std::vector<Visibility> visibility;
    Visibility* stableRay(uint64_t frame){
        // The same expanded batch can occur multiple times. Give every
        // occurrence its own history and expire missing copies immediately.
        if(frame!=lastRayFrame){
            visibility.resize(frame==lastRayFrame+1?rayUses:0);
            rayUses=0;
            lastRayFrame=frame;
        }
        if(rayUses==visibility.size())visibility.emplace_back();
        auto& seen=visibility[rayUses++];
        if(seen.consecutive<8)++seen.consecutive;
        if(seen.consecutive==8&&frame%12==0)seen.resident=true;
        return seen.resident?&seen:nullptr;
    }
    void stampRays(uint64_t id){
        rayStamp=id;
        visibility.clear();
        rayUses=0;
    }
    std::vector<uint8_t> key;
    std::shared_ptr<const utvk::RasterMesh> mesh;
    std::shared_ptr<const utvk::TerrainIndices> terrainIndices;
    uint32_t globalColor{};
    bool cover=false,sharedCover=false;
    // Expanded, world-space triangles are shared across camera moves. UV
    // offsets belong to a specific skin atlas and are checked separately.
    std::vector<utvk::RayVertex> rays;
    std::vector<utvk::RayUV> uv;
    uint32_t levelPart=~0u;
    std::shared_ptr<const std::vector<utvk::RayUV>> levelSkin;
    std::array<std::shared_ptr<const utvk::RasterMesh>,2> lod;
    unsigned detail=0;
    bool reversed=false;
    static size_t storage(const std::shared_ptr<const utvk::RasterMesh>& m){
        return m?m->verts.capacity()*sizeof(utvk::Vertex)+m->indices.capacity()*4:0;
    }
    uint32_t offset{},shape{};
    unsigned lastUsed{};
    uint64_t candidate=0;
    size_t bytes() const {
        return key.capacity()+storage(mesh)+
               rays.capacity()*sizeof(utvk::RayVertex)+uv.capacity()*sizeof(utvk::RayUV)+
               (levelSkin?levelSkin->capacity()*sizeof(utvk::RayUV):0)+
               storage(lod[0])+storage(lod[1])+
               (terrainIndices?terrainIndices->values.capacity()*2:0);
    }
};
struct GeoVertex {float x=0,y=0,z=0;uint32_t color=0xffffffffu;float uv[8][2]{};float normal[3]{};float q=1;};
struct ModelInput {
    uint64_t generation{};
    size_t offset{};
    std::vector<uint8_t> key;
    std::vector<GeoVertex> vertices;
    std::vector<uint32_t> indices;
    bool tooLarge=false;
    size_t geometryBytes() const {
        return vertices.capacity()*sizeof(GeoVertex)+indices.capacity()*sizeof(uint32_t);
    }
};
struct Memory {
    // Keep both sides of a quick camera turn resident. Paydor alone uses
    // ~70 MiB per outdoor view, including the ray triangles and their UVs.
    static constexpr size_t batchLimit=160u<<20, batchCount=6144;
    bool full() const {return batchBytes>batchLimit||batches.size()>batchCount;}
    std::unordered_map<uint64_t,ModelInput> models;
    static constexpr size_t modelLimit=24u<<20;
    size_t modelBudget=0,modelCount=0;
    std::unordered_map<uint64_t,PreparedBatch> batches;
    // Translated static props must keep distinct ray caches, lighting keys
    // and LOD history. Their final local raster data can still be identical.
    // Probe a bounded weak table only on admission. Sampling chooses a slot,
    // never equality: retain every byte of baked lighting, UVs and normals.
    std::vector<std::weak_ptr<const utvk::RasterMesh>> sharedRasters;
    std::shared_ptr<const utvk::RasterMesh> raster(const utvk::Vertex* verts,size_t count,
                                                  const uint32_t* indices,size_t n,bool share){
        if(!share||!count||!n)
            return std::make_shared<const utvk::RasterMesh>(verts,count,indices,n);
        if(sharedRasters.empty())sharedRasters.resize(4096);
        uint64_t hash=count*1099511628211ull+n;
        for(size_t i:{size_t(0),count/2,count-1}){
            uint32_t x;
            memcpy(&x,&verts[i].x,sizeof(x));
            hash=(hash^x)*1099511628211ull;
            hash=(hash^verts[i].color)*1099511628211ull;
        }
        auto& slot=sharedRasters[(hash^(hash>>19)^(hash>>40))&(sharedRasters.size()-1)];
        if(auto mesh=slot.lock();mesh&&mesh->verts.size()==count&&mesh->indices.size()==n&&
           !memcmp(mesh->indices.data(),indices,n*sizeof(*indices))&&
           !memcmp(mesh->verts.data(),verts,count*sizeof(*verts)))return mesh;
        auto mesh=std::make_shared<const utvk::RasterMesh>(verts,count,indices,n);
        slot=mesh;
        return mesh;
    }
    // A translated instance gets a distinct key, even if it is moving
    // continuously. Check each new entry just once, four submissions later.
    // Keep revisited meshes under the normal budget for camera turns.
    static constexpr unsigned probation=4;
    std::vector<uint64_t> recent[probation];
    void retireUnused(unsigned frame){
        auto& candidates=recent[frame%probation];
        for(auto id:candidates){
            const auto i=batches.find(id);
            if(i==batches.end()||frame-i->second.lastUsed!=probation)continue;
            batchBytes-=i->second.bytes();
            batches.erase(i);
        }
        candidates.clear();
    }
    std::unordered_map<GLuint,uint64_t> generations;
    uint64_t serial=0;
    size_t batchBytes=0, reused=0, reusedRays=0;
    size_t retainedVerts=0, retainedIndices=0;
    unsigned lastTrim=~0u;
    std::unordered_map<uint64_t,Block> vertices,indices,texture;
    std::unordered_map<GLuint,std::vector<uint8_t>> data;
    GLuint next=3;
};
struct View;
struct AmmoPatch {
    Vec3 pivot{},center{},normal{};
    float span=0; // half-height for Shock, half-separation for paired indicators
    utvk::AmmoMask mask=utvk::AmmoMask::None;
};
static void ammoLight(View&,const AmmoPatch&);
static bool pickupAt(View&,unsigned,Vec3);
// ViewHistory gives each camera/viewport pair a slot. The number itself
// says nothing about which pass is the sky. Retain the unprojected views
// and identify the sky by its map-space camera position at frame end.
struct SkyViews {
    struct Camera { Mat4 view; float fx,fy; size_t vertices=0; };
    Camera cameras[16]{};
    void begin(){for(auto& c:cameras)c.vertices=0;}
    void observe(int slot,const RenderState& s,size_t count){
        if(unsigned(slot)>=std::size(cameras)||s.viewport.x||s.viewport.y||
           s.viewport.w!=s.mainViewport.w||s.viewport.h!=s.mainViewport.h)return;
        auto& c=cameras[slot];
        if(!c.vertices)c={s.view,s.proj.m[0],s.proj.m[5],0};
        c.vertices+=count;
    }
    void publish(utvk::RayMaterials& out)const{
        if(!out.skyValid)return;
        auto dot=[](const float* a,const float* b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];};
        const Camera *world=nullptr,*sky=nullptr;
        for(const auto& c:cameras){
            if(!c.vertices)continue;
            const auto* v=c.view.m;
            float distance2=0;
            for(int i=0;i<3;++i){
                // Row vectors: eye = -translation * transpose(view3).
                const float delta=dot(v+4*i,v+12)+out.skyEye[i];
                distance2+=delta*delta;
            }
            if(!std::isfinite(distance2))continue;
            auto& target=distance2<=4.f?sky:world;
            if(!target||target->vertices<c.vertices)target=&c;
        }
        // A missing portal, unrelated subview or different weapon FOV must
        // leave the last confirmed sky orientation intact.
        if(!world||!sky||fabsf(world->fx-sky->fx)>.001f||fabsf(world->fy-sky->fy)>.001f)return;
        utvk::Transform result{};
        for(int i=0;i<3;++i)for(int j=0;j<3;++j)
            result.column[4*i+j]=dot(world->view.m+4*i,sky->view.m+4*j);
        result.column[15]=1;
        out.skyRotation=result;
    }
};
struct View {
    std::unique_ptr<utvk::Renderer> renderer;
    void* window{};
    int width{},height{};
    Memory memory;
    std::vector<utvk::Vertex> verts;
    std::vector<utvk::LayerVertex> layerVerts;
    std::vector<utvk::Draw> draws;
    std::vector<uint32_t> indices;
    bool pendingDepth=false,pendingStencil=false,pendingColor=false;
    uint32_t clearRGBA=0;
    unsigned stencilClear=0;
    float depth=1;
    unsigned submitted=0;
    using Clock=std::chrono::steady_clock;
    Clock::time_point started;
    Clock::time_point opening;
    OutputRate outputRate;
    double collectMs=0,renderMs=0,poseMs=0,itemMs=0;
    Clock::time_point poseStart;
    bool timing=false,tracing=false;
    // collectMs includes UE2 work between callbacks. Keep nested bridge
    // costs exclusive, and take no clock samples outside UTVK_PROFILE.
    struct SceneCosts {
        Clock::duration indexed{},cached{},decoded{},rays{},finish{};
        Clock::duration* current=nullptr;
    } cpu;
    struct Measure {
        SceneCosts* costs=nullptr;
        Clock::duration* outer{};
        Clock::time_point start;
        Measure(View& v,Clock::duration& bucket){
            if(!v.timing)return;
            costs=&v.cpu;
            outer=costs->current;
            costs->current=&bucket;
            start=Clock::now();
        }
        ~Measure(){
            if(!costs)return;
            auto elapsed=Clock::now()-start;
            *costs->current+=elapsed;
            if(outer)*outer-=elapsed;
            costs->current=outer;
        }
    };
    double bitmapMs=0;
    size_t bitmapBytes=0,bcBytes=0;
    struct { size_t cover{},lit{},terrain{}; } decoded;
    struct { size_t deferred{},added{},hits{},vertices{},budgetMiss{},keyMiss{},skippedBytes{}; } modelStats;
    ViewHistory history;
    SkyViews skyViews;
    VertexHistory animation;
    utvk::RayScene world;
    // A monotonically increasing stamp identifies immutable expanded
    // triangles including their skin flags. Never retain cache pointers.
    uint64_t nextRayStamp=0,rayFrame=0;
    struct ResidentRange { uint64_t stamp,frame; size_t first,count; };
    std::vector<ResidentRange> residentRanges;
    // Slot IDs survive compaction. Only the opaque BLAS uses this order,
    // never raster draws, transparent effects or the pose stream.
    std::vector<unsigned> residentOrder,freeRanges;
    size_t residentBatches=0,residentVertices=0;
    uint64_t previousResidentRevision=0;
    unsigned residentReused=0,residentChanged=0;
    size_t sharedLevel=0;
    std::unordered_map<size_t,std::vector<uint32_t>> sectionsByCount;
    unsigned distantSections=0,distantSaved=0,usedLod[2]{};
    void beginResident(){
        sharedLevel=0;
        distantSections=distantSaved=usedLod[0]=usedLod[1]=0;
        for(auto& part:world.surfaces.sections)part.skin.reset();
        ++rayFrame;
        residentBatches=residentVertices=0;
        world.residentBase=world.residentRevision;
        world.residentPrefix=world.resident.size();
    }
    void truncateResident(){
        if(residentOrder.size()==residentBatches)return;
        size_t active=0,first=0;
        for(unsigned slot:residentOrder){
            auto& range=residentRanges[slot];
            if(range.frame!=rayFrame){
                world.residentPrefix=std::min(world.residentPrefix,first);
                range={};
                freeRanges.push_back(slot);
                continue;
            }
            if(first!=range.first){
                // Compact in physical order, so an overlapping move cannot
                // overwrite the next range. The UV stream stays in lockstep.
                memmove(world.resident.data()+first,world.resident.data()+range.first,
                        range.count*sizeof(utvk::RayVertex));
                if(reflections)memmove(world.residentUV.data()+first,world.residentUV.data()+range.first,
                                       range.count*sizeof(utvk::RayUV));
                range.first=first;
            }
            residentOrder[active++]=slot;
            first+=range.count;
        }
        residentOrder.resize(active);
        world.resident.resize(residentVertices);
        world.residentUV.resize(reflections?residentVertices:0);
        ++world.residentRevision;
    }
    bool reuseResident(PreparedBatch& batch){
        auto* seen=batch.stableRay(rayFrame);
        if(!seen)return false;
        // Camera motion often reorders an unchanged set of opaque draws.
        // Confirm each occurrence once against its immutable data stamp.
        auto& slot=seen->slot;
        if(slot>=residentRanges.size()||residentRanges[slot].stamp!=batch.rayStamp||
           residentRanges[slot].frame==rayFrame){
            // Until the frame ends the previous set can still be present.
            // At capacity submit the new range to the transient list.
            if(world.resident.size()+batch.rays.size()>2100000u)return false;
            if(freeRanges.empty()){
                slot=unsigned(residentRanges.size());
                residentRanges.emplace_back();
            }else{
                slot=freeRanges.back();
                freeRanges.pop_back();
            }
            residentOrder.push_back(slot);
            residentRanges[slot]={batch.rayStamp,rayFrame,world.resident.size(),batch.rays.size()};
            world.resident.insert(world.resident.end(),batch.rays.begin(),batch.rays.end());
            if(reflections)world.residentUV.insert(world.residentUV.end(),batch.uv.begin(),batch.uv.end());
            ++world.residentRevision;
        }else residentRanges[slot].frame=rayFrame;
        ++residentBatches;
        residentVertices+=batch.rays.size();
        return true;
    }
    std::unordered_map<uint64_t,Skin> skins;
    size_t cachedTexels=0;
    size_t playerTexels=0;
    std::wstring playerPaths;
    uint64_t poseActor=0;
    bool localPawn=false;
    bool collecting=false,inventory=false,lightPose=false,vehiclePose=false;
    bool relightPoses=false;
    unsigned lampCount=0,lastLampCount=0,lampSlots=0;
    unsigned stageMask=0,stageCount=0,lastStageCount=0;
    unsigned panelCount=0,lastPanelCount=0,towerCount=0,lastTowerCount=0;
    utvk::RayLight lamps[utvk::FireflyLights::lamps]{};
    struct VisiblePart {uint64_t texture;size_t first,count;};
    std::vector<VisiblePart> visibleParts[64];
    auto& matchingParts(uint64_t texture,size_t n){
        return visibleParts[((texture>>8)^(texture>>20)^n)&63u];
    }
    std::vector<PreparedBatch> parked;
    struct Mover {
        std::wstring name;
        std::vector<utvk::RayVertex> local;
        PreparedBatch pose;
        Vec3 origin{};
        int pitch=0,yaw=0,roll=0;
        uint64_t frame=~0ull;
    };
    std::vector<Mover> movers;
    bool loggedMover=false;
    size_t vehicleSections=0,vehicleVertices=0,vehicleDuplicates=0,vehicleReused=0;
    // Chassis and mounted weapons are separate skeletal actors. Actor
    // transforms alone miss suspension, tracks and rotating turret bones.
    // Compare the actual posed triangles before retaining a parked section.
    bool visibleVehicle(uint64_t texture,size_t n,size_t before,
                        const utvk::RayVertex* part,const utvk::RayUV* coords){
        for(const auto& seen:matchingParts(texture,n)){
            if(seen.texture!=texture||seen.count!=n||seen.first+n>before)continue;
            // The normal world draw already has the mesh's UE lighting.
            // Require identical winding, bone positions, UVs and skin.
            size_t i=0;
            for(;i<n;++i){
                const auto& a=world.transient[seen.first+i];
                const auto& b=world.liveUV[seen.first+i];
                if(a.x!=part[i].x||a.y!=part[i].y||a.z!=part[i].z||b.u!=coords[i].u||
                   b.v!=coords[i].v||b.shape!=coords[i].shape||
                   ((b.offset^coords[i].offset)&0x00ffffffu))break;
            }
            if(i==n){vehicleDuplicates+=n;return true;}
        }
        return false;
    }
    void submitVehicle(uint64_t texture,size_t n){
        auto& rays=world.transient;
        auto& uv=world.liveUV;
        if(!n||rays.size()<n||rays.size()!=uv.size())return;
        const size_t first=rays.size()-n;
        const auto* part=rays.data()+first;
        const auto* coords=uv.data()+first;
        auto omit=[&](){rays.resize(first);uv.resize(first);};
        if(visibleVehicle(texture,n,first,part,coords)){omit();return;}
        vehicleVertices+=n;
        // Bound memory independently of the live geometry budget. Large
        // collections still draw normally through the transient BLAS.
        if(vehicleVertices<=384u*1024&&vehicleSections<1024){
            if(parked.size()<=vehicleSections)parked.emplace_back();
            auto& cache=parked[vehicleSections++];
            if(cache.rays.size()==n&&!memcmp(cache.rays.data(),part,n*sizeof(*part))&&
               !memcmp(cache.uv.data(),coords,n*sizeof(*coords))){
                if(reuseResident(cache)){
                    vehicleReused+=n;
                    omit();
                    return;
                }
            }else{
                if(cache.rays.size()!=n)cache=PreparedBatch{};
                cache.rays.assign(part,part+n);
                cache.uv.assign(coords,coords+n);
                cache.stampRays(++nextRayStamp);
            }
        }
        matchingParts(texture,n).push_back({texture,first,n});
    }
    // Canvas.DrawActor decodes and lights a mesh on the CPU. Rigid items
    // only need a fresh visibility decision and the current yaw each frame.
    struct Item {
        PreparedBatch solid;
        std::vector<VisiblePart> sections;
        std::vector<utvk::RayVertex> effects;
        std::vector<utvk::RayUV> uv;
        Vec3 pivot{};
        unsigned yaw=0,shell=0,light=0;
        AmmoPatch ammo;
        size_t count()const{return solid.rays.size()+effects.size();}
    };
    std::vector<Item> items;
    // Keep idle vehicle records separate from the 1024 rigid item slots.
    // A slot is only replayed on an explicit request in the current pose.
    static constexpr unsigned fleetStart=1024;
    unsigned fleetHits=0;
    uint64_t itemRevision=~0ull;
    unsigned recording=~0u;
    size_t bodyStart=0,effectStart=0,itemVertices=0;
    // PARK must remember the entire pose, including sections seen by the
    // main camera. Keep only one copy in the current ray scene. Otherwise
    // ties between the UE-lit draw and the deferred pose change GI each
    // time one of the two moves into or out of the resident BLAS.
    bool shareVehicle(const Item& item,size_t first){
        const auto& rays=item.solid.rays;
        const auto& uv=item.solid.uv;
        size_t next=0;
        auto add=[&](size_t end){
            if(next>=end)return;
            world.transient.insert(world.transient.end(),rays.begin()+next,rays.begin()+end);
            world.liveUV.insert(world.liveUV.end(),uv.begin()+next,uv.begin()+end);
        };
        for(const auto& s:item.sections){
            if(!visibleVehicle(s.texture,s.count,first,rays.data()+s.first,uv.data()+s.first))continue;
            if(!next){world.transient.resize(first);world.liveUV.resize(first);}
            add(s.first);
            next=s.first+s.count;
        }
        if(!next)return false;
        add(rays.size());
        return true;
    }
    void finishItem(){
        if(recording==~0u)return;
        auto& item=items[recording];
        recording=~0u;
        if(world.transient.size()!=world.liveUV.size()||world.effects.size()!=world.effectUV.size()||
           bodyStart>world.transient.size()||effectStart>world.effects.size())return;
        const auto count=world.transient.size()-bodyStart+world.effects.size()-effectStart;
        if(!count||count+itemVertices>896*1024)return;
        item.solid.rays.assign(world.transient.begin()+bodyStart,world.transient.end());
        item.solid.uv.assign(world.liveUV.begin()+bodyStart,world.liveUV.end());
        item.effects.assign(world.effects.begin()+effectStart,world.effects.end());
        item.uv.assign(world.effectUV.begin()+effectStart,world.effectUV.end());
        item.solid.stampRays(++nextRayStamp);
        itemVertices+=count;
        if(!item.sections.empty())shareVehicle(item,bodyStart);
    }
    bool replayItem(unsigned slot,unsigned yaw){
        if(slot>=items.size())return false;
        auto& item=items[slot];
        if(!item.count()||world.transient.size()+residentVertices+item.solid.rays.size()>2100000u||
           world.effects.size()+item.effects.size()>32768u*3u)return false;
        const bool rotate=yaw!=item.yaw;
        const float turn=(int(yaw)-int(item.yaw))*(6.28318530718f/65536.f);
        const float c=rotate?std::cos(turn):1.f,s=rotate?std::sin(turn):0.f;
        auto append=[&](auto& dest,auto& coords,const auto& vertices,const auto& uv){
            if(vertices.empty())return;
            auto first=dest.size();
            dest.insert(dest.end(),vertices.begin(),vertices.end());
            coords.insert(coords.end(),uv.begin(),uv.end());
            // Always start at the recorded orientation to avoid drift.
            if(!rotate)return;
            size_t i=first;
#if defined(_M_X64) || defined(__SSE2__)
            // Rotate two XY pairs at once. Preserve Z and packed colour,
            // including colour words which would be NaNs as floats.
            static_assert(sizeof(utvk::RayVertex)==16&&offsetof(utvk::RayVertex,z)==8);
            const auto origin=_mm_setr_ps(item.pivot.x,item.pivot.y,item.pivot.x,item.pivot.y);
            const auto right=_mm_setr_ps(c,s,c,s),up=_mm_setr_ps(-s,c,-s,c);
            for(;i+1<dest.size();i+=2){
                __m128 a,b;
                memcpy(&a,&dest[i],16);memcpy(&b,&dest[i+1],16);
                const auto xy=_mm_sub_ps(_mm_movelh_ps(a,b),origin);
                const auto x=_mm_shuffle_ps(xy,xy,_MM_SHUFFLE(2,2,0,0));
                const auto y=_mm_shuffle_ps(xy,xy,_MM_SHUFFLE(3,3,1,1));
                const auto pos=_mm_add_ps(_mm_add_ps(origin,_mm_mul_ps(x,right)),_mm_mul_ps(y,up));
                a=_mm_shuffle_ps(pos,a,_MM_SHUFFLE(3,2,1,0));
                b=_mm_shuffle_ps(pos,b,_MM_SHUFFLE(3,2,3,2));
                memcpy(&dest[i],&a,16);memcpy(&dest[i+1],&b,16);
            }
#endif
            for(;i<dest.size();++i){
                auto& p=dest[i];
                float x=p.x-item.pivot.x,y=p.y-item.pivot.y;
                p.x=item.pivot.x+x*c-y*s;
                p.y=item.pivot.y+x*s+y*c;
            }
        };
        if(!item.solid.rays.empty()&&(item.sections.empty()||!shareVehicle(item,world.transient.size()))&&
           (rotate||!reuseResident(item.solid)))
            append(world.transient,world.liveUV,item.solid.rays,item.solid.uv);
        append(world.effects,world.effectUV,item.effects,item.uv);
        if(item.light)pickupAt(*this,item.light,item.pivot);
        if(item.ammo.mask!=utvk::AmmoMask::None){
            auto patch=item.ammo;
            auto spin=[&](Vec3 q,Vec3 pivot){
                float x=q.x-pivot.x,y=q.y-pivot.y;
                return Vec3{pivot.x+x*c-y*s,pivot.y+x*s+y*c,q.z};
            };
            patch.center=spin(patch.center,item.pivot);
            patch.pivot=spin(patch.pivot,item.pivot);
            patch.normal=spin(patch.normal,{});
            ammoLight(*this,patch);
        }
        memory.reusedRays+=item.count();
        return true;
    }
    std::string itemCommand(const wchar_t* cmd){
        finishItem();
        if(!wcsncmp(cmd,L"VULKANMENU ITEMS ",17)){
            // Validate the entire batch before making any change. An
            // unsupported command causes the menu to submit every mesh.
            unsigned list[12],count=0,misses=0;
            cmd+=16;
            while(*cmd){
                if(count>=12||*cmd++!=' '||*cmd<'0'||*cmd>'9')return "MISS";
                wchar_t* end=nullptr;
                auto packed=std::wcstoul(cmd,&end,10);
                if(packed>=(1024u<<16))return "MISS";
                list[count++]=packed;
                cmd=end;
            }
            for(unsigned i=0;i<count;++i)
                if(!replayItem(list[i]>>16,list[i]&65535u))misses|=1u<<i;
            return "OK "+std::to_string(misses);
        }
        unsigned slot,yaw,shell=0,light=0;
        Vec3 pivot{};
        if(std::swscanf(cmd,L"VULKANMENU RECORD %u %u %f,%f,%f %u %u",&slot,&yaw,&pivot.x,&pivot.y,&pivot.z,&shell,&light)>=5&&
           slot<1024&&yaw<=65535&&std::isfinite(pivot.x)&&std::isfinite(pivot.y)&&std::isfinite(pivot.z)){
            if(items.size()<=slot)items.resize(slot+1);
            auto& item=items[slot];
            itemVertices-=item.count();
            item=Item{};
            item.pivot=pivot;item.yaw=yaw;
            item.shell=shell<=3?shell:0;
            if(light&&pickupAt(*this,light,pivot))item.light=light;
            bodyStart=world.transient.size();effectStart=world.effects.size();
            recording=slot;
            return "OK";
        }
        return "MISS";
    }
    bool reflectiveDraw=false;
    bool reflections=false;
    // The pinned material adapter has no field for the source graph.
    // Save its water and weapon classifications alongside the UE2 material stack.
    struct WaterSkin {
        std::wstring name;
        unsigned flags;
        std::vector<Vec3> origins;
    };
    std::vector<WaterSkin> fluids;
    WaterSkin caustics{L"",utvk::Draw::PoolCaustics,{}};
    WaterSkin sewerCaustics{L"",utvk::Draw::PoolCaustics|utvk::Draw::SewerWater,{}};
    const WaterSkin* water=nullptr;
    const WaterSkin* waterStack[UrGLBackend::kMaxStateDepth]{};
    utvk::WeaponFinish weapon{},weaponStack[UrGLBackend::kMaxStateDepth]{};
    bool mirrorMotion=false;
    unsigned loggedWater=0,loggedEmission=0;
    struct Jet {
        Vec3 anchor{},sum{};
        float weight=0;
        unsigned slot=~0u,sprites=0;
        bool drawn=false;
    };
    Jet jets[8]{};
    unsigned jetCount=~0u;
    bool lostfaith=false;
    float lodScale=1.f;
    bool doorPending=false;
    void* loadedLevel=nullptr;
    bool traceWorld=false;
    bool needCamera=false;
    bool foundView=false;
    float sceneFocal=0;bool foreground=false;
    bool active=false;
};
static std::unordered_map<UrGLBackend*,View>& registry(){
    static std::unordered_map<UrGLBackend*,View> r;
    return r;
}
static View& view(UrGLBackend& b){return registry().at(&b);}

// Account for the full ordinary atlas and room for later dynamic geometry.
// Never let an optional character mip push a large map past the SSBO limit.
static size_t playerRoom(const View& v){
    using Scene=utvk::RayScene;
    const auto& m=v.world.surfaces;
    constexpr size_t header=1u<<20;
    constexpr size_t dynamicUV=2100000u+32768u*3u;
    const size_t reserved=header+(m.coordCount()+dynamicUV)*sizeof(utvk::RayUV)
                         +(m.texels.size()+Scene::baseSkinLimit)*sizeof(uint32_t);
    if(reserved>=Scene::maxMaterialBytes)return 0;
    const size_t limit=std::min(Scene::playerSkinLimit,(Scene::maxMaterialBytes-reserved)/sizeof(uint32_t));
    // Keep at least a face and a body available if the local pawn draws last.
    const size_t used=v.playerTexels+(v.localPawn?0:2u*512*512);
    return limit>used?limit-used:0;
}

bool WantsPlayerSkin(UrGLBackend& b,uint64_t id){
    const auto& v=view(b);
    if(!v.collecting||v.playerPaths.empty()||!v.reflections||v.inventory||v.lightPose||v.vehiclePose)return false;
    const auto skin=v.skins.find(id);
    if(skin==v.skins.end()||skin->second.playerShape||skin->second.playerUnavailable||playerRoom(v)<512u*512)return false;
    const auto tex=v.memory.texture.find(id);
    return tex!=v.memory.texture.end()&&!tex->second.cube;
}

bool MatchesPlayerSkin(UrGLBackend& b,const wchar_t* path){
    if(!path||!*path)return false;
    const auto& list=view(b).playerPaths;
    const size_t length=wcslen(path);
    for(size_t begin=0;begin<list.size();){
        const auto end=list.find(L' ',begin);
        const size_t n=(end==std::wstring::npos?list.size():end)-begin;
        if(n==length&&!_wcsnicmp(list.data()+begin,path,n))return true;
        if(end==std::wstring::npos)break;
        begin=end+1;
    }
    return false;
}

// Avoid reloading every mip on every frame if this revision has no readable
// colour data. A fresh texture upload, resource flush or level change retries.
void SkipPlayerSkin(UrGLBackend& b,uint64_t id,int revision){
    if(WantsPlayerSkin(b,id)&&view(b).memory.texture.at(id).revision==revision)
        view(b).skins.at(id).playerUnavailable=true;
}

void SetPlayerSkin(UrGLBackend& b,uint64_t id,int revision,unsigned width,unsigned height,std::vector<uint32_t> rgba){
    if(!width||!height||width>512||height>512||rgba.size()!=width*height||!WantsPlayerSkin(b,id))return;
    auto& v=view(b);
    if(v.memory.texture.at(id).revision!=revision)return;
    auto& skin=v.skins.at(id);
    auto& atlas=v.world.skinTexels;
    // Append only. Resident UVs and recorded items may still use the small tile.
    const auto start=uint32_t(atlas.size());
    atlas.insert(atlas.end(),rgba.begin(),rgba.end());
    skin.playerOffset=start;
    skin.playerShape=width|(height<<16);
    v.playerTexels+=rgba.size();
}
void SetPaydorDoor(UrGLBackend& b,bool enabled){view(b).doorPending=enabled;}
void SetLostfaith(UrGLBackend& b,bool enabled){view(b).lostfaith=enabled;}
void SetFlagLight(UrGLBackend& b,const utvk::RayLight& flag){
    auto& v=view(b);
    if(!v.active||!v.traceWorld||v.collecting||b.State().offscreenTarget||v.history.index()!=0)return;
    auto& lamps=v.world.frameLights;
    if(lamps.size()>=48)return;
    // Reserve its normal position in the light list using the source colour.
    // UE2's Alpha is a *receiver* fade. One mesh's changing blend must not
    // pulse the entire RT scene as the order of the visible meshes changes.
    for(const auto& l:lamps)if(!memcmp(l.position,flag.position,sizeof(flag.position)))return;
    lamps.push_back(flag);
}
void SetLightTime(UrGLBackend& b,float time){view(b).world.lightTime=time;}
void AddWaterSurface(UrGLBackend& b,const std::wstring& name,unsigned flags,float x,float y,float z){
    auto& v=view(b);
    for(auto& skin:v.fluids)if(skin.name==name){
        skin.origins.push_back({x,y,z});
        return;
    }
    if(v.fluids.size()<32)v.fluids.push_back({name,flags,{{x,y,z}}});
}
bool SetWaterMaterial(UrGLBackend& b,const wchar_t* name,bool caustics){
    auto& v=view(b);
    v.water=nullptr;
    if(caustics&&v.lostfaith)v.water=&v.caustics;
    else if(caustics&&std::any_of(v.fluids.begin(),v.fluids.end(),[](const auto& f){
        return (f.flags&utvk::Draw::SewerWater)!=0;
    }))v.water=&v.sewerCaustics;
    else if(name)for(const auto& skin:v.fluids)if(!_wcsicmp(name,skin.name.c_str())){
        v.water=&skin;
        break;
    }
    return v.water!=nullptr;
}
void TagGlass(UrGLBackend& b,uint64_t id,bool window){
    auto& cache=view(b).memory.texture;
    auto it=cache.find(id);
    if(it!=cache.end())it->second.glass=window?Block::Window:Block::Clear;
}
void TagMagnifier(UrGLBackend& b,uint64_t id){
    auto& cache=view(b).memory.texture;
    auto it=cache.find(id);
    if(it!=cache.end())it->second.glass=Block::Magnifier;
}
void TagStageLED(UrGLBackend& b,uint64_t id,bool beam){
    auto& cache=view(b).memory.texture;
    auto it=cache.find(id);
    if(it!=cache.end())it->second.glass=beam?Block::StageBeam:Block::StageLED;
}
void TagLaminate(UrGLBackend& b,uint64_t id,bool polished){
    auto& cache=view(b).memory.texture;
    auto it=cache.find(id);
    if(it!=cache.end())it->second.glass=polished?Block::Polished:Block::Laminate;
}
void TagTank(UrGLBackend& b,uint64_t id){
    auto& cache=view(b).memory.texture;
    auto it=cache.find(id);
    if(it!=cache.end())it->second.glass=Block::Tank;
}
void TagRankinPane(UrGLBackend& b,uint64_t id){
    auto& cache=view(b).memory.texture;
    auto it=cache.find(id);
    if(it!=cache.end())it->second.glass=Block::Rankin;
}
void TagCrt(UrGLBackend& b,uint64_t id){
    auto& cache=view(b).memory.texture;
    auto it=cache.find(id);
    if(it!=cache.end())it->second.crt=true;
}
void TagBakedFloor(UrGLBackend& b,uint64_t id){
    auto& cache=view(b).memory.texture;
    auto it=cache.find(id);
    if(it!=cache.end())it->second.bakedFloor=true;
}
void TagRoadOverlay(UrGLBackend& b,uint64_t id){
    auto& cache=view(b).memory.texture;
    const auto it=cache.find(id);
    if(it!=cache.end())it->second.roadOverlay=true;
}
void TagHyperblast(UrGLBackend& b,uint64_t id){
    auto& cache=view(b).memory.texture;
    auto it=cache.find(id);
    if(it!=cache.end())it->second.hyperblast=true;
}
void TagIceMask(UrGLBackend& b,uint64_t id){
    auto& cache=view(b).memory.texture;
    const auto it=cache.find(id);
    if(it!=cache.end())it->second.iceMask=true;
}
void TagFern(UrGLBackend& b,uint64_t id){
    auto& cache=view(b).memory.texture;
    auto it=cache.find(id);
    if(it!=cache.end())it->second.fern=true;
}
void TagHud(UrGLBackend& b,uint64_t id){
    auto& cache=view(b).memory.texture;
    auto it=cache.find(id);
    if(it!=cache.end())it->second.hud=true;
}
void TagEmission(UrGLBackend& b,uint64_t id,utvk::Emission kind){
    auto& cache=view(b).memory.texture;
    auto it=cache.find(id);
    if(it!=cache.end())it->second.emission=kind;
}
void SetWeaponFinish(UrGLBackend& b,utvk::WeaponFinish finish){view(b).weapon=finish;}
void TagFinish(UrGLBackend& b,uint64_t id,const wchar_t* name){
    auto& v=view(b);
    if(!v.relightPoses)return;
    auto& cache=v.memory.texture;
    auto it=cache.find(id);
    if(it!=cache.end()&&!it->second.classified){
        it->second.finish=architecturalFinish(name);
        it->second.classified=true;
    }
}
utvk::RayScene* newLevel(UrGLBackend& b,void* token,bool& reflections){
    auto& v=view(b);
    if(!token||v.loadedLevel==token||!v.renderer)return nullptr;
    const auto stats=v.renderer->stats();
    // Native lighting and reflections can already be active while the
    // upscaler is being discovered. Import once for the current level.
    reflections=stats.reflections;
    if(!stats.rayQueries&&!reflections)return nullptr;
    if(!v.skins.empty()){
        // Keep mip copies for as long as UE2 keeps the corresponding
        // textures. FlushResource/FlushAllResources evict both together.
        // Only the offsets into the previous level's atlas expire here.
        for(auto& entry:v.skins){
            entry.second.offset=~0u;
            entry.second.playerShape=entry.second.playerOffset=0;
            entry.second.playerUnavailable=false;
        }
    }
    v.loadedLevel=token;
    v.parked.clear();
    v.movers.clear();
    v.loggedMover=false;
    for(auto& parts:v.visibleParts)parts.clear();
    v.vehicleSections=0;
    v.water=nullptr;
    v.fluids.clear();
    v.loggedWater=0;
    v.loggedEmission=0;
    v.jetCount=~0u;
    v.memory.batches.clear();v.memory.batchBytes=0;
    v.memory.sharedRasters.clear();
    for(auto& list:v.memory.recent)list.clear();
    v.memory.models.clear();v.memory.modelBudget=v.memory.modelCount=0;
    v.world.level.clear();
    v.world.surfaces={};
    v.sectionsByCount.clear();
    v.world.skinTexels.clear();
    v.playerTexels=0;
    v.playerPaths.clear();
    ++v.world.skinRevision;
    v.world.terrainLoaded=false;
    ++v.world.revision;
    return &v.world;
}
static View& view(const UrGLBackend& b){return registry().at(const_cast<UrGLBackend*>(&b));}
static void diagnostic(const char* fmt,...){
    // One CRT-owned append handle, including during profiling. Keep
    // complete lines visible to crash diagnostics without reopening it.
    static FILE* const f=fopen(utvk::profileFile("VKDriver.log").c_str(),"a");if(!f)return;
    va_list ap;va_start(ap,fmt);vfprintf(f,fmt,ap);va_end(ap);fputc('\n',f);fflush(f);
}
bool StartVulkan(UrGLBackend& b,void* hwnd,int w,int h,std::unique_ptr<utvk::Renderer> preparing){
    if(!hwnd||w<=0||h<=0)return false;
    auto& a=registry()[&b];
    if(a.renderer&&a.window==hwnd&&a.width==w&&a.height==h)return true;
    try{
        diagnostic("Start Vulkan %dx%d",w,h);
        a=View{};
        a.opening=View::Clock::now();
        a.window=hwnd;a.width=w;a.height=h;
        std::ifstream optionsFile(utvk::profileFile("VulkanDrv.ini"));
        char line[64]{};
        if(!optionsFile.getline(line,sizeof(line)))line[0]=0;
        a.renderer=preparing?std::move(preparing):std::make_unique<utvk::Renderer>();
        a.renderer->attach({unsigned(w),unsigned(h)},hwnd,line);
        uint32_t white=0xffffffff;
        a.renderer->atlas({1,1},&white);
        b.Init(nullptr);b.Resize(w,h);
        diagnostic("Vulkan ready: %dx%d",w,h);
        if(getenv("UTVK_PROFILE"))
            diagnostic("Startup ready %.2f ms",std::chrono::duration<double,std::milli>(View::Clock::now()-a.opening).count());
        return true;
    } catch (const std::exception& e){diagnostic("Initialization failed: %s",e.what());a=View{};return false;}
}
bool HasPresented(const UrGLBackend& b){
    const auto& v=view(b);
    return v.renderer&&v.renderer->stats().presents!=0;
}
void StopVulkan(UrGLBackend& b){
    auto it=registry().find(&b);
    if(it!=registry().end()){
        if(it->second.renderer){
            const auto stats=it->second.renderer->stats();
            if(stats.generation)diagnostic("NGX %ux: %u generated, %u presented",stats.generation,stats.generated,stats.presents);
            diagnostic("Stop Vulkan after %u frames, DLSS %u, lighting %u, ray query %u",stats.frames,stats.dlssFrames,stats.lightFrames,stats.queryFrames);
        }
        registry().erase(it);
    }
}
// Conservatively project a sphere onto the 16x16 lighting grid. A
// source can leave the viewport long before its last receiver does.
static bool reachesView(Vec3 c,float r,const float* p){
    return c.z+r>0&&fabsf(c.x*p[0])<=c.z+r*sqrtf(1+p[0]*p[0])&&
           fabsf(c.y*p[5])<=c.z+r*sqrtf(1+p[5]*p[5]);
}
static bool markLightTiles(uint32_t* tiles,unsigned slot,utvk::FireflyLights::Point c,const float* p){
    const float r=c.w;
    if(!reachesView({c.x,c.y,c.z},r,p))return false;
    auto edge=[&](float a,float scale,int sign){
        if(c.z<=r)return sign<0?0:15;
        const float side=a*scale+sign*r*fabsf(scale);
        const float depth=c.z+(sign*side>0?-r:r);
        return int(std::clamp(8.f*(1.f+side/depth),0.f,15.f));
    };
    const int left=edge(c.x,p[0],-1),right=edge(c.x,p[0],1);
    const int top=edge(c.y,-p[5],-1),bottom=edge(c.y,-p[5],1);
    tiles+=256*(slot/32);
    const auto bit=1u<<(slot%32);
    for(int y=top;y<=bottom;++y)for(int x=left;x<=right;++x)tiles[16*y+x]|=bit;
    return true;
}

static unsigned addPickupLight(View& v,const float* p,Vec3 eye,float radius){
    if(p[11]!=1||!(p[14]<0)||!p[0]||!p[5]||!std::isfinite(eye.x)||
       !std::isfinite(eye.y)||!std::isfinite(eye.z)||(!v.reflections&&!reachesView(eye,radius,p)))return utvk::FireflyLights::pickups;
    using F=utvk::FireflyLights;
    auto& out=v.world.fireflies;
    unsigned slot=0;
    for(;slot<F::pickups;++slot){
        const auto& a=out.pickupSources[slot];
        if(!a.w)break;
        // The normal mesh and MirrorPoses may both submit this centre.
        if(a.w!=radius)continue;
        const float x=a.x-eye.x,y=a.y-eye.y,z=a.z-eye.z;
        if(x*x+y*y+z*z<16.f*16.f)return slot;
    }
    const F::Point item{eye.x,eye.y,eye.z,radius};
    if(slot==F::pickups){
        // Only unusually dense views overflow. Keep the largest apparent
        // light volumes regardless of the order in UE2's actor array.
        auto score=[](F::Point a){return (a.x*a.x+a.y*a.y+a.z*a.z)/(a.w*a.w);};
        float worst=score(item);
        for(unsigned i=0;i<F::pickups;++i){
            float s=score(out.pickupSources[i]);
            if(s>worst){slot=i;worst=s;}
        }
        if(slot==F::pickups)return slot;
        auto* tiles=out.pickupTiles+256*(slot/32);
        for(unsigned i=0;i<256;++i)tiles[i]&=~(1u<<(slot%32));
    }
    out.pickupSources[slot]=item;
    out.ammoFaces[slot]={};
    const auto* view=v.world.view.column;
    out.pickupUp={view[8],view[9],view[10],0};
    markLightTiles(out.pickupTiles,slot,item,p);
    auto& proj=v.world.health.projection;
    proj[0]=1.f/p[0];proj[1]=-1.f/p[5];proj[2]=p[10];proj[3]=p[14];
    return slot;
}
// Resolve the light from the material section, never the pickup class alone.
// The emitting area and its normal stay attached to the mesh in world space.
// Opposite indicator panels share a centre and their half-separation.
static void ammoLight(View& v,const AmmoPatch& patch){
    using A=utvk::AmmoMask;
    using F=utvk::FireflyLights;
    const auto* m=v.world.view.column;
    const auto* p=v.world.projection.column;
    if(!m[15]||!p[0]||!p[5])return;
    auto transform=[&](Vec3 q,bool point){
        auto axis=[&](unsigned j){return q.x*m[j]+q.y*m[j+4]+q.z*m[j+8]+(point?m[j+12]:0.f);};
        return Vec3{axis(0),axis(1),axis(2)};
    };
    float kind=patch.mask==A::Shock?101.f:patch.mask==A::Link?102.f:patch.mask==A::Rocket?104.f:
               patch.mask==A::Flak?105.f:150.f;
    auto slot=addPickupLight(v,p,transform(patch.pivot,true),kind);
    if(slot>=F::pickups)return;
    const auto a=transform(patch.center,true),n=transform(patch.normal,false);
    v.world.fireflies.ammoFaces[slot]={{a.x,a.y,a.z,float(patch.mask)},{n.x,n.y,n.z,patch.span}};
}
static void captureAmmo(View& v,const Mat4& model,utvk::AmmoMask mask){
    using A=utvk::AmmoMask;
    // Local centres of the UV islands used by Lighting/ammo.glsl, in
    // unscaled WeaponStaticMesh coordinates. Model already includes PrePivot.
    Vec3 a{};
    unsigned axis=2;
    float separation=0;
    switch(mask){
    case A::Rocket:a={-6.03f,0,-.61f};break;
    case A::Shock:a={-7.27f,3.92f,2.08f};axis=1;break;
    case A::Flak:a={0,0,-2.4f};axis=1;separation=12.1f;break;
    case A::Link:a={0,0,-3};axis=1;separation=7.47f;break;
    case A::Bio:a={-.4f,0,13.2f};break;
    default:return;
    }
    const auto* m=model.m;
    auto point=[&](unsigned j){return a.x*m[j]+a.y*m[4+j]+a.z*m[8+j]+m[12+j];};
    auto* n=m+axis*4;
    float len=std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
    if(!(len>1.e-6f))return;
    AmmoPatch patch;
    patch.mask=mask;
    patch.center={point(0),point(1),point(2)};
    patch.normal={n[0]/len,n[1]/len,n[2]/len};
    patch.span=separation*len;
    if(mask==A::Shock){
        // The glowing UV window on triangles 88/89 is slightly angled.
        // Transform its normal by inverse scale before normalizing. The
        // pickup spins about world Z, so the vertical uses pickupUp.
        float x2=m[0]*m[0]+m[1]*m[1]+m[2]*m[2];
        if(!(x2>1.e-12f))return;
        auto component=[&](unsigned j){return .997513f*m[4+j]/(len*len)-.070485f*m[j]/x2;};
        const float x=component(0),y=component(1),z=component(2);
        const float inv=1.f/std::sqrt(x*x+y*y+z*z);
        patch.normal={x*inv,y*inv,z*inv};
        patch.span=20.96f*std::sqrt(m[8]*m[8]+m[9]*m[9]+m[10]*m[10]);
    }
    patch.pivot=mask==A::Bio?patch.center:Vec3{m[12],m[13],m[14]};
    if(v.recording!=~0u&&v.inventory)v.items[v.recording].ammo=patch;
    ammoLight(v,patch);
}

static void translocatorLight(View& v,const float* projection,Vec3 eye,Vec3 pivot);

// RECORD carries the optional kind for a light centred on the pickup.
// Transform the world pivot through this frame's view on every replay.
// LIGHTS still serves offset emitters, animated models and older menus.
static bool pickupAt(View& v,unsigned kind,Vec3 q){
    const auto* m=v.world.view.column;
    const auto* p=v.world.projection.column;
    if(!v.active||!v.foundView||!m[15]||!p[0]||!p[5])return false;
    auto axis=[&](unsigned j){return q.x*m[j]+q.y*m[j+4]+q.z*m[j+8]+m[j+12];};
    const Vec3 eye{axis(0),axis(1),axis(2)};
    switch(kind){
    case 421: // TransPickup has both a blue core and the ordinary golden spiral.
        translocatorLight(v,p,eye,q);
        addPickupLight(v,p,eye,99.f);break;
    case 101:case 102:case 103:case 104:case 105:case 106:
    case 76:case 90:case 100:case 120:case 144:case 150:case 160:case 190:case 196:case 208:
        // Older VulkanMenu packages used 120 for the Link pickup.
        addPickupLight(v,p,eye,kind==120?100.f:float(kind));break;
    default:return false;
    }
    return true;
}

// Current actors only. Four short records fit inside a console command.
// The old single-canister command stays compatible with existing menus.
static std::string lightCommand(View& v,const wchar_t* text,bool legacy,bool fx){
    const auto* m=v.world.view.column;
    const auto* p=v.world.projection.column;
    if(!v.active||!v.foundView||!m[15]||!p[0]||!p[5])return "OFF";
    for(unsigned i=0;i<4&&*text;++i){
        wchar_t* end=nullptr;
        unsigned kind=150;
        if(!legacy){
            kind=std::wcstoul(text,&end,10);
            if(end==text||*end!=' ')return "OFF";
            text=end+1;
        }
        float q[3];
        for(unsigned j=0;j<3;++j){
            q[j]=std::wcstof(text,&end);
            if(end==text||!std::isfinite(q[j])||(j<2&&*end!=','))return "OFF";
            text=end+(j<2);
        }
        if(fx){
            auto axis=[&](unsigned j){return q[0]*m[j]+q[1]*m[j+4]+q[2]*m[j+8]+m[j+12];};
            const Vec3 eye{axis(0),axis(1),axis(2)};
            // Only request particle geometry if the emitter's light
            // reaches the frustum. No BLAS or pickup replay is needed.
            // A long beam can cross the view even with its origin behind it.
            if(v.inventory||kind<1||kind>5||(kind==3&&!v.traceWorld)||
               (kind!=5&&!reachesView(eye,kind==1?190.f:kind==2?620.f:kind==3?1650.f:180.f,p)))return "OFF";
            if(kind==1)for(const auto& orbit:v.world.fireflies.bounds){
                if(!orbit.w)break;
                const float x=eye.x-orbit.x,y=eye.y-orbit.y,z=eye.z-orbit.z;
                if(x*x+y*y+z*z<40.f*40.f)return "OFF";
            }
            if(!v.collecting)v.lightPose=true;
            v.collecting=true;
            return "DRAW";
        }
        if(!pickupAt(v,kind,{q[0],q[1],q[2]}))return "OFF";
        if(*text&&*text++!=' ')return "OFF";
    }
    return "OK";
}

void AddMover(UrGLBackend& b,const std::string& name,std::vector<utvk::RayVertex>&& local,
              std::vector<utvk::RayUV>&& uv){
    if(local.empty()||local.size()!=uv.size()||local.size()%3)return;
    auto& m=view(b).movers.emplace_back();
    m.name.assign(name.begin(),name.end());
    m.local=std::move(local);
    // The texture belongs to the level atlas even though the geometry
    // moves. Zero-size tiles retain the baked material tint.
    for(auto& c:uv)if(c.shape)c.shape|=0x80000000u;
    m.pose.uv=std::move(uv);
}

// Cones are transient. Retain the same position in the tiled depth fallback
// and in the world-space ray pass, including off-camera sources.
static bool addCone(View& v,Vec3 a,Vec3 d,float range,float cut,Vec3 rgb,float strength,float tileCode){
    if(v.lampCount>=utvk::FireflyLights::lamps)return false;
    if(v.traceWorld){
        v.lamps[v.lampCount]={{a.x,a.y,a.z},range,{rgb.x,rgb.y,rgb.z},strength,{d.x,d.y,d.z,cut}};
    }
    if(!v.relightPoses){
        const auto* m=v.world.view.column;
        const auto* p=v.world.projection.column;
        auto axis=[&](Vec3 q,unsigned j){return q.x*m[j]+q.y*m[j+4]+q.z*m[j+8];};
        const utvk::FireflyLights::Point centre{axis(a,0)+m[12],axis(a,1)+m[13],axis(a,2)+m[14],range};
        auto& out=v.world.fireflies;
        if(p[11]==1&&p[14]<0&&p[0]&&p[5]&&markLightTiles(out.lampTiles,v.lampSlots,centre,p)){
            out.lampSources[2*v.lampSlots]=centre;
            out.lampSources[2*v.lampSlots+1]={axis(d,0),axis(d,1),axis(d,2),tileCode};
            ++v.lampSlots;
            auto& proj=v.world.health.projection;
            proj[0]=1.f/p[0];proj[1]=-1.f/p[5];proj[2]=p[10];proj[3]=p[14];
        }else if(!v.traceWorld)return false;
    }
    ++v.lampCount;
    return true;
}

enum class LampType { Headlamp, Display, Tower };
static std::string lampCommand(View& v,const wchar_t* text,LampType type){
    if(!v.active||!v.foundView||v.inventory||v.lampCount>=utvk::FireflyLights::lamps)return "OFF";
    Vec3 a;
    int pitch,yaw,roll;
    if(std::swscanf(text,L"%f,%f,%f %d,%d,%d",&a.x,&a.y,&a.z,&pitch,&yaw,&roll)!=6||
       !(std::abs(a.x)<1e7f&&std::abs(a.y)<1e7f&&std::abs(a.z)<1e7f))return "OFF";
    constexpr float unit=6.28318530718f/65536.f;
    if(type==LampType::Tower){
        if(pitch||roll||v.towerCount)return "OFF";
        const float angle=(yaw&65535)*unit,c=cosf(angle),s=sinf(angle);
        // Group the fans by face. Keep each source just outside the grille,
        // pointing away from the case, with short reach under the desk.
        auto fan=[&](float x,float y,float z,float dx,float dy,float dz,bool violet){
            Vec3 centre{a.x+x*c-y*s,a.y+x*s+y*c,a.z+z};
            Vec3 dir{dx*c-dy*s,dx*s+dy*c,dz};
            Vec3 rgb=violet?Vec3{.76f,.22f,1.f}:Vec3{.17f,.63f,1.f};
            if(addCone(v,centre,dir,40.f,.12f,rgb,.78f,violet?-4.f:-3.f))++v.towerCount;
        };
        fan(-15.6f,0,-8.25f,-.8f,0,-.6f,false);
        fan(-15.6f,0,9.59f,-.8f,0,.6f,true);
        fan(1.33f,-9.6f,-4.96f,0,-.8f,-.6f,true);
        fan(6.6f,-9.6f,8.5f,0,-.8f,.6f,false);
        fan(15.7f,-2.1f,7.2f,.8f,0,.6f,false);
        return v.towerCount?"OK":"OFF";
    }
    if(type==LampType::Display){
        // Two broad lobes immediately in front of the curved 70 x 30 panel.
        // RGB is the relative mean square channel energy of each half of
        // NulfStart. The camera, frame, stand and dark skin never emit.
        if(pitch||roll||v.panelCount)return "OFF";
        const float angle=(yaw&65535)*unit,c=cosf(angle),s=sinf(angle);
        for(int side:{-1,1}){
            const auto rgb=side<0?Vec3{.70f,.37f,1.f}:Vec3{1.f,.26f,.79f};
            Vec3 centre{a.x-7.f*c-side*17.f*s,a.y-7.f*s+side*17.f*c,a.z+5.42f};
            Vec3 forward{-.78f*c+side*.16f*s,-.78f*s-side*.16f*c,-.605f};
            if(addCone(v,centre,forward,86.f,.12f,rgb,.54f,side<0?-1.f:-2.f))++v.panelCount;
        }
        return v.panelCount?"OK":"OFF";
    }
    // Match the stock 40 degree projector and its downward aim. The
    // individual bulbs rotate with the hull, independently of the turret.
    constexpr float range=1500.f,cut=.939693f;
    const float h=((pitch&65535)-1000)*unit,r=(yaw&65535)*unit;
    const Vec3 d{cosf(h)*cosf(r),cosf(h)*sinf(r),sinf(h)};
    a.x+=16*d.x;a.y+=16*d.y;a.z+=16*d.z;
    return addCone(v,a,d,range,cut,{1.f,.96f,.86f},3.4f,cut)?"OK":"OFF";
}

static std::string moverCommand(View& v,const wchar_t* text){
    if(!v.collecting||v.inventory||v.lightPose||v.vehiclePose||v.movers.empty())return "OFF";
    wchar_t name[64];
    Vec3 p;
    int pitch,yaw,roll;
    if(std::swscanf(text,L"%63ls %f,%f,%f %d,%d,%d",name,&p.x,&p.y,&p.z,&pitch,&yaw,&roll)!=7||
       !(std::abs(p.x)<1e7f&&std::abs(p.y)<1e7f&&std::abs(p.z)<1e7f))return "OFF";
    for(auto& m:v.movers){
        if(_wcsicmp(name,m.name.c_str()))continue;
        if(m.frame==v.rayFrame)return "OK";
        auto& world=v.world;
        if(world.transient.size()+v.residentVertices+m.local.size()>2100000u)return "OFF";
        m.frame=v.rayFrame;
        auto& pose=m.pose;
        if(pose.rays.empty()||m.origin.x!=p.x||m.origin.y!=p.y||m.origin.z!=p.z||
           m.pitch!=pitch||m.yaw!=yaw||m.roll!=roll){
            // Same UE2 basis as meshes::append. Always start with the
            // baked local vertices to avoid drift across successive moves.
            constexpr float unit=6.28318530718f/65536.f;
            const float a=(pitch&65535)*unit,b=(yaw&65535)*unit,c=(roll&65535)*unit;
            const float sp=std::sin(a),cp=std::cos(a),sy=std::sin(b),cy=std::cos(b),
                        sr=std::sin(c),cr=std::cos(c);
            pose.rays=m.local;
            for(auto& q:pose.rays){
                const float x=q.x,y=q.y,z=q.z;
                q.x=p.x+cp*cy*x+(sr*sp*cy-cr*sy)*y+(-cr*sp*cy-sr*sy)*z;
                q.y=p.y+cp*sy*x+(sr*sp*sy+cr*cy)*y+(cy*sr-cr*sp*sy)*z;
                q.z=p.z+sp*x-sr*cp*y+cr*cp*z;
            }
            pose.stampRays(++v.nextRayStamp);
            m.origin=p;m.pitch=pitch;m.yaw=yaw;m.roll=roll;
        }
        if(!v.reuseResident(pose)){
            world.transient.insert(world.transient.end(),pose.rays.begin(),pose.rays.end());
            world.liveUV.insert(world.liveUV.end(),pose.uv.begin(),pose.uv.end());
        }
        if(v.timing&&!v.loggedMover){
            diagnostic("Posed mover %ls at %.2f %.2f %.2f: %zu triangles, %zu level movers",
                       m.name.c_str(),p.x,p.y,p.z,pose.rays.size()/3,v.movers.size());
            v.loggedMover=true;
        }
        return "OK";
    }
    return "OFF";
}

// Transient lights live only for frames in which the source actor exists.
// Include beam endpoints and subsample long beams within the per-frame cap.
static std::string combatPulse(View& v,const wchar_t* args){
    unsigned kind;
    Vec3 a{},b{};
    float fade;
    if(!v.active||!v.foundView||!v.traceWorld||
       std::swscanf(args,L"%u %f,%f,%f %f,%f,%f %f",&kind,&a.x,&a.y,&a.z,&b.x,&b.y,&b.z,&fade)!=8||
       kind<1||kind>5||!(fade>0&&fade<=1))return "OFF";
    for(float x:{a.x,a.y,a.z,b.x,b.y,b.z})if(!(std::abs(x)<1.e6f))return "OFF";
    const float radii[]={0,210,310,400,870,2550},powers[]={0,.84f,1.45f,1.6f,3.8f,6.8f};
    const float dx=b.x-a.x,dy=b.y-a.y,dz=b.z-a.z;
    const int steps=kind==1?std::clamp(int(ceilf(sqrtf(dx*dx+dy*dy+dz*dz)/170.f)),1,12):0;
    auto& lights=v.world.frameLights;
    for(int k=0;k<=steps&&lights.size()<64;++k){
        const float u=steps?float(k)/steps:0.f;
        const Vec3 p{a.x+u*dx,a.y+u*dy,a.z+u*dz};
        const float radius=radii[kind];
        if(std::any_of(lights.begin(),lights.end(),[&](const utvk::RayLight& l){
            if(l.radius!=radius||l.cone[3]!=-4.f)return false;
            const auto* c=l.position;
            return fabsf(c[0]-p.x)+fabsf(c[1]-p.y)+fabsf(c[2]-p.z)<12.f;
        }))continue;
        const bool nuke=kind==5;
        lights.push_back({{p.x,p.y,p.z},radius,{nuke?1.f:.50f,nuke?.52f:.18f,nuke?.15f:1.f},
                          powers[kind]*fade,{0,0,0,-4.f}});
        if(v.timing&&k==0)diagnostic("Pulse kind=%u frame=%u radius=%.0f fade=%.2f",kind,v.submitted,radius,fade);
    }
    return "OK";
}

unsigned FramegenRate(const UrGLBackend& b){
    return view(b).outputRate.fps;
}
std::string ExecVulkan(UrGLBackend& b,const wchar_t* text){
    auto it=registry().find(&b);
    if(!text||it==registry().end()||!it->second.renderer)return {};
    try{
        auto& v=it->second;
        if(!wcsncmp(text,L"VULKANMENU PLAYER ",18)){
            v.playerPaths.clear();
            if(!v.collecting||(text[18]!=L'0'&&text[18]!=L'1')||text[19]!=L' '||wcslen(text+20)>960)return "OFF";
            v.localPawn=text[18]==L'1';
            v.playerPaths=text+20;
            v.poseActor=0;
            if(auto id=v.playerPaths.rfind(L" @");id!=std::wstring::npos&&id+2<v.playerPaths.size()){
                v.poseActor=14695981039346656037ull;
                for(auto i=id+2;i<v.playerPaths.size();++i)
                    v.poseActor=(v.poseActor^v.playerPaths[i])*1099511628211ull;
                v.playerPaths.resize(id);
            }
            return "OK";
        }
        if(!wcscmp(text,L"VULKANMENU ENDPLAYER")){
            v.playerPaths.clear();
            return "OK";
        }
        if(!wcsncmp(text,L"VULKANMENU SKY",14)&&(text[14]==0||text[14]==' ')){
            auto& m=v.world.surfaces;
            if(!v.collecting||!m.skySource)return "OFF";
            if(!text[14]){
                const auto revision=m.skyRevision;
                bool ready=m.skySource->start(m);
                if(v.timing&&revision!=m.skyRevision&&(m.skyRevision<=3||m.skyRevision%60==0)){
                    uint32_t sample=2166136261u;
                    for(auto pixel:m.sky)sample=(sample^pixel)*16777619u;
                    diagnostic("Sky update %llu frame %u pixels %zu hash %08x",m.skyRevision,v.submitted,m.sky.size(),sample);
                }
                return ready?"SYNC":"OFF";
            }
            wchar_t name[64];
            float x,y,z;
            int pitch,yaw,roll;
            if(std::swscanf(text+15,L"%63ls %f,%f,%f %d,%d,%d",name,&x,&y,&z,&pitch,&yaw,&roll)!=7||
               !(std::abs(x)<1.e7f&&std::abs(y)<1.e7f&&std::abs(z)<1.e7f))return "OFF";
            m.skySource->pose(name,x,y,z,pitch,yaw,roll);
            return "OK";
        }
        if(!wcsncmp(text,L"VULKANMENU MOVER ",17))return moverCommand(v,text+17);
        if(!wcsncmp(text,L"VULKANMENU HEADLAMP ",20))return lampCommand(v,text+20,LampType::Headlamp);
        if(!wcsncmp(text,L"VULKANMENU SCREEN ",18))return lampCommand(v,text+18,LampType::Display);
        if(!wcsncmp(text,L"VULKANMENU TOWER ",17))return lampCommand(v,text+17,LampType::Tower);
        if(!wcsncmp(text,L"VULKANMENU PULSE ",17))return combatPulse(v,text+17);
        if(!wcsncmp(text,L"VULKANMENU LIGHTS ",18))return lightCommand(v,text+18,false,false);
        if(!wcsncmp(text,L"VULKANMENU LIGHTFX ",19))return lightCommand(v,text+19,false,true);
        if(!wcsncmp(text,L"VULKANMENU BIOPOS ",18))return lightCommand(v,text+18,true,false);
        if(v.collecting&&v.vehiclePose&&!wcsncmp(text,L"VULKANMENU PARK ",16)){
            v.finishItem();
            unsigned index,reuse;
            if(std::swscanf(text+16,L"%u %u",&index,&reuse)!=2||index>=256)return "DRAW";
            if(v.itemRevision!=v.world.skinRevision){
                v.items.clear();v.itemVertices=0;
                v.itemRevision=v.world.skinRevision;
            }
            const auto slot=index+View::fleetStart;
            if(reuse&&v.replayItem(slot,0)){
                ++v.fleetHits;
                return "OK";
            }
            if(v.items.size()<=slot)v.items.resize(slot+1);
            auto& item=v.items[slot];
            v.itemVertices-=item.count();
            item=View::Item{};
            v.bodyStart=v.world.transient.size();v.effectStart=v.world.effects.size();
            v.recording=slot;
            return "DRAW";
        }
        if(v.collecting&&v.inventory&&(!wcsncmp(text,L"VULKANMENU ITEMS ",17)||
            !wcsncmp(text,L"VULKANMENU RECORD ",18)))return v.itemCommand(text);
        std::u16string request;
        while(*text && request.size()<64)request.push_back(char16_t(*text++));
        if(request==u"VULKANMENU ENDPOSE"){
            if(v.collecting&&v.world.surfaces.skySource)v.world.surfaces.skySource->commit();
            v.playerPaths.clear();
            v.finishItem();
            if(v.timing&&v.inventory)
                v.itemMs+=std::chrono::duration<double,std::milli>(View::Clock::now()-v.poseStart).count();
            v.collecting=v.inventory=v.lightPose=v.vehiclePose=false;
            return "OK";
        }
        if(request==u"VULKANMENU VEHICLES"&&v.collecting&&!v.inventory&&!v.lightPose){
            v.finishItem();
            v.vehiclePose=true;
            return "OK";
        }
        if((request==u"VULKANMENU PICKUPS"||request==u"VULKANMENU PICKUPS LIGHTS")&&v.collecting){
            v.vehiclePose=false;
            v.finishItem();
            if(v.timing&&!v.inventory){
                const auto now=View::Clock::now();
                v.poseMs+=std::chrono::duration<double,std::milli>(now-v.poseStart).count();
                v.poseStart=now;
            }
            if(v.itemRevision!=v.world.skinRevision){
                v.items.clear();
                v.itemVertices=0;
                v.itemRevision=v.world.skinRevision;
            }
            v.inventory=true;
            return "OK";
        }
        if(request==u"VULKANMENU POSE"){
            v.playerPaths.clear();
            v.inventory=v.lightPose=v.vehiclePose=false;
            if(v.timing)v.poseStart=View::Clock::now();
            // Prime off-screen meshes and skin uploads on the first world frame.
            // PICKUPS acknowledges the revision even on levels without pickups.
            const bool coldItems=v.loadedLevel&&v.itemRevision!=v.world.skinRevision;
            v.collecting=v.active&&v.foundView&&v.reflections&&v.traceWorld&&
                         (coldItems||v.reflectiveDraw||!v.world.surfaces.mirrors.empty());
            return v.collecting?"POSE":"OFF";
        }
        auto answer=it->second.renderer->control(request);
        if(answer=="VKM1 OK"||answer=="VKM2 OK"||answer=="VKM3 OK"){
            std::ofstream settings(utvk::profileFile("VulkanDrv.ini"));
            for(char16_t c:request)settings.put(char(c));
            settings.put('\n');
            if(!settings.flush()){
                diagnostic("Could not save VulkanDrv.ini");
                return answer.substr(0,4)+" ERROR";
            }
        }
        if(!answer.empty())diagnostic("Exec: %s",answer.c_str());
        return answer;
    }catch(const std::exception& e){diagnostic("Settings: %s",e.what());return "VKM1 ERROR";}
}
bool UrGLBackend::Init(GetProcFn){ready_=true;hasS3tc_=true;return true;}
void UrGLBackend::Shutdown(){StopVulkan(*this);ready_=false;}
void UrGLBackend::FlushDiagnostics(){}
void UrGLBackend::TraceNote(const char*) const {}
void UrGLBackend::SetColorCorrection(float,float,float){}
void UrGLBackend::Resize(int w,int h){width_=w;height_=h;}
void UrGLBackend::BeginFrame(int w,int h){
    auto& v=view(*this);
    v.timing=getenv("UTVK_PROFILE")!=nullptr;
    // On Windows getenv scans the process environment. Query the flags
    // once per frame, outside the thousands of draws and material checks.
    v.tracing=getenv("UTVK_TRACE")!=nullptr;
    v.decoded={};
    v.modelStats={};
    if(v.timing)v.started=View::Clock::now();
    v.memory.reused=v.memory.reusedRays=0;
    v.memory.retainedVerts=v.memory.retainedIndices=0;
    v.history.begin();
    v.skyViews.begin();
    // Revisit a skipped level when GI or AO is enabled without changing map.
    const auto stats=v.renderer?v.renderer->stats():utvk::Stats{};
    // Use the geometric mean of raster and display density. Bound the
    // extra error at 25% of the original pixel budget even in Performance
    // mode. Native rendering, DLAA and unknown extents retain full density.
    v.lodScale=1.f;
    if(stats.render.width&&stats.render.height&&stats.output.width&&stats.output.height){
        const auto scale=std::max(float(stats.render.width)/stats.output.width,
                                  float(stats.render.height)/stats.output.height);
        v.lodScale=std::clamp(std::sqrt(scale),.8f,1.f);
    }
    if(stats.generation||v.outputRate.generation)
        v.outputRate.sample(stats,View::Clock::now());
    v.animation.begin(stats.dlssFrames||stats.generation);
    v.beginResident();
    if(v.reflections!=stats.reflections)v.truncateResident();
    // Load the static reflection atlas on the first enabled frame, even
    // when the untextured level BLAS already exists for GI or AO.
    if(stats.reflections&&!v.reflections&&v.world.surfaces.coords.empty())v.loadedLevel=nullptr;
    if(v.relightPoses!=stats.rtgi)v.itemRevision=~0ull;
    v.relightPoses=stats.rtgi;
    v.reflections=stats.reflections;
    if(stats.rayQueries&&!v.traceWorld&&v.world.level.empty())v.loadedLevel=nullptr;
    v.traceWorld=stats.rayQueries||v.reflections;
    v.world.frameLights.clear();
    v.lampCount=v.lampSlots=v.panelCount=v.towerCount=0;
    v.stageMask=v.stageCount=0;
    v.jetCount=~0u;
    v.doorPending=false;
    v.water=nullptr;
    v.weapon={};
    v.mirrorMotion=v.reflections&&(stats.dlssFrames||stats.generation)&&!v.world.surfaces.mirrors.empty();
    v.world.health={};
    v.world.fireflies={};
    v.needCamera=v.traceWorld||stats.generation;
    v.world.transient.clear();
    v.world.liveUV.clear();
    v.world.poses.clear();
    v.world.effects.clear();
    v.world.effectUV.clear();
    v.reflectiveDraw=false;
    v.recording=~0u;
    v.collecting=v.inventory=v.lightPose=v.vehiclePose=false;
    v.playerPaths.clear();
    for(auto& parts:v.visibleParts)parts.clear();
    if(v.parked.size()>v.vehicleSections)v.parked.resize(v.vehicleSections);
    v.vehicleSections=v.vehicleVertices=v.vehicleDuplicates=v.vehicleReused=0;
    v.fleetHits=0;
    v.pendingColor=false;
    v.world.worldToClip={};
    v.world.view={};
    v.world.projection={};
    v.layerVerts.clear();
    v.active=true;v.verts.clear();v.draws.clear();v.indices.clear();v.pendingDepth=v.pendingStencil=false;v.foundView=false;v.foreground=false;
    ++frameCounter_;state_=RenderState{};stack_.clear();overflow_=0;
    uiPhase_=hasPerspectiveDraw_=false;
    state_.mainViewport=state_.viewport={0,0,w,h};
}
void UrGLBackend::SetViewport(int x,int y,int w,int h){state_.viewport={x,y,w,h};}
void UrGLBackend::Clear(bool color,float r,float g,float b,float a,bool z,float depth,bool stencil,uint32_t value){
    auto& v=view(*this);
    if(v.collecting)return;
    if(state_.offscreenTarget){
        if(!v.active||!(color||z||stencil))return;
        // ShadowBitmapMaterial clears to the projector's neutral color
        // before rendering the silhouette, then samples it in a blur pass.
        // Retain clears even on a frame when the caster is culled.
        utvk::Draw clear{};
        clear.target=state_.renderTargetCacheId;
        clear.clearColor=color;
        if(color){
            auto channel=[](float f){return uint32_t(std::clamp(f,0.f,1.f)*255.f+.5f);};
            clear.clearRGBA=channel(r)|(channel(g)<<8)|(channel(b)<<16)|(channel(a)<<24);
        }
        clear.clearStencil=stencil;clear.stencilClear=value;
        clear.clearDepth=z;clear.depth=depth;
        if(v.tracing){
            static unsigned logged=0;
            if(logged++<12)diagnostic("Target clear frame=%u id=%llu color=%d rgba=%08x depth=%d",
                v.submitted,clear.target,color,clear.clearRGBA,z);
        }
        v.draws.push_back(clear);
        return;
    }
    if(color){
        // Keep the zone's background colour for gaps between sky meshes.
        // Attach it to the next main draw, preserving shadow target order.
        auto channel=[](float f){return uint32_t(std::clamp(f,0.f,1.f)*255.f+.5f);};
        v.clearRGBA=channel(r)|(channel(g)<<8)|(channel(b)<<16)|(channel(a)<<24);
        v.pendingColor=true;
    }
    if(stencil){v.pendingStencil=true;v.stencilClear=value;}
    if(z){v.pendingDepth=true;v.depth=depth;}
}
void UrGLBackend::EndFrame(){
    auto& v=view(*this);
    if(!v.active||!v.renderer)return;
    const auto finishStart=v.timing?View::Clock::now():View::Clock::time_point{};
    v.active=false;
    v.truncateResident(); // Drop draws no longer visible, even the last one.
    // Append after collecting the other frame effects. Their slot indices
    // and budgets remain independent of the order the vehicles were seen.
    if(v.traceWorld&&v.lampCount)
        v.world.frameLights.insert(v.world.frameLights.end(),v.lamps,v.lamps+v.lampCount);
    if(v.timing&&v.lastStageCount!=v.stageCount){
        diagnostic("Stage lights frame=%u count=%u rtgi=%u",v.submitted,v.stageCount,unsigned(v.relightPoses));
        v.lastStageCount=v.stageCount;
    }
    const auto headlights=v.lampCount-v.panelCount-v.towerCount-v.stageCount;
    if(v.timing&&v.lastLampCount!=headlights){
        diagnostic("Headlamps frame=%u count=%u rtgi=%u",v.submitted,headlights,unsigned(v.relightPoses));
        v.lastLampCount=headlights;
    }
    if(v.timing&&v.lastPanelCount!=v.panelCount){
        diagnostic("Display lights frame=%u count=%u rtgi=%u",v.submitted,v.panelCount,unsigned(v.relightPoses));
        v.lastPanelCount=v.panelCount;
    }
    if(v.timing&&v.lastTowerCount!=v.towerCount){
        diagnostic("RGB tower lights frame=%u count=%u rtgi=%u",v.submitted,v.towerCount,unsigned(v.relightPoses));
        v.lastTowerCount=v.towerCount;
    }
    if((v.timing||v.tracing)&&(v.vehicleVertices||v.vehicleDuplicates)&&v.submitted%60==0)
        diagnostic("Vehicle frame=%u triangles=%zu shared=%zu resident=%zu parked=%u",v.submitted,
                   v.vehicleVertices/3,v.vehicleDuplicates/3,v.vehicleReused/3,v.fleetHits);
    const auto vertexCount=v.verts.size()+v.memory.retainedVerts;
    if(v.submitted<6||v.submitted%120==0)diagnostic("Frame %u: %zu vertices %zu draws %zu textures %zu indices",v.submitted,vertexCount,v.draws.size(),v.memory.texture.size(),v.indices.size()+v.memory.retainedIndices);
    if(v.draws.empty()||!vertexCount){v.animation.begin(false);return;}
    try{
        const auto paired=v.animation.resolve(v.verts,v.draws);
        const auto submittedDraws=v.draws.size();
        const auto culled=groupDraws(v.draws,v.indices);
        v.skyViews.publish(v.world.surfaces);
        if(v.submitted%60==0&&v.tracing)
            diagnostic("Vertex motion frame=%u paired=%zu",v.submitted,paired);
        auto split=v.timing?View::Clock::now():View::Clock::time_point{};
        if(v.timing)v.cpu.finish+=split-finishStart;
        v.renderer->frame(v.verts.data(),uint32_t(v.verts.size()),v.draws.data(),uint32_t(v.draws.size()),v.history.cameraCut(),
                          v.indices.data(),uint32_t(v.indices.size()),
                          (v.needCamera||v.world.pickupLights())?&v.world:nullptr,&v.layerVerts);
        v.history.commit();
        v.animation.commit();
        ++v.submitted;
        v.memory.retireUnused(v.submitted);
        if(v.timing){
            if(v.world.residentRevision!=v.previousResidentRevision)++v.residentChanged;
            else if(!v.world.resident.empty())++v.residentReused;
            v.previousResidentRevision=v.world.residentRevision;
            if(v.submitted<=3)
                diagnostic("Startup frame %u after %.2f ms, collect %.2f ms, renderer %.2f ms",v.submitted,
                    std::chrono::duration<double,std::milli>(View::Clock::now()-v.opening).count(),
                    std::chrono::duration<double,std::milli>(split-v.started).count(),
                    std::chrono::duration<double,std::milli>(View::Clock::now()-split).count());
            const auto collect=std::chrono::duration<double,std::milli>(split-v.started).count();
            const auto render=std::chrono::duration<double,std::milli>(View::Clock::now()-split).count();
            if(v.submitted>3&&collect+render>=30.)
                diagnostic("Slow frame %u collect %.2f ms renderer %.2f ms textures %.2f ms (%zu KiB, %zu KiB compressed)",
                           v.submitted,collect,render,v.bitmapMs,v.bitmapBytes/1024,v.bcBytes/1024);
            v.bitmapMs=0;v.bitmapBytes=v.bcBytes=0;
            v.collectMs+=collect;
            v.renderMs+=render;
            if(v.submitted%24==0){
                if(culled)diagnostic("Raster culling %u: %zu offscreen instances",v.submitted,culled);
                diagnostic("Profile %u (24 frames): collect %.2f renderer %.2f ms; %zu vertices %zu draws (from %zu) %zu live triangles %zu effects %zu cached vertices",
                    v.submitted,v.collectMs/24,v.renderMs/24,vertexCount,v.draws.size(),submittedDraws,
                    (v.world.transient.size()+v.world.resident.size())/3,v.world.effects.size()/3,v.memory.reused);
                diagnostic("Resident %zu triangles, revision %llu, %u frames reused, %u changed (24 frames)",
                    v.world.resident.size()/3,v.world.residentRevision,v.residentReused,v.residentChanged);
                v.residentReused=v.residentChanged=0;
                diagnostic("Retained raster %zu vertices, %zu indices",v.memory.retainedVerts,v.memory.retainedIndices);
                diagnostic("Cache %zu batches, %zu MiB, %zu live triangles reused",
                           v.memory.batches.size(),v.memory.batchBytes>>20,v.memory.reusedRays/3);
                if(!v.world.surfaces.sections.empty())
                    diagnostic("Static overlap %zu triangles shared across %zu registered sections, LOD %u sections %u triangles saved (L1 %u L2 %u focal %.3f)",
                               v.sharedLevel/3,v.world.surfaces.sections.size(),v.distantSections,v.distantSaved,
                               v.usedLod[0],v.usedLod[1],v.sceneFocal);
                diagnostic("Decoded vertices: cover %zu terrain %zu dynamic lighting %zu",
                           v.decoded.cover,v.decoded.terrain,v.decoded.lit);
                diagnostic("Model inputs: %zu ready of %zu, %zu KiB, %zu hits (%zu vertices), %zu deferred, %zu added, %zu budget misses, %zu key misses, %zu KiB rotating copies avoided",
                           v.memory.modelCount,v.memory.models.size(),v.memory.modelBudget>>10,
                           v.modelStats.hits,v.modelStats.vertices,v.modelStats.deferred,
                           v.modelStats.added,v.modelStats.budgetMiss,v.modelStats.keyMiss,v.modelStats.skippedBytes>>10);
                diagnostic("Mirror capture %.3f ms animated, %.3f ms items, %zu cached triangles",
                           v.poseMs/24,v.itemMs/24,v.itemVertices/3);
                auto ms=[](View::Clock::duration d){return std::chrono::duration<double,std::milli>(d).count()/24.;};
                const auto& c=v.cpu;
                diagnostic("Bridge CPU exclusive (24 frames) ms: indexed %.3f cached %.3f decoded %.3f rays %.3f finish %.3f",
                           ms(c.indexed),ms(c.cached),ms(c.decoded),ms(c.rays),ms(c.finish));
                v.cpu={};
                v.collectMs=v.renderMs=v.poseMs=v.itemMs=0;
            }
        }
    }catch(const std::exception& e){v.animation.begin(false);diagnostic("Frame failed: %s",e.what());}
}
void UrGLBackend::ReadPixels(int w,int h,uint8_t* out,bool flipped){
    auto& v=view(*this);
    if(!out||w<1||h<1||w>8192||h>8192||!v.renderer)return;
    try{
        auto size=v.renderer->stats().output;
        std::vector<uint32_t> px(size_t(size.width)*size.height);
        v.renderer->readback(px.data(),unsigned(px.size()));
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            auto c=px[size_t((flipped?h-1-y:y)*size.height/h)*size.width+x*size.width/w];
            auto p=out+4*(size_t(y)*w+x);p[0]=uint8_t(c>>16);p[1]=uint8_t(c>>8);p[2]=uint8_t(c);p[3]=255;
        }
    }catch(const std::exception& e){diagnostic("Readback: %s",e.what());memset(out,0,size_t(w)*h*4);}
}
void UrGLBackend::BeginUiPhase(){uiPhase_=true;}
void UrGLBackend::PushState(){
    if(stack_.size()>=kMaxStateDepth){++overflow_;return;}
    auto& v=view(*this);
    v.waterStack[stack_.size()]=v.water;
    v.weaponStack[stack_.size()]=v.weapon;
    stack_.push_back(state_);
}
void UrGLBackend::PopState(){
    if(overflow_){--overflow_;return;}
    if(stack_.empty())return;
    state_=stack_.back();stack_.pop_back();
    auto& v=view(*this);
    v.water=v.waterStack[stack_.size()];
    v.weapon=v.weaponStack[stack_.size()];
}
void UrGLBackend::SetTransform(TransformType t,const Mat4& m){
    if(t==TransformType::LocalToWorld)state_.model=m;
    if(t==TransformType::WorldToCamera)state_.view=m;
    if(t==TransformType::CameraToScreen)state_.proj=m;
}
void UrGLBackend::SetGlobalColor(const Color4f& c){state_.globalColor=c.ToBGRA();}
void UrGLBackend::SetAmbientLight(const Color4f& c){state_.ambientLight=c;}
void UrGLBackend::SetLighting(bool dyn,bool st,bool x2,uint64_t id,bool only,bool bicubic){
    state_.useDynamicLighting=dyn;state_.useStaticLighting=st;state_.modulateLighting2X=x2;
    state_.lightmapCacheId=id;state_.lightingOnly=only;state_.allowBicubicLightmap=bicubic;
}
void UrGLBackend::SetLight(int n,const LightDesc& l){if(n>=0&&n<kMaxLights)state_.lights[n]=l;}
void UrGLBackend::SetFog(const FogDesc& f){state_.fog=f;}
void UrGLBackend::SetStencil(const StencilDesc& s){state_.stencil=s;}
void UrGLBackend::SetMaterial(const MaterialDesc& m){state_.material=m;view(*this).weapon={};}
void UrGLBackend::BindVertexStreams(const StreamLayout& l){state_.streams=l;}
void UrGLBackend::BindIndexBuffer(uint64_t id,GLuint handle,int stride,int base,int off,bool invalid){
    state_.indexBufferCacheId=id;state_.indexBufferHandle=handle;state_.indexSize=stride;
    state_.baseIndex=base;state_.indexBufferByteOffset=off;state_.indexBufferInvalid=invalid;
}
bool UrGLBackend::SetRenderTarget(uint64_t id,int w,int h){
    if(id&&!EnsureRenderTarget(id,w,h))return false;
    state_.offscreenTarget=id!=0;
    state_.renderTargetCacheId=id;
    state_.viewport=id?Rect{0,0,w,h}:state_.mainViewport;
    return true;
}
bool UrGLBackend::EnsureRenderTarget(uint64_t id,int w,int h){
    auto& v=view(*this);
    if(!v.renderer||!id||w<=0||h<=0||w>4096||h>4096)return false;
    auto& t=v.memory.texture[id];
    if(!t.handle){
        diagnostic("Render target %llu %dx%d",id,w,h);
        t.handle=v.memory.next++;
    }
    v.renderer->target(id,{unsigned(w),unsigned(h)});return true;
}
void UrGLBackend::ResolveRenderTarget(uint64_t){}
static GLuint uploadBlock(Memory& m,GLuint handle,const void* bytes,size_t len){
    if(!bytes||!len||len>128*1024*1024)return 0;
    if(!handle)handle=m.next++;
    if(handle>2)m.generations[handle]=++m.serial;
    auto ptr=static_cast<const uint8_t*>(bytes);m.data[handle].assign(ptr,ptr+len);
    return handle;
}
GLuint UrGLBackend::UploadVertexBuffer(uint64_t id,int rev,const void* data,size_t n){
    auto& m=view(*this).memory;auto& b=m.vertices[id];b.revision=rev;
    b.streamBytes=uint32_t(n);
    return b.handle=uploadBlock(m,b.handle,data,n);
}
GLuint UrGLBackend::UploadIndexBuffer(uint64_t id,int rev,const void* data,size_t n,int stride){
    auto& m=view(*this).memory;auto& b=m.indices[id];b.revision=rev;b.stride=stride;
    b.streamBytes=uint32_t(n);
    return b.handle=uploadBlock(m,b.handle,data,n);
}
GLuint UrGLBackend::UploadDynamicVertexBuffer(const void* data,size_t n,int* off){
    if(off)*off=0;return uploadBlock(view(*this).memory,1,data,n);
}
GLuint UrGLBackend::UploadDynamicIndexBuffer(const void* data,size_t n,int,int* off){
    if(off)*off=0;return uploadBlock(view(*this).memory,2,data,n);
}
static uint8_t* dynamicStream(UrGLBackend& b,GLuint handle,size_t bytes){
    if(!bytes||bytes>128u*1024*1024)return nullptr;
    auto& stream=view(b).memory.data[handle];
    stream.resize(bytes);
    return stream.data();
}
uint8_t* dynamicVertices(UrGLBackend& b,size_t bytes){
    return dynamicStream(b,1,bytes);
}
uint8_t* dynamicIndices(UrGLBackend& b,size_t bytes){
    return dynamicStream(b,2,bytes);
}
// Validate and return a static stream in one lookup. A stale handle
// must never create an empty data entry during a cache probe.
GLuint cachedStream(const UrGLBackend& b,uint64_t id,int rev,bool index,size_t n,int stride){
    const auto& m=view(b).memory;
    const auto& buffers=index?m.indices:m.vertices;
    const auto it=buffers.find(id);
    if(it==buffers.end()||it->second.revision!=rev||!it->second.handle||
       (stride&&it->second.stride!=stride))return 0;
    return it->second.streamBytes>=n?it->second.handle:0;
}
bool UrGLBackend::IsBufferCached(uint64_t id,int rev,bool index,size_t n)const{
    return cachedStream(*this,id,rev,index,n,0)!=0;
}
GLuint UrGLBackend::LookupBuffer(uint64_t id,bool index,int* stride)const{
    auto& m=view(*this).memory;auto& buffers=index?m.indices:m.vertices;
    auto it=buffers.find(id);if(it==buffers.end())return 0;
    if(stride)*stride=it->second.stride;return it->second.handle;
}
#include "Decode.inl"
// UE2 calls this format RGBA8 but supplies BGRA bytes. Convert and check
// opacity in one pass. Composite lightmaps already own their destination.
static bool packBGRA(const TextureUploadDesc& desc,std::vector<uint32_t>& pixels,int w,int h,bool& opaque){
    size_t sizes[kMaxTexMips],total=0;
    int levels=0;
    const auto* chain=desc.mips[0];
    for(;levels<desc.numMips&&levels<int(kMaxTexMips);){
        const auto& mip=chain[levels];
        const size_t count=size_t(w)*h;
        if(!texdecode::validMip(mip,w,h)||mip.size<count*4)break;
        sizes[levels++]=count;
        total+=count;
        if(w==1&&h==1)break;
        w=std::max(1,w/2);h=std::max(1,h/2);
    }
    if(!levels)return false;
    if(pixels.empty())pixels.resize(total);
    else if(levels!=1||pixels.size()!=total||pixels.data()!=chain->data)return false;
    auto* out=pixels.data();
    uint32_t alpha=~0u;
#if defined(_M_X64) || defined(__SSE2__)
    const auto mask=_mm_set1_epi32(0x00ff00ff);
    auto coverage=_mm_set1_epi32(-1);
#endif
    for(int level=0;level<levels;++level){
        const auto* source=static_cast<const uint8_t*>(chain[level].data);
        size_t i=0;
#if defined(_M_X64) || defined(__SSE2__)
        for(;i+4<=sizes[level];i+=4){
            __m128i c;
            memcpy(&c,source+i*4,16);
            coverage=_mm_and_si128(coverage,c);
            const auto rb=_mm_and_si128(c,mask);
            const auto swapped=_mm_or_si128(_mm_slli_epi32(rb,16),_mm_srli_epi32(rb,16));
            const auto rgba=_mm_or_si128(_mm_andnot_si128(mask,c),swapped);
            memcpy(out+i,&rgba,16);
        }
#endif
        for(;i<sizes[level];++i){
            uint32_t c;
            memcpy(&c,source+i*4,4);
            alpha&=c;
            out[i]=(c&0xff00ff00u)|((c>>16)&255u)|((c&255u)<<16);
        }
        out+=sizes[level];
    }
#if defined(_M_X64) || defined(__SSE2__)
    uint32_t lanes[4];
    memcpy(lanes,&coverage,16);
    for(auto c:lanes)alpha&=c;
#endif
    opaque=(alpha>>24)==255;
    return true;
}
// Contact decals use a single dark ink with a graded alpha mask and a
// transparent border. Inspect only the validated top mip, once at upload.
static bool contactMask(TexFormat format,const uint32_t* data,int w,int h){
    if(w<16||h<16||w>1024||h>1024)return false;
    uint32_t ink=~0u,grades=0;
    auto sample=[&](uint32_t p,int x,int y){
        const auto color=p&0xffffffu,alpha=p>>24;
        if(ink==~0u)ink=color;
        if(color!=ink||(color&0xe0e0e0u)||alpha>=192)return false;
        if(alpha){
            if(!x||!y||x==w-1||y==h-1)return false;
            grades|=1u<<(alpha/8);
        }
        return true;
    };
    if(format==TexFormat::RGBA8){
        for(int y=0;y<h;++y)for(int x=0;x<w;++x)
            if(!sample(*data++,x,y))return false;
    }else if(format==TexFormat::DXT3||format==TexFormat::DXT5){
        // Keep native BC storage. Reject most textures in the first block
        // and ignore padding outside the last row/column.
        for(int y=0;y<h;y+=4)for(int x=0;x<w;x+=4,data+=4){
            uint32_t block[16];
            const int cols=std::min(w-x,4),rows=std::min(h-y,4);
            texdecode::decodeBlock(format,reinterpret_cast<const uint8_t*>(data),block,4,cols,rows);
            for(int j=0;j<rows;++j)for(int i=0;i<cols;++i)
                if(!sample(block[4*j+i],x+i,y+j))return false;
        }
    }else return false;
    // At least three distinct coverage bands. Binary cutouts and uniform
    // translucent sheets must keep the original depth state.
    grades&=grades-1;
    return (grades&(grades-1))!=0;
}
// A terrain seam can be packed in a square atlas, in several strips or
// rotated. Look for graded *diffuse* coverage, not an aspect ratio.
// Only sample the validated top mip, once at upload. For BC2/3 decode
// individual 4x4 blocks, never expand the full texture for this check.
static bool gradedDiffuse(TexFormat format,const uint32_t* data,int w,int h){
    if(w<16||h<16||(format!=TexFormat::RGBA8&&format!=TexFormat::DXT3&&format!=TexFormat::DXT5))return false;
    unsigned coverage=0,ink=~0u;
    for(int j=0;j<16;++j)for(int i=0;i<16;++i){
        const int x=(2*i+1)*w/32,y=(2*j+1)*h/32;
        uint32_t pixel;
        if(format==TexFormat::RGBA8)pixel=data[y*w+x];
        else{
            const auto* block=data+4*((y/4)*((w+3)/4)+x/4);
            uint32_t pixels[16];
            texdecode::decodeBlock(format,reinterpret_cast<const uint8_t*>(block),pixels,4,4,4);
            pixel=pixels[(y%4)*4+x%4];
        }
        const auto alpha=pixel>>24;
        coverage|=alpha==0?1u:alpha==255?2u:alpha>=32&&alpha<224?4u:0u;
        if(alpha>=32){
            if(ink==~0u)ink=pixel&0xffffffu;
            else if(ink!=(pixel&0xffffffu))coverage|=8u;
        }
        if(coverage==15)return true;
    }
    return false;
}
GLuint uploadTexture(UrGLBackend& backend,const TextureUploadDesc& desc,std::vector<uint32_t> pixels){
    if(!desc.cacheId)return 0;
    auto& v=view(backend);
    auto startTime=v.timing?View::Clock::now():View::Clock::time_point{};
    const auto& base=desc.mips[0][0];
    int w=base.width?base.width:desc.width,h=base.height?base.height:desc.height;
    if(w<=0||h<=0||w>8192||h>8192)return 0;
    const utvk::Extent extent{unsigned(w),unsigned(h)};
    using F=utvk::BlockFormat;
    const auto fmt=desc.format==TexFormat::DXT1?F::BC1:desc.format==TexFormat::DXT3?F::BC2:
                   desc.format==TexFormat::DXT5?F::BC3:F::RGBA;
    std::vector<uint32_t> blocks;
    unsigned levels=0;
    bool opaque=false;
    const bool bc=fmt!=F::RGBA&&v.renderer->supportsBC()&&texdecode::packBC(desc,blocks,opaque,levels);
    // Precaching may precede the saved RT profile. Retain the small
    // reflection copy now so a camera turn never requests the full chain
    // a second time just to obtain a low-resolution mip.
    const bool retain=v.reflections||v.renderer->stats().supportsQueries;
    const unsigned edge=v.cachedTexels<(1u<<20)?256:
                        v.cachedTexels<(4u<<20)?128:v.cachedTexels<(7u<<20)?64:32;
    if(bc){
        // Keep the entire mip chain compressed for the GPU. Only the
        // reflection atlas needs a small RGBA copy and the tail colour.
        if(retain){
            unsigned first=0;
            while((w>int(edge)||h>int(edge))&&first+1<levels){
                ++first;w=std::max(1,w/2);h=std::max(1,h/2);
            }
            for(unsigned i=first;i<levels;++i)
                if(!texdecode::appendMip(desc.format,desc.mips[0][i],std::max(1,w>>(i-first)),
                                         std::max(1,h>>(i-first)),pixels))return 0;
        }
    }else if(desc.format==TexFormat::RGBA8){
        if(!packBGRA(desc,pixels,w,h,opaque))return 0;
    }else{
        if(!decodeRGBA(desc,pixels,w,h,true))return 0;
        opaque=std::all_of(pixels.begin(),pixels.end(),[](uint32_t p){return (p>>24)==255;});
    }
    auto& block=v.memory.texture[desc.cacheId];if(!block.handle)block.handle=v.memory.next++;
    block.cube=false;
    block.glass=Block::None;
    block.crt=block.fern=block.bakedFloor=block.hyperblast=block.iceMask=false;
    block.hud=false;
    block.emission={};
    block.finish={};block.classified=false;
    block.opaque=opaque;
    block.revision=desc.revision;
    block.contactMask=!opaque&&!desc.isCubemap&&contactMask(bc?desc.format:TexFormat::RGBA8,
        (bc?blocks:pixels).data(),int(extent.width),int(extent.height));
    // The outdoor atlases and PDWohnung.Wohnschatten use different
    // constant inks. Both duplicate the RT contact shadow. Match only
    // an entire translucent atlas, allowing for BGRA and RGBA uploads.
    block.bakedShadow=!bc&&w>=32&&h>=32&&!block.opaque&&std::all_of(pixels.begin(),pixels.begin()+w*h,
        [ink=pixels[0]&0xffffffu](uint32_t p){
            return (p&0xffffffu)==ink&&(ink==0x060403u||ink==0x030406u||ink==0x050709u||ink==0x090705u);
        });
    block.roadOverlay=false;
    block.groundFade=!block.opaque&&!block.bakedShadow&&!block.contactMask&&!desc.isCubemap&&
        gradedDiffuse(bc?desc.format:TexFormat::RGBA8,(bc?blocks:pixels).data(),int(extent.width),int(extent.height));
    // Keep a bounded diffuse copy for live world-space reflections.
    // Atlas space is consumed lazily, never by a menu or lightmap upload.
    if(retain){
        // Keep a material colour even if a late skin won't fit in either
        // atlas. Without it, a white vertex tint becomes a white polygon.
        // Take at most 64 samples from the smallest complete source mip.
        unsigned tailW=w,tailH=h;
        size_t tail=0;
        while(tail+size_t(tailW)*tailH<pixels.size()){
            tail+=size_t(tailW)*tailH;
            tailW=std::max(1u,tailW/2);tailH=std::max(1u,tailH/2);
        }
        const auto texels=pixels.size()-tail;
        unsigned channels[3]{},samples=0;
        for(size_t i=0;i<texels;i+=(texels+63)/64){
            const auto c=pixels[tail+i];
            for(unsigned k=0;k<3;++k)channels[k]+=(c>>(k*8))&255u;
            ++samples;
        }
        block.tint=(channels[0]/samples)|((channels[1]/samples)<<8)|((channels[2]/samples)<<16);
        auto& skin=v.skins[desc.cacheId];
        v.cachedTexels-=skin.pixels.size();
        skin={};
        // Map precaching can load hundreds of materials before the first
        // player or explosion. Leave space for late arrivals. Prefer
        // authored filtered mips to decimation and keep the aspect ratio.
        unsigned mw=w,mh=h;
        size_t start=0;
        while((mw>edge||mh>edge)&&start+size_t(mw)*mh<pixels.size()){
            start+=size_t(mw)*mh;
            mw=std::max(1u,mw/2);mh=std::max(1u,mh/2);
        }
        unsigned sw=mw,sh=mh;
        while(sw>edge||sh>edge){sw=std::max(1u,sw/2);sh=std::max(1u,sh/2);}
        if(v.cachedTexels+sw*sh<=8388608){
            skin.shape=sw|(sh<<16);
            if(mw==sw&&mh==sh)skin.pixels.assign(pixels.data()+start,pixels.data()+start+sw*sh);
            else{
                skin.pixels.resize(sw*sh);
                for(unsigned y=0;y<sh;++y)for(unsigned x=0;x<sw;++x)
                    skin.pixels[y*sw+x]=pixels[start+((2*y+1)*mh/(2*sh))*mw+(2*x+1)*mw/(2*sw)];
            }
            v.cachedTexels+=skin.pixels.size();
        }
    }
    if(v.timing){
        v.bitmapBytes+=(bc?blocks:pixels).size()*sizeof(uint32_t);
        v.bcBytes+=blocks.size()*sizeof(uint32_t);
        v.bitmapMs+=std::chrono::duration<double,std::milli>(View::Clock::now()-startTime).count();
    }
    v.renderer->texture(desc.cacheId,extent,std::move(bc?blocks:pixels),
                        desc.uClamp==TexClamp::Clamp,desc.vClamp==TexClamp::Clamp,bc?fmt:F::RGBA);
    return block.handle;
}
GLuint UrGLBackend::UploadTexture2D(const TextureUploadDesc& desc){
    return uploadTexture(*this,desc,{});
}
// UE2 stock TexEnvMap materials use a six-face texture. Lay the faces
// out in two rows for the common 2D sampler. Ray mirrors stay independent.
GLuint UrGLBackend::UploadCubemap(const TextureUploadDesc& desc){
    if(!desc.cacheId||!desc.isCubemap)return 0;
    std::vector<uint32_t> atlas,face;
    auto flat=desc;
    flat.isCubemap=false;
    int size=0;
    for(unsigned i=0;i<6;++i){
        flat.mips[0][0]=desc.mips[i][0];
        int w,h;
        if(!decodeRGBA(flat,face,w,h)||w!=h||w>2048||(i&&w!=size))return 0;
        size=w;
        if(!i)atlas.resize(size_t(size)*size*6);
        for(int y=0;y<size;++y)
            std::copy_n(face.data()+y*size,size,atlas.data()+((i/3*size+y)*3+i%3)*size);
    }
    auto& v=view(*this);
    auto& block=v.memory.texture[desc.cacheId];
    if(!block.handle)block.handle=v.memory.next++;
    block.revision=desc.revision;
    block.cube=true;
    block.finish={};block.classified=false;
    block.crt=block.fern=block.bakedFloor=block.hyperblast=block.iceMask=false;
    block.hud=false;
    // Some emissive pickup materials encode the glow colour entirely in
    // the environment texture. Keep only its average radiance as a tint,
    // with no directional detail from the authored cube.
    uint64_t rgb[3]{};
    for(auto c:atlas)for(int k=0;k<3;++k)rgb[k]+=(c>>(k*8))&255u;
    block.tint=0;
    for(int k=0;k<3;++k)block.tint|=uint32_t(rgb[k]/atlas.size())<<(8*k);
    if(getenv("UTVK_TRACE"))diagnostic("Environment %llu tint %06x",desc.cacheId,block.tint);
    v.renderer->texture(desc.cacheId,{unsigned(size)*3,unsigned(size)*2},std::move(atlas),true,true);
    return block.handle;
}
GLuint UrGLBackend::LookupTexture(uint64_t id,bool* cube)const{
    const auto& m=view(*this).memory.texture;auto it=m.find(id);
    if(cube)*cube=it!=m.end()&&it->second.cube;
    return it==m.end()?0:it->second.handle;
}
bool UrGLBackend::IsTextureCached(uint64_t id,int rev,bool* cube)const{
    const auto& v=view(*this);
    const auto& m=v.memory.texture;auto it=m.find(id);
    if(cube)*cube=it!=m.end()&&it->second.cube;
    if(it==m.end()||rev!=it->second.revision)return false;
    return it->second.cube||!v.reflections||v.skins.count(id);
}
bool UrGLBackend::ResourceCached(uint64_t id)const{
    auto& m=view(*this).memory;return m.texture.count(id)||m.indices.count(id)||m.vertices.count(id);
}
void UrGLBackend::FlushResource(uint64_t id){
    auto& v=view(*this);auto& m=v.memory;
    auto skin=v.skins.find(id);
    if(skin!=v.skins.end()){v.cachedTexels-=skin->second.pixels.size();v.skins.erase(skin);}
    if(m.texture.erase(id))v.renderer->forget(id);
    for(auto cache:{&m.vertices,&m.indices}){
        auto it=cache->find(id);
        if(it!=cache->end()){m.data.erase(it->second.handle);m.generations.erase(it->second.handle);cache->erase(it);}
    }
}
void UrGLBackend::FlushAllResources(){
    auto it=registry().find(this);if(it==registry().end())return;
    auto& v=it->second;for(auto& x:v.memory.texture)v.renderer->forget(x.first);v.memory=Memory{};
    v.skins.clear();v.cachedTexels=0;
    v.playerTexels=0;v.playerPaths.clear();
    v.world.skinTexels.clear();++v.world.skinRevision;
    v.animation.begin(false);
}
const std::vector<uint8_t>* dataFor(UrGLBackend& b,GLuint handle){
    auto& m=view(b).memory.data;auto it=m.find(handle);return it==m.end()?nullptr:&it->second;
}
static utvk::Transform clip(const Mat4& local,const Mat4& vp){
    auto m=Mat4::Multiply(local,vp);
    for(int i=1;i<16;i+=4)m.m[i]=-m.m[i];
    utvk::Transform t;memcpy(t.column,m.m,sizeof(t.column));return t;
}
#include "PaydorDoor.inl"
// Bits 24..26 in opaque RayUV offsets carry the same finish as the
// raster surface. See weaponReflection in RayTracing/reflections.glsl.
static unsigned rayWeaponProfile(unsigned surface){
    using D=utvk::Draw;
    if(!(surface&D::HalfReflection))return 0;
    if((surface&D::Reflection50)==D::Reflection50)return surface&D::WeaponMetal?9:8;
    if(!(surface&D::WeaponMetal))return surface&D::Reflection67?2:1;
    if(surface&D::Reflection20)return 3;
    return (surface&D::Reflection67?4u:6u)+(surface&D::QuarterReflection?1u:0u);
}
// Expand directly into the two BLAS streams. Grow each vector once per
// draw instead of testing two capacities per triangle corner. Win64 has
// SSE2: transform XYZ together in UE2's original multiply/add order and
// replace the homogeneous component with the exact RGBA8 bits.
static void expandRayVertices(std::vector<utvk::RayVertex>& out,std::vector<utvk::RayUV>& coords,
                              const utvk::Vertex* vertices,const uint32_t* indices,size_t n,
                              const float* m,bool mirror,bool gradient,uint32_t offset,uint32_t shape){
    const auto first=out.size(),firstUV=coords.size();
    out.resize(first+n);
    if(mirror)coords.resize(firstUV+n);
    auto* dst=out.data()+first;
    auto* uv=mirror?coords.data()+firstUV:nullptr;
#if defined(_M_X64) || defined(__SSE2__)
    static_assert(sizeof(utvk::RayVertex)==16&&offsetof(utvk::RayVertex,color)==12);
    const auto x=_mm_loadu_ps(m),y=_mm_loadu_ps(m+4),z=_mm_loadu_ps(m+8),t=_mm_loadu_ps(m+12);
    const auto xyz=_mm_castsi128_ps(_mm_set_epi32(0,-1,-1,-1));
#endif
    for(size_t i=0;i<n;++i){
        const auto& a=vertices[indices?indices[i]:i];
#if defined(_M_X64) || defined(__SSE2__)
        auto p=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(a.x),x),_mm_mul_ps(_mm_set1_ps(a.y),y));
        p=_mm_add_ps(_mm_add_ps(p,_mm_mul_ps(_mm_set1_ps(a.z),z)),t);
        const auto rgba=_mm_castsi128_ps(_mm_set_epi32(a.color,0,0,0));
        p=_mm_or_ps(_mm_and_ps(p,xyz),rgba);
        memcpy(dst+i,&p,sizeof(p));
#else
        auto axis=[&](int k){return a.x*m[k]+a.y*m[4+k]+a.z*m[8+k]+m[12+k];};
        dst[i]={axis(0),axis(1),axis(2),a.color};
#endif
        if(mirror)uv[i]={gradient?a.lu:a.u,gradient?a.lv:a.v,
                         offset|(a.lightScale>1.5f?0x80000000u:0),shape};
    }
}
// Compare a complete immutable triangle list once. Permit only the rounding
// difference between the package transform and the UE2 actor matrix. Never
// treat a shared material, bounding box or index count as a geometry match.
static bool shareSection(View& v,PreparedBatch& batch,const utvk::RayVertex* p,
                         const utvk::RayUV* uv,size_t n){
    auto& scene=v.world;
    const auto same=[](const utvk::RayVertex& a,const utvk::RayVertex& b){
        return fabsf(a.x-b.x)<=.004f&&fabsf(a.y-b.y)<=.004f&&fabsf(a.z-b.z)<=.004f;
    };
    auto& parts=scene.surfaces.sections;
    // Build once per level. Narrow the candidates on a batch miss before
    // comparing every corner, without changing the order of identical parts.
    if(v.sectionsByCount.empty()){
        for(uint32_t i=0;i<parts.size();++i)v.sectionsByCount[parts[i].count].push_back(i);
    }
    const auto found=v.sectionsByCount.find(n);
    if(found==v.sectionsByCount.end())return false;
    for(uint32_t k:found->second){
        auto& section=parts[k];
        if(section.skin||
           (section.first<scene.surfaces.coords.size()&&section.first+n>scene.surfaces.coords.size())||
           section.first+n>scene.level.size())continue;
        const auto* level=scene.level.data()+section.first;
        if(!same(level[0],p[0]))continue;
        const bool flip=!same(level[1],p[1]);
        size_t i=0;
        for(;i<n;i+=3){
            if(!same(level[i],p[i])||!same(level[i+1],p[i+(flip?2:1)])||
               !same(level[i+2],p[i+(flip?1:2)]))break;
        }
        if(i!=n)continue;
        // Outside the original overlap path, retain the matched corner
        // ordering for raster LOD only. Do not change any ray submissions.
        if(section.rasterOnly){
            batch.levelPart=uint32_t(k);
            batch.reversed=flip;
            return false;
        }
        if(uv&&uv[0].shape){
            auto data=std::make_shared<std::vector<utvk::RayUV>>(uv,uv+n);
            for(i=0;i<n;i+=3){
                auto* tri=data->data()+i;
                if(flip)std::swap(tri[1],tri[2]);
                tri[0].shape|=0x20000000u;
                tri[1].offset=p[i].color;
                tri[1].shape=p[i+(flip?2:1)].color;
                tri[2].offset=p[i+(flip?1:2)].color;
            }
            section.skin=batch.levelSkin=std::move(data);
        }
        batch.levelPart=uint32_t(k);
        batch.reversed=flip;
        v.sharedLevel+=n;
        return true;
    }
    return false;
}
// Project the nearest possible depth of the section, in output pixels.
// Each transition has hysteresis. Scope magnification always wins over
// history, even if the prop is thousands of units away.
static void selectDistant(View& v,const RenderState& s,PreparedBatch& batch,utvk::Draw& draw){
    const unsigned previous=batch.detail;
    batch.detail=0;
    if(batch.levelPart>=v.world.surfaces.sections.size()||!draw.opaqueCoverage||
       draw.mesh!=batch.mesh||draw.layers||draw.terrainIndices||!draw.mesh)return;
    const auto& part=v.world.surfaces.sections[batch.levelPart];
    if(draw.mesh->indices.size()!=part.count||draw.indexCount!=part.count||
       (part.lod[0].corners.empty()&&part.lod[1].corners.empty()))return;
    const auto& view=s.view.m;
    float depth=view[14];
    for(unsigned i=0;i<3;++i)
        depth+=view[4*i+2]*part.centre[i]-fabsf(view[4*i+2])*part.extent[i];
    const float horizontal=fabsf(s.proj.m[0]);
    const float density=horizontal>1.f?1.f:v.lodScale;
    const float focal=.5f*density*std::max(horizontal*draw.w,fabsf(s.proj.m[5])*draw.h);
    if(!(depth>256&&focal>0&&horizontal>0&&horizontal<2.f))return;
    const auto& src=*batch.mesh;
    for(unsigned detail=2;detail;--detail){
        const auto& level=part.lod[detail-1];
        const float px=(detail==2?1.45f:1.10f)*(previous>=detail?1.14f:1.f);
        if(level.corners.empty()||!(level.error*focal<px*depth))continue;
        auto& mesh=batch.lod[detail-1];
        if(!mesh){
            const auto& corners=level.corners;
            const size_t maxBytes=std::min(src.verts.size(),corners.size())*sizeof(utvk::Vertex)+corners.size()*4;
            if(v.memory.batchBytes+maxBytes>Memory::batchLimit)continue;
            // Allocate each immutable GPU cache key once, only on demand.
            static thread_local std::vector<uint32_t> remap,indices;
            static thread_local std::vector<utvk::Vertex> verts;
            remap.assign(src.verts.size(),~0u);
            verts.clear();indices.clear();
            indices.reserve(corners.size());
            verts.reserve(std::min(src.verts.size(),corners.size()));
            auto corner=[&](size_t i){return batch.reversed&&i%3?i/3*3+3-i%3:i;};
            for(size_t i=0;i<corners.size();++i){
                const auto idx=src.indices[corner(corners[corner(i)])];
                if(remap[idx]==~0u){
                    remap[idx]=uint32_t(verts.size());
                    verts.push_back(src.verts[idx]);
                }
                indices.push_back(remap[idx]);
            }
            // The chosen corners and the LOD hysteresis are per actor. The
            // resulting immutable local mesh can still be instanced.
            mesh=v.memory.raster(verts.data(),verts.size(),indices.data(),indices.size(),true);
            v.memory.batchBytes+=PreparedBatch::storage(mesh);
        }
        batch.detail=detail;
        draw.mesh=mesh;
        const auto saved=draw.indexCount-uint32_t(mesh->indices.size());
        v.memory.retainedIndices-=saved;
        v.memory.retainedVerts-=draw.count-mesh->verts.size();
        draw.count=uint32_t(mesh->verts.size());
        draw.indexCount-=saved;
        ++v.distantSections;
        ++v.usedLod[detail-1];
        v.distantSaved+=saved/3;
        return;
    }
}
// UE2 uses model-local stream coordinates. Preserve dynamic geometry in the
// same world frame as the map. Only the explicit pose pass submits effects:
// ordinary draws would duplicate the on-screen half of a moving particle
// system, and include HUD weapons or translucent level geometry.
static void addLiveGeometry(View& v,const RenderState& s,const utvk::Draw& d,const Mat4& vp,
                            const uint32_t* indices,size_t indexCount,bool terrain,PreparedBatch* cached){
    if(!v.needCamera||v.lightPose||d.target||s.offscreenTarget)return;
    View::Measure measure(v,v.cpu.rays);
    auto& scene=v.world;
    if(!v.collecting){
        if(d.ui||v.history.index()!=0)return;
        // ViewHistory slot zero identifies a single VP for this frame.
        if(scene.view.column[15]==0){
            memcpy(scene.worldToClip.column,vp.m,sizeof(vp.m));
            for(int i=1;i<16;i+=4)scene.worldToClip.column[i]*=-1;
            memcpy(scene.view.column,s.view.m,sizeof(s.view.m));
            memcpy(scene.projection.column,s.proj.m,sizeof(s.proj.m));
        }
    }
    if(!v.traceWorld)return;
    if(!d.zTest||(d.layers&utvk::Draw::Projector)||(d.surface&utvk::Draw::ReflectWater))return;
    const bool mirror=v.reflections;
    const bool effect=d.blend!=unsigned(BlendMode::Overwrite);
    if(effect){
        if(!v.collecting||!mirror||d.blend==unsigned(BlendMode::Invisible)||
           d.blend>unsigned(BlendMode::Additive))return;
    }else if(!d.zWrite)return;
    // Masked foliage and one-sided grilles can both write Z. Keep the
    // level's cutouts instead of adding a solid quad when it enters view.
    if(!effect&&!terrain&&!v.collecting&&s.material.alphaTest&&d.texture){
        const auto tex=v.memory.texture.find(d.texture);
        if(tex==v.memory.texture.end()||!tex->second.opaque||d.opacity)return;
    }
    // The persistent BSP already contains lightmapped walls and floors.
    if(!v.collecting&&!scene.level.empty()&&d.lightmap&&!terrain&&!d.environment&&!d.emissive)return;
    if(terrain&&scene.terrainLoaded)return;
    auto& out=effect?scene.effects:scene.transient;
    auto& coords=effect?scene.effectUV:scene.liveUV;
    size_t n=indexCount?indexCount:d.count;
    if(out.size()+n+(effect?0:v.residentVertices)>(effect?32768u*3u:2100000u)||n%3)return;
    Mat4 world=s.model;
    if((effect||(v.vehiclePose&&!memcmp(s.view.m,Mat4::Identity().m,sizeof(s.view.m))))&&scene.view.column[15]!=0){
        // Some xEmitters (notably LinkBeamEffect) supply camera-space
        // vertices and an identity view, while a projectile and its trail
        // use their regular actor transforms. Remove the main camera from
        // the submitted model-view to put both into the same world BLAS.
        const auto& view=scene.view.column;
        if(memcmp(s.view.m,view,sizeof(view))!=0){
            auto inverse=Mat4::Identity();
            for(int i=0;i<3;i++){
                for(int j=0;j<3;j++)inverse.m[i*4+j]=view[j*4+i];
                inverse.m[12+i]=-(view[12]*view[i*4]+view[13]*view[i*4+1]+view[14]*view[i*4+2]);
            }
            world=Mat4::Multiply(Mat4::Multiply(s.model,s.view),inverse);
        }
    }
    const auto& m=world.m;
    uint32_t offset=0,shape=0;
    if(mirror){
        auto it=v.skins.find(d.texture);
        if(it!=v.skins.end()&&it->second.playerShape){
            offset=it->second.playerOffset;
            shape=it->second.playerShape;
        }else if(it!=v.skins.end()&&it->second.shape){
            auto& skin=it->second;
            auto& atlas=scene.skinTexels;
            if(skin.offset==~0u){
                // Do this only on first use. A full-size atlas previously
                // dropped all later particle draws and player textures.
                const size_t regular=atlas.size()-v.playerTexels;
                const unsigned edge=regular<(2u<<20)?256:regular<(3u<<20)?64:
                                    regular<(15u<<18)?32:16;
                unsigned x=skin.shape&65535u,y=skin.shape>>16;
                if(x>edge||y>edge){
                    const unsigned stride=x;
                    unsigned skip=1;
                    while(x>edge||y>edge){
                        x=std::max(1u,x/2);y=std::max(1u,y/2);skip*=2;
                    }
                    for(unsigned row=0;row<y;++row)
                        for(unsigned col=0;col<x;++col)
                            skin.pixels[row*x+col]=skin.pixels[(row*stride+col)*skip];
                    skin.shape=x|(y<<16);
                }
                if(regular+x*y<=utvk::RayScene::baseSkinLimit){
                    skin.offset=uint32_t(atlas.size());
                    atlas.insert(atlas.end(),skin.pixels.begin(),skin.pixels.begin()+x*y);
                }
            }
            if(skin.offset!=~0u){offset=skin.offset;shape=skin.shape;}
        }
        if(v.collecting&&v.submitted%30==0&&v.tracing){
            const auto& p=d.mesh?d.mesh->verts.front():v.verts[d.first];
            diagnostic("Ray pose %u: xyz %.2f %.2f %.2f vertices %zu skin %u x %u blend %u color %08x local %.1f %.1f %.1f inventory %d",
                v.submitted,m[12],m[13],m[14],n,shape&65535,shape>>16,d.blend,p.color,p.x,p.y,p.z,int(v.inventory));
        }
        // A missing particle atlas must not turn a sprite into a solid quad.
        // A pickup's cube-only glass shell has real mesh geometry.
        // Identify it separately from an untextured particle billboard.
        const unsigned shell=v.recording==~0u?0:v.items[v.recording].shell;
        if(effect&&d.texture&&!shape&&!(shell&&d.blend==6&&n>6))return;
        if(!effect&&!shape&&d.texture){
            const auto bitmap=v.memory.texture.find(d.texture);
            // With no UV tile, the 24-bit texel offset is available to
            // carry the diffuse colour. Keep intentionally untextured
            // geometry and the separate particle blend encoding intact.
            offset=0x08000000u|(bitmap==v.memory.texture.end()?0x777777u:bitmap->second.tint);
        }
        if(effect)offset|=(d.blend<<24)|(shell<<28);
        // A weak, rough specular lobe is diffuse at secondary hits.
        // Do not turn it back into a polished mirror on the next bounce.
        else {
            // Offset bit 27 stores the fallback tint flag. Use a spare
            // height bit for profile bit 3, below the moving-door flag.
            const auto profile=rayWeaponProfile(d.surface);
            shape|=(profile&8u)<<27;
            // Widths are <=1024. An untextured fallback has no valid UV mask.
            if(shape)shape|=uint32_t(d.ammo)<<12;
            offset|=(d.environment&&d.layers!=utvk::Draw::AlbedoSpecular&&
                      !(d.surface&utvk::Draw::IceMaterial)&&
                      (d.layers&utvk::Draw::LayerMode)!=utvk::Draw::Hyperblast?0x40000000u:0)|
                     (d.emissive?0x20000000u:0)|(d.relight?0x10000000u:0)|
                     ((profile&7u)<<24);
        }
        // Widths are <=1024. Mark the local body's complete DrawActor
        // (including the weapon attachment) for the first scope ray only.
        if(v.collecting&&v.localPawn&&!v.playerPaths.empty())shape|=0x800u;
    }
    // A matched batch guarantees identical model, vertices and indices.
    // Camera-dependent effect poses never enter the prepared cache.
    const bool eligible=cached&&!terrain&&!effect&&!v.collecting&&!d.environment&&!d.emissive&&
        (!mirror||shape)&&!scene.surfaces.sections.empty();
    if(eligible&&cached->levelPart<scene.surfaces.sections.size()&&
       (!mirror||(cached->levelSkin&&cached->offset==offset&&cached->shape==shape))){
        auto& part=scene.surfaces.sections[cached->levelPart];
        if(!part.rasterOnly&&(!part.skin||part.skin==cached->levelSkin)){
            part.skin=cached->levelSkin;
            v.sharedLevel+=n;
            return;
        }
    }
    if(cached&&cached->rays.size()==n&&(!mirror||
        (cached->uv.size()==n&&cached->offset==offset&&cached->shape==shape))){
        if(!v.reuseResident(*cached)){
            out.insert(out.end(),cached->rays.begin(),cached->rays.end());
            if(mirror)coords.insert(coords.end(),cached->uv.begin(),cached->uv.end());
        }
        v.memory.reusedRays+=n;
        return;
    }
    const bool gradient=(d.layers&utvk::Draw::LayerMode)==utvk::Draw::EnvGradient;
    const auto* vertices=d.mesh?d.mesh->verts.data():v.verts.data()+d.first;
    expandRayVertices(out,coords,vertices,indices,n,m,mirror,gradient,offset,shape);
    if(mirror&&!effect&&!terrain&&!cached){
        if(v.mirrorMotion&&d.texture&&!v.vehiclePose&&!v.inventory&&(!v.collecting||!v.playerPaths.empty())&&
           n>=12&&scene.poses.size()<512)
            scene.poses.push_back({d.texture,v.collecting?v.poseActor:0,uint32_t(out.size()-n),uint32_t(n)});
        if(v.vehiclePose&&v.recording==~0u)v.submitVehicle(d.texture,n);
        else if(v.vehiclePose&&v.recording>=View::fleetStart)
            v.items[v.recording].sections.push_back({d.texture,out.size()-n-v.bodyStart,n});
        else if(!v.collecting&&d.texture)
            v.matchingParts(d.texture,n).push_back({d.texture,out.size()-n,n});
    }
    if(cached&&v.memory.batchBytes+n*(sizeof(utvk::RayVertex)+sizeof(utvk::RayUV))<=Memory::batchLimit){
        v.memory.batchBytes-=cached->bytes();
        cached->levelPart=~0u;
        cached->levelSkin.reset();
        cached->lod={};cached->detail=0;
        if(eligible&&shareSection(v,*cached,out.data()+out.size()-n,
                                  mirror?coords.data()+coords.size()-n:nullptr,n)){
            cached->stampRays(++v.nextRayStamp);
            cached->rays.clear();cached->uv.clear();
            cached->offset=offset;cached->shape=shape;
            out.resize(out.size()-n);
            if(mirror)coords.resize(coords.size()-n);
            v.memory.batchBytes+=cached->bytes();
            return;
        }
        cached->rays.assign(out.end()-n,out.end());
        cached->stampRays(++v.nextRayStamp);
        if(mirror)cached->uv.assign(coords.end()-n,coords.end());
        cached->offset=offset;cached->shape=shape;
        v.memory.batchBytes+=cached->bytes();
    }
}
// UE2 submits moving lights per draw. Evaluate vertex irradiance in world space.
// Baked BSP lightmaps are sampled separately in the fragment shader.
static Color4f vertexLighting(const RenderState& s,const GeoVertex& g,
                              const LightDesc* const* active,unsigned count){
    auto rgb=s.ambientLight;
    const auto& m=s.model.m;
    auto transform=[&](float x,float y,float z,float w){
        return Vec3{x*m[0]+y*m[4]+z*m[8]+w*m[12],x*m[1]+y*m[5]+z*m[9]+w*m[13],x*m[2]+y*m[6]+z*m[10]+w*m[14]};
    };
    auto dot=[](Vec3 a,Vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;};
    auto p=transform(g.x,g.y,g.z,1);
    auto n=transform(g.normal[0],g.normal[1],g.normal[2],0);
    float nn=dot(n,n);
    if(nn<1.e-10f)return rgb;
    float invN=1.f/sqrtf(nn);
    for(unsigned i=0;i<count;++i){
        const auto& l=*active[i];
        float diffuse;
        if(l.directional)diffuse=-dot(n,l.direction)*invN;
        else {
            auto delta=Vec3{l.position.x-p.x,l.position.y-p.y,l.position.z-p.z};
            float r2=l.radius*l.radius,d2=dot(delta,delta);
            if(d2>=r2)continue;
            // A back-facing vertex cannot receive Lambertian light.
            // QuadraticNonIncidence ignores the normal, even on a back face.
            const float cosine=dot(n,delta);
            if(!l.quadratic&&cosine<=0)continue;
            float invD=l.quadratic&&l.spotCosCutoff<=0?0.f:1.f/sqrtf(std::max(d2,1.e-8f));
            float falloff=1.f-d2/r2;
            if(l.spotCosCutoff>0){
                float cone=-dot(delta,l.direction)*invD;
                falloff*=std::clamp((cone-l.spotCosCutoff)/std::max(.001f,1-l.spotCosCutoff),0.f,1.f);
            }
            diffuse=l.quadratic?falloff/(1+8*d2/r2):cosine*invN*invD*falloff*falloff;
        }
        if(diffuse<=0)continue;
        rgb.r+=diffuse*l.color.x;rgb.g+=diffuse*l.color.y;rgb.b+=diffuse*l.color.z;
    }
    return rgb;
}
static void worldNormal(const GeoVertex& g,Vec3 nx,Vec3 ny,Vec3 nz,int8_t* dst){
    float x=g.normal[0],y=g.normal[1],z=g.normal[2];
    if(x||y||z){
        Vec3 n{nx.x*x+ny.x*y+nz.x*z,nx.y*x+ny.y*y+nz.y*z,nx.z*x+ny.z*y+nz.z*z};
        float n2=n.x*n.x+n.y*n.y+n.z*n.z;
        if(n2>1.e-14f&&std::isfinite(n2)){
            float scale=127.f/std::sqrt(n2);
            dst[0]=int8_t(n.x*scale);dst[1]=int8_t(n.y*scale);dst[2]=int8_t(n.z*scale);
        }
    }
}
#if defined(_M_X64) || defined(__SSE2__)
// Four consecutive vertices share the transform and the light list. Each
// lane follows the scalar equations above, including the order of lights.
// Use real divides and square roots to keep byte quantization unchanged.
static void vertexLighting4(const RenderState& s,const GeoVertex* g,
                            const LightDesc* const* active,unsigned count,Color4f* out){
    struct Triple { __m128 x,y,z; };
    const auto zero=_mm_setzero_ps(),one=_mm_set1_ps(1.f);
    auto mul=[](__m128 v,float scale){return _mm_mul_ps(v,_mm_set1_ps(scale));};
    auto dot=[](Triple a,Triple b){
        return _mm_add_ps(_mm_add_ps(_mm_mul_ps(a.x,b.x),_mm_mul_ps(a.y,b.y)),_mm_mul_ps(a.z,b.z));
    };
    auto broadcast=[](Vec3 v){return Triple{_mm_set1_ps(v.x),_mm_set1_ps(v.y),_mm_set1_ps(v.z)};};
    auto transform=[&](size_t offset,bool position){
        auto load=[&](unsigned i){
            __m128 lanes;
            memcpy(&lanes,reinterpret_cast<const uint8_t*>(g+i)+offset,sizeof(lanes));
            return lanes;
        };
        auto x=load(0),y=load(1),z=load(2),w=load(3);
        _MM_TRANSPOSE4_PS(x,y,z,w);
        auto axis=[&](unsigned i){
            const auto* m=s.model.m+i;
            auto v=_mm_add_ps(_mm_add_ps(mul(x,m[0]),mul(y,m[4])),mul(z,m[8]));
            return position?_mm_add_ps(v,_mm_set1_ps(m[12])):v;
        };
        return Triple{axis(0),axis(1),axis(2)};
    };
    static_assert(offsetof(GeoVertex,normal)+16<=sizeof(GeoVertex));
    const auto p=transform(offsetof(GeoVertex,x),true);
    const auto n=transform(offsetof(GeoVertex,normal),false);
    const auto nn=dot(n,n),minimum=_mm_set1_ps(1.e-10f);
    const auto valid=_mm_cmpge_ps(nn,minimum);
    const auto invN=_mm_div_ps(one,_mm_sqrt_ps(_mm_max_ps(nn,minimum)));
    auto r=_mm_set1_ps(s.ambientLight.r),b=_mm_set1_ps(s.ambientLight.b);
    auto green=_mm_set1_ps(s.ambientLight.g),a=_mm_set1_ps(s.ambientLight.a);
    for(unsigned i=0;i<count;++i){
        const auto& l=*active[i];
        auto mask=valid;
        __m128 diffuse;
        if(l.directional){
            diffuse=_mm_mul_ps(_mm_sub_ps(zero,dot(n,broadcast(l.direction))),invN);
        }else{
            const auto origin=broadcast(l.position);
            const Triple delta{_mm_sub_ps(origin.x,p.x),_mm_sub_ps(origin.y,p.y),_mm_sub_ps(origin.z,p.z)};
            const auto d2=dot(delta,delta),r2=_mm_set1_ps(l.radius*l.radius);
            mask=_mm_and_ps(mask,_mm_cmplt_ps(d2,r2));
            const auto cosine=dot(n,delta);
            if(!l.quadratic)mask=_mm_and_ps(mask,_mm_cmpgt_ps(cosine,zero));
            if(!_mm_movemask_ps(mask))continue;
            const auto invD=l.quadratic&&l.spotCosCutoff<=0?zero:
                _mm_div_ps(one,_mm_sqrt_ps(_mm_max_ps(d2,_mm_set1_ps(1.e-8f))));
            auto falloff=_mm_sub_ps(one,_mm_div_ps(d2,r2));
            if(l.spotCosCutoff>0){
                auto cone=_mm_mul_ps(_mm_sub_ps(zero,dot(delta,broadcast(l.direction))),invD);
                cone=_mm_div_ps(_mm_sub_ps(cone,_mm_set1_ps(l.spotCosCutoff)),
                                _mm_set1_ps(std::max(.001f,1-l.spotCosCutoff)));
                falloff=_mm_mul_ps(falloff,_mm_min_ps(one,_mm_max_ps(zero,cone)));
            }
            if(l.quadratic)diffuse=_mm_div_ps(falloff,_mm_add_ps(one,_mm_div_ps(mul(d2,8.f),r2)));
            else{
                diffuse=_mm_mul_ps(_mm_mul_ps(cosine,invN),invD);
                diffuse=_mm_mul_ps(_mm_mul_ps(diffuse,falloff),falloff);
            }
        }
        diffuse=_mm_and_ps(diffuse,_mm_and_ps(mask,_mm_cmpgt_ps(diffuse,zero)));
        r=_mm_add_ps(r,mul(diffuse,l.color.x));
        green=_mm_add_ps(green,mul(diffuse,l.color.y));
        b=_mm_add_ps(b,mul(diffuse,l.color.z));
    }
    _MM_TRANSPOSE4_PS(r,green,b,a);
    static_assert(sizeof(Color4f)==16);
    memcpy(out,&r,16);memcpy(out+1,&green,16);memcpy(out+2,&b,16);memcpy(out+3,&a,16);
}
// Same inverse-scale transform, normalization and signed truncation as
// the scalar tail. Keep the fourth byte free for the grass marker.
static void worldNormals4(const GeoVertex* g,Vec3 nx,Vec3 ny,Vec3 nz,uint32_t* dst){
    auto load=[&](unsigned i){
        __m128 a;
        memcpy(&a,reinterpret_cast<const uint8_t*>(g+i)+offsetof(GeoVertex,normal),16);
        return a;
    };
    auto a=load(0),b=load(1),c=load(2),w=load(3);
    _MM_TRANSPOSE4_PS(a,b,c,w);
    auto axis=[&](float x,float y,float z){
        return _mm_add_ps(_mm_add_ps(_mm_mul_ps(a,_mm_set1_ps(x)),_mm_mul_ps(b,_mm_set1_ps(y))),
                          _mm_mul_ps(c,_mm_set1_ps(z)));
    };
    const auto x=axis(nx.x,ny.x,nz.x),y=axis(nx.y,ny.y,nz.y),z=axis(nx.z,ny.z,nz.z);
    const auto n=_mm_add_ps(_mm_add_ps(_mm_mul_ps(x,x),_mm_mul_ps(y,y)),_mm_mul_ps(z,z));
    const auto valid=_mm_and_ps(_mm_cmpgt_ps(n,_mm_set1_ps(1.e-14f)),
                                _mm_cmple_ps(n,_mm_set1_ps(std::numeric_limits<float>::max())));
    const auto safe=_mm_or_ps(_mm_and_ps(valid,n),_mm_andnot_ps(valid,_mm_set1_ps(1.f)));
    const auto scale=_mm_div_ps(_mm_set1_ps(127.f),_mm_sqrt_ps(safe));
    auto quantize=[&](__m128 v){return _mm_cvttps_epi32(_mm_mul_ps(_mm_and_ps(valid,v),scale));};
    auto pair=[](__m128i x,__m128i y){
        return _mm_packs_epi32(_mm_unpacklo_epi32(x,y),_mm_unpackhi_epi32(x,y));
    };
    const auto xy=pair(quantize(x),quantize(y)),zw=pair(quantize(z),_mm_setzero_si128());
    const auto packed=_mm_packs_epi16(_mm_unpacklo_epi32(xy,zw),_mm_unpackhi_epi32(xy,zw));
    memcpy(dst,&packed,16);
}
#endif
#include "Terrain.inl"
#include "Projector.inl"
#include "Surface.inl"
// The two lighting passes share seven slots. Keep beam endpoints together
// at the front. Sort the remaining pickups and sparks by apparent radius.
static void addLight(utvk::HealthLights& lights,const float* p,float x,float y,float w,float radius){
    const float r=fabsf(radius);
    if(p[11]!=1||!(p[14]<0)||p[0]==0||p[5]==0||!(w<=r*60.f)||
       !reachesView({x/p[0],-y/p[5],w},r,p))return;
    if(fabsf(w)<.001f)w=.001f;
    utvk::HealthLights::Source source{x/w,y/w,w,radius};
    auto* start=lights.sources;
    auto* end=std::end(lights.sources);
    while(start+1<end&&start->radius==utvk::HealthLights::beam)start+=2;
    for(auto* l=start;l!=end&&l->radius!=0;++l){
        if(radius>0){
            if(l->radius>0&&l->x==source.x&&l->y==source.y&&l->w==w)return;
            if((radius==420.f||radius==utvk::HealthLights::translocator)&&l->radius==radius){
                const float dx=(x-l->x*l->w)/p[0],dy=(y-l->y*l->w)/p[5],dz=w-l->w;
                if(dx*dx+dy*dy+dz*dz<(radius==420.f?64.f*64.f:1.f))return;
            }
        }else if(l->radius<0){
            const float dx=(x-l->x*l->w)/p[0],dy=(y-l->y*l->w)/p[5],dz=w-l->w;
            const float spacing=.42f*std::max(r,-l->radius);
            if(dx*dx+dy*dy+dz*dz>spacing*spacing)continue;
            if(-l->radius>=r)return;
            std::move(l+1,end,l);
            end[-1]={};
            break;
        }
    }
    for(auto* l=start;l!=end;++l){
        if(l->radius==0){*l=source;break;}
        if(fabsf(l->radius)*source.w<fabsf(source.radius)*l->w)std::swap(*l,source);
    }
    lights.projection[0]=1.f/p[0];lights.projection[1]=-1.f/p[5];
    lights.projection[2]=p[10];lights.projection[3]=p[14];
}

static void linkBeam(utvk::HealthLights& lights,const float* p,Vec3 a,Vec3 b,float colour){
    using H=utvk::HealthLights;
    if(p[11]!=1||!(p[14]<0)||!p[0]||!p[5])return;
    if(a.z>b.z)std::swap(a,b);
    if(!(b.z>1&&a.z<7000))return;
    if(a.z<1){
        float t=(1-a.z)/(b.z-a.z);
        a={a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,1};
    }
    if(!(std::isfinite(a.x)&&std::isfinite(a.y)&&std::isfinite(b.x)&&
         std::isfinite(b.y)&&std::isfinite(b.z)))return;
    auto outside=[](float x,float y,float z,float w,float scale){
        const float reach=112.f*sqrtf(1.f+scale*scale);
        return (x>z+reach&&y>w+reach)||(x<-z-reach&&y<-w-reach);
    };
    if(outside(a.x,b.x,a.z,b.z,p[0])||outside(a.y,b.y,a.z,b.z,p[5]))return;
    H::Source s{a.x/a.z,a.y/a.z,a.z,H::beam},t{b.x/b.z,b.y/b.z,b.z,colour};
    auto near=[&](H::Source u,H::Source v){
        const float dx=(u.x*u.w-v.x*v.w)/p[0],dy=(u.y*u.w-v.y*v.w)/p[5],dz=u.w-v.w;
        return dx*dx+dy*dy+dz*dz<42.f*42.f;
    };
    auto* head=lights.sources;
    // LinkBeamChild overlays the same shaft with thinner waves. Count
    // them once, leaving at least three slots for other sources.
    unsigned n=0;
    while(n<4&&head[n].radius==H::beam){
        if((near(s,head[n])&&near(t,head[n+1]))||(near(t,head[n])&&near(s,head[n+1])))return;
        n+=2;
    }
    if(n==4&&s.w>=head[2].w)return;
    if(n<4)std::move_backward(head+n,head+5,head+7);
    if(n&&s.w<head[0].w){
        head[2]=head[0];head[3]=head[1];n=0;
    }
    n=std::min(n,2u);
    head[n]=s;head[n+1]=t;
    lights.projection[0]=1.f/p[0];lights.projection[1]=-1.f/p[5];
    lights.projection[2]=p[10];lights.projection[3]=p[14];
}

static void weaponLight(View& v,const RenderState& s,const utvk::Draw& d,utvk::Emission kind,
                        const utvk::Vertex* verts){
    using E=utvk::Emission;
    using H=utvk::HealthLights;
    const float beam=kind==E::Lightning?H::lightning:kind==E::Beam?H::beam:kind==E::BeamRed?H::beamRed:
                     kind==E::BeamBlue?H::beamBlue:kind==E::BeamGold?H::beamGold:0.f;
    // A Canvas.DrawActor preview has its own projection and often
    // reuses the main depth target. Its light must stay out of the scene.
    const bool cameraBeam=beam&&!memcmp(s.view.m,Mat4::Identity().m,sizeof(s.view.m));
    if(v.collecting){
        if(v.inventory||!s.proj.m[0]||!s.proj.m[5])return;
    }else if((!d.ui&&v.history.index()!=0&&!cameraBeam)||d.x||d.y||d.w!=s.mainViewport.w||d.h!=s.mainViewport.h)return;
    const auto* p=d.ui||v.collecting?v.world.projection.column:s.proj.m;
    const auto* m=d.current.column;
    if(d.surface&utvk::Draw::BioAmmo){
        if(d.ui)return;
        const auto mv=Mat4::Multiply(s.model,s.view);
        // BRPickupC occupies Z=6.7..19.7 in the static mesh. Use the
        // same pivot as the actor feed, even for inverted pickups.
        auto eye=[&](unsigned j){return 13.2f*mv.m[j+8]+mv.m[j+12];};
        addPickupLight(v,p,{eye(0),eye(1),eye(2)},150.f);
        return;
    }
    if(!d.ui&&kind==E::Plasma){
        if(p[0]&&p[5])addPickupLight(v,p,{m[12]/p[0],-m[13]/p[5],m[15]},120.f);
        return;
    }
    // The charged first-person piston is luminous on its own texels.
    // A projected light here would paint the entire close-up weapon.
    if(kind==E::BioTank)return;
    const float radius=kind==E::Plasma?-utvk::HealthLights::linkGun:
                       kind==E::Splat?78.f:kind==E::Particle?92.f:
                       kind==E::Liquid?150.f:120.f;
    // Particle batches, beam strips and clipped projectors can have an
    // identity model matrix and vertices already in world space.
    const float px=v.collecting?p[0]/s.proj.m[0]:1.f,py=v.collecting?p[5]/s.proj.m[5]:1.f;
    auto projected=[&](const auto& a){
        auto at=[&](unsigned i){return a.x*m[i]+a.y*m[4+i]+a.z*m[8+i]+m[12+i];};
        return Vec3{at(0)*px,at(1)*py,at(3)};
    };
    auto emit=[&](Vec3 c){
        // The weapon uses a separate projection. Use the same projected
        // centre on the scene's rays, keeping its own distance from the eye.
        addLight(v.world.health,p,c.x,c.y,c.z,-radius);
    };
    if(beam){
        // LinkBeamEffect can reset View to identity and supply camera-space
        // strips. Two linear sweeps recover the ends even for triangle lists
        // whose final vertex belongs to the penultimate subdivision.
        if(!p[0]||!p[5]||!d.zTest)return;
        auto farthest=[&](Vec3 start){
            float best=-1;
            Vec3 result=start;
            for(unsigned i=0;i<d.count;++i){
                Vec3 end=projected(verts[i]);
                float x=(end.x-start.x)/p[0],y=(end.y-start.y)/p[5],z=end.z-start.z;
                float dist=x*x+y*y+z*z;
                if(dist>best){best=dist;result=end;}
            }
            return result;
        };
        auto a=farthest(projected(verts[0]));
        linkBeam(v.world.health,p,a,farthest(a),beam);
    }else{
        Vec3 centre{};
        for(unsigned i=0;i<d.count;++i){
            centre.x+=verts[i].x;centre.y+=verts[i].y;centre.z+=verts[i].z;
        }
        centre.x/=d.count;centre.y/=d.count;centre.z/=d.count;
        emit(projected(centre));
    }
}

// HotSpot also appears in ion effects. For a newly born, still white
// orbit use the known weapon stand positions instead of mistaking any
// white particles in the map for fireflies.
static bool nearWeaponStand(const View& v,utvk::FireflyLights::Point c){
    const auto& scene=v.world;
    const auto* m=scene.view.column;
    if(!m[15])return false;
    for(auto i:scene.surfaces.weaponSpots){
        const auto* p=scene.surfaces.lights[i].position;
        auto eye=[&](unsigned j){return p[0]*m[j]+p[1]*m[j+4]+(p[2]-96.f)*m[j+8]+m[j+12];};
        const float x=eye(0)-c.x,y=eye(1)-c.y,z=eye(2)-c.z;
        if(x*x+y*y+z*z<96.f*96.f)return true;
    }
    return false;
}

static void addOrbit(View& v,const float* p,const utvk::FireflyLights::Point* sparks,
                     unsigned count,bool gold){
    using F=utvk::FireflyLights;
    if(!count)return;
    F::Point centre{};
    for(unsigned i=0;i<count;++i){
        centre.x+=sparks[i].x;centre.y+=sparks[i].y;centre.z+=sparks[i].z;
    }
    centre.x/=count;centre.y/=count;centre.z/=count;
    if(!gold&&!nearWeaponStand(v,centre))return;
    auto distance2=[](F::Point a,F::Point b){
        const float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;
        return x*x+y*y+z*z;
    };
    auto& out=v.world.fireflies;
    unsigned group=0;
    while(group<F::groups&&out.bounds[group].w){
        // DrawActor resubmits visible emitters. Two distinct orbits
        // can share their centre. Compare actual sprites and fades.
        if(distance2(out.bounds[group],centre)<.01f){
            const auto* prior=out.sources[group];
            if(count==F::particles||!prior[count].w){
                unsigned i=0;
                while(i<count&&prior[i].w==sparks[i].w&&distance2(prior[i],sparks[i])<.01f)++i;
                if(i==count)return;
            }
        }
        ++group;
    }
    if(group==F::groups)return;
    float reach=0;
    for(unsigned i=0;i<count;++i)reach=std::max(reach,distance2(centre,sparks[i]));
    centre.w=128.f+sqrtf(reach);
    if(!std::isfinite(centre.w))return;
    out.bounds[group]=centre;
    std::copy_n(sparks,count,out.sources[group]);
    auto& proj=v.world.health.projection;
    proj[0]=1.f/p[0];proj[1]=-1.f/p[5];proj[2]=p[10];proj[3]=p[14];
    if((v.timing||v.tracing)&&v.submitted%120==0)
        diagnostic("Spiral frame=%u group=%u lights=%u pose=%d centre=%.1f,%.1f,%.1f",
                   v.submitted,group,count,int(v.collecting),centre.x,centre.y,centre.z);
    // Keep off-screen orbits for reflected hits without touching tiles.
    markLightTiles(out.tiles,group,centre,p);
}

// Stock and Paydor bases both spawn XEffects.Spiral. The centroid of
// each pair of billboard triangles is independent of sprite rotation.
static void spiralLight(View& v,const RenderState& s,const utvk::Draw& d,const utvk::Vertex* verts,
                        const uint32_t* indices,size_t indexCount){
    using F=utvk::FireflyLights;
    const auto n=indexCount?indexCount:d.count;
    if(!s.material.softParticle||!d.zTest||d.zWrite||v.inventory||!n||n%6||
       (d.blend!=unsigned(BlendMode::Additive)&&d.blend!=unsigned(BlendMode::Translucent))||
       (!v.collecting&&(d.ui||d.x||d.y||d.w!=s.mainViewport.w||d.h!=s.mainViewport.h||
         (v.history.index()!=0&&memcmp(s.view.m,Mat4::Identity().m,sizeof(s.view.m))))))return;
    const auto* p=v.collecting?v.world.projection.column:s.proj.m;
    if(p[11]!=1||!(p[14]<0)||!p[0]||!p[5])return;
    const auto mv=Mat4::Multiply(s.model,s.view);
    F::Point sparks[F::particles]{};
    unsigned count=0;
    bool gold=false;
    for(size_t i=0;i<n;i+=6){
        Vec3 c{};
        unsigned rgb=0;
        for(size_t j=i;j<i+6;++j){
            const auto index=indexCount?indices[j]:j;
            if(index>=d.count)return;
            const auto& a=verts[index];
            c.x+=a.x;c.y+=a.y;c.z+=a.z;
            rgb=a.color;
        }
        // Keep even a nearly extinguished sprite. The first fifth
        // of a Spiral sprite's life fades from white into RGB 255,170,0.
        const unsigned r=rgb&255u,g=(rgb>>8)&255u,b=(rgb>>16)&255u;
        if(!r||g>r||(g+1)*10<r*6||b>g)continue;
        auto axis=[&](unsigned j){
            return (c.x*mv.m[j]+c.y*mv.m[j+4]+c.z*mv.m[j+8])/6.f+mv.m[j+12];
        };
        F::Point a{axis(0),axis(1),axis(2),r/(255.f*F::particles)};
        if(!std::isfinite(a.x)||!std::isfinite(a.y)||!std::isfinite(a.z))continue;
        gold|=r>b;
        sparks[count++]=a;
        // A batched stream can contain more than one emitter.
        if(count==F::particles){
            addOrbit(v,p,sparks,count,gold);
            count=0;gold=false;
        }
    }
    addOrbit(v,p,sparks,count,gold);
}

// Smote uses the same LargeFlames atlas for distant smoke, wall torches
// and the lava jets. Accept only billboards in a known jet's vertical
// column. A batched stream can contain several columns and vice versa.
static void flameJets(View& v,const RenderState& s,const utvk::Draw& d,const utvk::Vertex* verts,
                      const uint32_t* indices,size_t indexCount){
    const auto n=indexCount?indexCount:d.count;
    const auto& eye=v.world.view.column;
    if(!v.traceWorld||!eye[15]||v.inventory||!d.zTest||d.zWrite||!n||n%6||
       (!v.collecting&&(d.ui||d.x||d.y||d.w!=s.mainViewport.w||d.h!=s.mainViewport.h||
        (v.history.index()!=0&&memcmp(s.view.m,Mat4::Identity().m,sizeof(s.view.m)))))||
       (d.blend!=unsigned(BlendMode::Additive)&&d.blend!=unsigned(BlendMode::Translucent)&&
        d.blend!=unsigned(BlendMode::Brighten)&&d.blend!=unsigned(BlendMode::AlphaModulate)&&
        d.blend!=unsigned(BlendMode::AlphaBlend)))return;
    if(v.jetCount==~0u){
        v.jetCount=0;
        const auto& map=v.world.surfaces;
        const auto count=std::min(map.lights.size(),map.flameLights.size());
        for(size_t i=0;i<count&&v.jetCount<8;++i)if(map.flameLights[i]==utvk::jetAnchor){
            const auto* p=map.lights[i].position;
            auto& jet=v.jets[v.jetCount++];
            jet={};
            jet.anchor={p[0],p[1],p[2]};
        }
    }
    if(!v.jetCount)return;
    const auto mv=Mat4::Multiply(s.model,s.view);
    auto& lights=v.world.frameLights;
    const auto skin=v.skins.find(d.texture);
    unsigned changed=0;
    for(size_t i=0;i<n;i+=6){
        Vec3 c{};
        float u=0,w=0,power=0;
        for(size_t k=i;k<i+6;++k){
            const auto index=indexCount?indices[k]:k;
            if(index>=d.count)return;
            const auto& a=verts[index];
            c.x+=a.x;c.y+=a.y;c.z+=a.z;
            u+=a.u;w+=a.v;
            float gain=float(a.color&255u);
            if(d.blend==unsigned(BlendMode::AlphaBlend))gain*=float(a.color>>24)/255.f;
            power+=gain/(6.f*255.f);
        }
        if(power<.01f)continue;
        auto axis=[&](unsigned j){
            return (c.x*mv.m[j]+c.y*mv.m[j+4]+c.z*mv.m[j+8])/6.f+mv.m[j+12]-eye[12+j];
        };
        const float x=axis(0),y=axis(1),z=axis(2);
        auto world=[&](unsigned j){return eye[j]*x+eye[j+1]*y+eye[j+2]*z;};
        const Vec3 point{world(0),world(4),world(8)};
        unsigned nearest=v.jetCount;
        float best=150.f*150.f;
        for(unsigned j=0;j<v.jetCount;++j){
            const auto& a=v.jets[j].anchor;
            float dx=point.x-a.x,dy=point.y-a.y,dz=point.z-a.z;
            float dist=dx*dx+dy*dy;
            if(dist<best&&std::abs(dz)<950.f){best=dist;nearest=j;}
        }
        if(nearest==v.jetCount||(v.collecting&&v.jets[nearest].drawn))continue;
        // Average a 4x4 grid inside the sprite's current animation tile.
        // The small decoded atlas is optional when reflections are off.
        if(skin!=v.skins.end()&&skin->second.shape&&u>=0&&u<6&&w>=0&&w<6){
            const auto& image=skin->second;
            const unsigned width=image.shape&65535u,height=image.shape>>16;
            const unsigned col=unsigned(u*(4.f/6.f)),row=unsigned(w*(4.f/6.f));
            unsigned red=0;
            for(unsigned a=0;a<4;a++)for(unsigned b=0;b<4;b++)
                red+=image.pixels[((8*row+2*a+1)*height/32)*width+(8*col+2*b+1)*width/32]&255u;
            power*=float(red)/(16.f*44.f);
        }
        auto& jet=v.jets[nearest];
        if(!v.collecting)jet.drawn=true;
        jet.sum.x+=power*point.x;jet.sum.y+=power*point.y;jet.sum.z+=power*point.z;
        jet.weight+=power;
        ++jet.sprites;
        changed|=1u<<nearest;
    }
    for(unsigned j=0;j<v.jetCount;++j){
        auto& jet=v.jets[j];
        if(!(changed&(1u<<j))||jet.weight<.03f)continue;
        if(jet.slot==~0u){
            if(lights.size()>=64)break;
            jet.slot=unsigned(lights.size());lights.emplace_back();
        }
        auto& l=lights[jet.slot];
        const float scale=1.f/jet.weight;
        l={{jet.sum.x*scale,jet.sum.y*scale,jet.sum.z*scale},680.f,
           {1.f,.34f,.045f},1.35f*jet.weight/(jet.weight+7.f)};
        if((v.tracing||v.timing)&&(!(v.loggedEmission&128u)||v.submitted%120==0)){
            v.loggedEmission|=128u;
            diagnostic("FlameJet frame=%u sprites=%u loc=%.1f,%.1f,%.1f strength=%.2f",v.submitted,
                       jet.sprites,l.position[0],l.position[1],l.position[2],l.strength);
        }
    }
}

// NewWeaponPickups.TranslocatorCENTER uses a two-triangle bolt 14 UU
// off axis. Anchoring the light to that strip moves it inside the body
// and projects a rotating silhouette over the entire room. Use the same
// pivot and strength for the ordinary draw and the off-camera actor feed.
static void translocatorLight(View& v,const float* p,Vec3 eye,Vec3 pivot){
    if(v.traceWorld){
        auto& lights=v.world.frameLights;
        const auto duplicate=[&](const utvk::RayLight& a){
            if(a.cone[3]!=-4.f)return false;
            const float dx=pivot.x-a.position[0],dy=pivot.y-a.position[1],dz=pivot.z-a.position[2];
            return dx*dx+dy*dy+dz*dz<1.f;
        };
        if(lights.size()<64&&std::none_of(lights.begin(),lights.end(),duplicate))
            lights.push_back({{pivot.x,pivot.y,pivot.z},420.f,{.42f,.68f,1.f},.145f,{0,0,0,-4.f}});
    }
    addLight(v.world.health,p,eye.x*p[0],-eye.y*p[5],eye.z,utvk::HealthLights::translocator);
}

// One blue-white light per live beam cluster. BeamEmitter can submit its
// strip in camera space, so recover the source through the main view.
static void electricArc(View& v,const RenderState& s,const utvk::Draw& d,const utvk::Vertex* verts){
    if(!(d.surface&utvk::Draw::ElectricArc)||!d.count)return;
    const auto& p=s.proj.m;
    const auto& m=d.current.column;
    Vec3 c{};
    unsigned peak=0;
    for(unsigned i=0;i<d.count;++i){
        const auto& a=verts[i];
        c.x+=a.x;c.y+=a.y;c.z+=a.z;
        const auto rgb=a.color;
        unsigned value=std::max({rgb&255u,(rgb>>8)&255u,(rgb>>16)&255u});
        if(d.blend==unsigned(BlendMode::AlphaBlend))value=value*(rgb>>24)/255u;
        peak=std::max(peak,value);
    }
    if(!peak)return;
    auto axis=[&](int i){return (c.x*m[i]+c.y*m[i+4]+c.z*m[i+8])/d.count+m[i+12];};
    float x=axis(0),y=axis(1),z=axis(3);
    if(p[11]!=1||!p[0]||!p[5]||!(std::abs(z)<25000)||!std::isfinite(x)||!std::isfinite(y))return;
    constexpr float radius=420.f;
    const auto& eye=v.world.view.column;
    if(v.traceWorld&&eye[15]!=0){
        utvk::RayLight light{{},radius,{.42f,.68f,1.f},.725f*float(peak)/255.f};
        for(unsigned j=0;j<3;++j){
            light.position[j]=eye[4*j]*(x/p[0]-eye[12])+eye[4*j+1]*(-y/p[5]-eye[13])+
                              eye[4*j+2]*(z-eye[14]);
        }
        auto& lights=v.world.frameLights;
        for(auto& a:lights){
            if(a.radius!=radius||a.cone[3]!=0||a.color[0]!=light.color[0]||a.color[1]!=light.color[1])continue;
            float dist2=0;
            for(unsigned j=0;j<3;++j){
                const float delta=light.position[j]-a.position[j];
                dist2+=delta*delta;
            }
            if(dist2<64.f*64.f){
                a.strength=std::max(a.strength,light.strength);
                return;
            }
        }
        if(lights.size()<64)lights.push_back(light);
        if(v.tracing&&v.submitted%24==0)
            diagnostic("Arc frame=%u loc=%.1f,%.1f,%.1f strength=%.2f",v.submitted,
                       light.position[0],light.position[1],light.position[2],light.strength);
    }
    // Translucent beam cores do not write scene depth. Use the same
    // depth-aware spill as the pickup pass, also on non-ray hardware.
    if(peak>=32){
        const auto* main=v.collecting?v.world.projection.column:p;
        addLight(v.world.health,main,x*main[0]/p[0],y*main[5]/p[5],z,radius);
    }
}

// Health pickups have translucent cores. Record their centres before batching.
static void healthLight(View& v,const RenderState& s,utvk::Draw& d){
    const auto& p=s.proj.m;
    if(!d.zTest||v.history.index()!=0||p[11]!=1||!(p[14]<0)||p[0]==0||p[5]==0)return;
    const auto& m=d.current.column;
    const bool vial=(d.layers&utvk::Draw::LayerMode)==utvk::Draw::Vial;
    const bool keg=(d.surface&utvk::Draw::BlueKeg)!=0;
    const bool damage=(d.layers&utvk::Draw::LayerMode)==utvk::Draw::DoubleDamage;
    const float w=m[15],radius=damage?utvk::HealthLights::damage:keg?208.f:vial?76.f:144.f;
    if(!vial&&!keg&&!damage){
        // The +100 keg uses FinalHealthCore too. Only the thin, upright
        // cross of MidHealth has a narrow local Y extent.
        const auto* a=d.mesh?d.mesh->verts.data():v.verts.data()+d.first;
        float xmin=a->x,xmax=xmin,ymin=a->y,ymax=ymin;
        for(unsigned i=1;i<d.count;++i){
            xmin=std::min(xmin,a[i].x);xmax=std::max(xmax,a[i].x);
            ymin=std::min(ymin,a[i].y);ymax=std::max(ymax,a[i].y);
        }
        if(ymax-ymin>=(xmax-xmin)*.3f)return;
        d.surface|=utvk::Draw::MidHealth;
    }
    addPickupLight(v,p,{m[12]/p[0],-m[13]/p[5],w},radius);
    if(v.submitted%24==0&&v.tracing)
        diagnostic("Health %s frame=%u loc=%.1f,%.1f,%.1f depth=%.1f radius=%.1f",
                   damage?"damage":keg?"keg":vial?"vial":"pack",v.submitted,s.model.m[12],s.model.m[13],s.model.m[14],w,radius);
}
static void rasterState(View& v,const RenderState& s,utvk::Draw& d,bool pose,bool persp){
    const auto& m=s.material;
    d.x=s.viewport.x;d.y=s.viewport.y;d.w=s.viewport.w;d.h=s.viewport.h;
    d.blend=unsigned(m.blendMode);d.zWrite=m.zWrite;d.zTest=m.zTest;
    if(!d.target&&!pose){d.clearDepth=v.pendingDepth;v.pendingDepth=false;d.depth=v.depth;}
    if(!d.target&&!pose&&v.pendingColor){
        d.clearColor=true;d.clearRGBA=v.clearRGBA;v.pendingColor=false;
    }
    // UE2 uses the Vulkan comparison and stencil-op order, numbered from 1.
    const auto& st=s.stencil;
    d.compare=unsigned(std::clamp(st.compareFunc,1,8)-1);
    d.failOp=unsigned(std::clamp(st.failOp,1,8)-1);
    d.zFailOp=unsigned(std::clamp(st.zFailOp,1,8)-1);
    d.passOp=unsigned(std::clamp(st.passOp,1,8)-1);
    // UE2 uses bitwise complements like ~1u for the sky portal. Pass
    // only the bits represented by the S8 attachment to the driver.
    d.stencilRef=st.ref&255;d.stencilMask=st.mask&255;d.stencilWrite=st.writeMask&255;
    if(!d.target&&!pose){d.clearStencil=v.pendingStencil;v.pendingStencil=false;d.stencilClear=v.stencilClear&255;}
    d.cull=m.twoSided||!persp?2:s.cullMode;d.ui=!persp||(!d.target&&v.foreground);
}
static void drawFog(utvk::Draw& d,const FogDesc& fog){
    if(fog.enabled&&fog.end>fog.start&&std::isfinite(fog.start)&&std::isfinite(fog.end)){
        auto channel=[](float f){return uint32_t(std::clamp(f,0.f,1.f)*255.f+.5f);};
        const auto rgb=channel(fog.color.r)|(channel(fog.color.g)<<8)|(channel(fog.color.b)<<16);
        d.fog={fog.start,1.f/(fog.end-fog.start),float(rgb),float(d.blend)};
        d.surface|=utvk::Draw::DistanceFog;
    }
}
static Color4f drawTint(const MaterialDesc& m,const TexStageDesc& base){
    auto tint=m.useConstantColor?m.constantColor:Color4f{};
    if(base.hasConstColor)tint=base.constColor;
    if(m.hasColorMod){
        tint.r*=m.colorModTint.r;tint.g*=m.colorModTint.g;tint.b*=m.colorModTint.b;tint.a*=m.colorModTint.a;
    }
    return tint;
}
static uint32_t tintedColor(const Color4f& tint,const Color4f& global,float r,float g,float b,uint32_t a){
#if defined(_M_X64) || defined(__SSE2__)
    // Keep both multiplication steps in UE order. Round half up before
    // narrowing, independently of the caller's integer rounding mode.
    static_assert(sizeof(Color4f)==16&&offsetof(Color4f,a)==12);
    __m128 t,h;
    memcpy(&t,&tint,16);memcpy(&h,&global,16);
    const auto src=_mm_setr_ps(r,g,b,float(a));
    const auto rgb=_mm_mul_ps(_mm_mul_ps(src,t),h);
    const auto sat=_mm_max_ps(_mm_setzero_ps(),_mm_min_ps(_mm_set1_ps(255.f),rgb));
    const auto i=_mm_cvttps_epi32(_mm_add_ps(sat,_mm_set1_ps(.5f)));
    const auto lo=_mm_packs_epi32(i,i);
    return uint32_t(_mm_cvtsi128_si32(_mm_packus_epi16(lo,lo)));
#else
    auto channel=[](float f){return uint32_t(std::clamp(f,0.f,255.f)+.5f);};
    return channel(r*tint.r*global.r)|(channel(g*tint.g*global.g)<<8)|
           (channel(b*tint.b*global.b)<<16)|(channel(a*tint.a*global.a)<<24);
#endif
}
// Check the final UVs and the transformed height on both freshly decoded
// and cached streams. A vertical billboard or a larger mesh using the same
// mask is not a floor decal.
static bool contactQuad(const utvk::Draw& d,const utvk::Vertex* verts,const uint32_t* indices,
                        const Mat4& model){
    if((d.indexCount?d.indexCount:d.count)!=6||(d.indexCount&&!indices))return false;
    unsigned corners=0;
    float z=0;
    for(unsigned i=0;i<6;++i){
        const auto index=d.indexCount?indices[i]:i;
        if(index>=d.count)return false;
        const auto& v=verts[index];
        const float h=v.x*model.m[2]+v.y*model.m[6]+v.z*model.m[10];
        if(!i)z=h;
        if(!(fabsf(h-z)<.001f))return false;
        const unsigned u=v.u>.5f,t=v.v>.5f;
        if(!(fabsf(v.u-float(u))<.001f&&fabsf(v.v-float(t))<.001f))return false;
        corners|=1u<<(u+2*t);
    }
    return corners==15u;
}
void writeTriangles(UrGLBackend& b,const GeoVertex* vertices,size_t count,bool hasColor,bool hasUV1,
                    const uint32_t* indices=nullptr,size_t indexCount=0,
                    PreparedBatch* prepared=nullptr){
    auto& v=view(b);auto& s=b.State();auto& m=s.material;
    View::Measure measure(v,prepared?v.cpu.cached:v.cpu.decoded);
    if(!v.active||!v.renderer||!count||v.verts.size()+v.memory.retainedVerts+count>8000000||
       v.indices.size()+v.memory.retainedIndices+indexCount>24000000)return;
    // LoadRayLevel runs after BeginFrame. Target clears can precede
    // the first actual draw without appending any vertices.
    if(v.verts.empty()&&!v.memory.retainedVerts&&!v.traceWorld&&v.reflections&&!v.world.surfaces.mirrors.empty())
        v.traceWorld=v.needCamera=true;
    // A common UE2 weapon combiner has the environment term in slot 0
    // and the diffuse skin in slot 1. Keep the 2D skin if the other input
    // is a cube map, a constant or an unsupported texture expression.
    const auto& first=m.stages[0];
    const auto& second=m.stages[1];
    const bool shader=m.mode==MaterialMode::Shader;
    const bool missing=!first.isValid||first.isCubemap;
    const auto& base=missing&&m.mode==MaterialMode::Combiner&&second.isValid&&!second.isCubemap
        ?second:missing&&shader&&m.stages[4].isValid&&!m.stages[4].isCubemap&&(m.legacySlotMask&16)
        ?m.stages[4]:first;
    const auto& tm=base.texMatrix.m;
    const int uv=base.coordSource>=0&&base.coordSource<8?base.coordSource:0;
    auto vp=Mat4::Multiply(s.view,s.proj);
    bool persp=fabsf(s.proj.m[15])<.001f;
    // MirrorPoses calls Canvas.DrawActor inside POSE. That call can first
    // flush queued screen-space glyphs (the active button or list rows).
    // Keep that Canvas batch, including indices and any earlier clears.
    const bool pose=v.collecting&&(persp||s.offscreenTarget||s.renderTargetCacheId);
    if(!pose&&persp&&!s.offscreenTarget&&(!v.foundView||v.pendingDepth)){
        // The first-person model clears depth with its own narrow FOV. Keep
        // this last pass out of the depth scene used by ray queries and DLSS.
        v.foreground=v.foundView&&fabsf(s.proj.m[0])>1.10f*v.sceneFocal;
        if(!v.foreground){
            if(!v.needCamera&&!v.foundView){
                memcpy(v.world.projection.column,s.proj.m,sizeof(s.proj.m));
                memcpy(v.world.view.column,s.view.m,sizeof(s.view.m));
            }
            v.foundView=true;v.sceneFocal=fabsf(s.proj.m[0]);
        }
    }
    utvk::Draw d{};
    d.current=clip(s.model,vp);
    const auto* previous=pose?nullptr:v.history.previous(s,vp,v.foreground);
    if(v.world.surfaces.skyValid&&!pose&&persp&&!v.foreground&&!s.offscreenTarget&&!s.renderTargetCacheId)
        v.skyViews.observe(v.history.index(),s,count);
    d.previous=previous?clip(s.model,*previous):d.current;
    const TerrainLayer terrain(s);
    const bool trackVertices=!s.offscreenTarget&&!terrain.active&&s.streams.streamCount&&
        (!s.streams.streams[0].cacheId||(s.useDynamicLighting&&!s.useStaticLighting));
    d.first=uint32_t(v.verts.size());d.count=uint32_t(count);
    if(indexCount&&!pose){
        d.indexCount=uint32_t(indexCount);
        // Keep small singletons mergeable. A repeated local part has
        // multiple cache owners and can use the rigid instance stream too.
        if(prepared&&!trackVertices&&(prepared->sharedCover||
           (prepared->globalColor==s.globalColor&&(count>=128||prepared->mesh.use_count()>1)))){
            d.first=0;d.mesh=prepared->mesh;
            v.memory.retainedVerts+=count;
        }
        if(d.mesh&&prepared->terrainIndices){
            d.terrainIndices=prepared->terrainIndices;
            v.memory.retainedIndices+=indexCount;
        }else if(d.mesh&&!d.mesh->indices.empty())v.memory.retainedIndices+=indexCount;
        else{
            d.firstIndex=uint32_t(v.indices.size());
            v.indices.insert(v.indices.end(),indices,indices+indexCount);
        }
    }
    d.target=s.renderTargetCacheId;
    d.texture=base.isValid?base.texCacheId:0;
    d.lightmap=hasUV1&&!terrain.active?s.lightmapCacheId:0;
    if(m.emissiveOverride&&!terrain.active&&persp&&!s.offscreenTarget)d.lightmap=0;
    const ProjectorLayer projector(s,d);
    rasterState(v,s,d,pose,persp);
    auto global=Color4f::FromBGRA(s.globalColor);
    auto tint=drawTint(m,base);
    const TexStageDesc* layer=nullptr;
    if(shader){
        // A diffuse combiner may multiply a scrolling texture by a fixed
        // colour, or blend two diffuse maps using the first one's alpha.
        const int node=m.diffuseExprRef-kExprNodeBase;
        if(node>=0&&node<m.numCombineNodes){
            const auto& r=m.combineNodes[node];
            const int constant=r.arg1==0?r.arg2:r.arg2==0?r.arg1:-1;
            if(r.op==CombineOp::Multiply&&constant>=kExprConstBase&&
               constant<kExprConstBase+int(kMaxExtraConstColors)){
                auto factor=m.extraConstColors[constant-kExprConstBase];
                float multiplier=r.modulate4X?4.f:r.modulate2X?2.f:1.f;
                tint.r*=factor.r*multiplier;tint.g*=factor.g*multiplier;tint.b*=factor.b*multiplier;
            }
            const bool bitmapMask=r.mask==0||(r.mask>0&&r.mask<int(kMaxTexStages)&&
                m.stages[r.mask].isValid&&m.stages[r.mask].texCacheId==d.texture);
            if(r.op==CombineOp::AlphaBlendWithMask&&r.arg1==0&&(bitmapMask||r.mask==kExprVertexColor)&&
               r.arg2>0&&r.arg2<int(kMaxTexStages)&&!d.lightmap&&m.stages[r.arg2].isValid&&
               !m.stages[r.arg2].isCubemap){
                layer=&m.stages[r.arg2];
                d.layers|=utvk::Draw::MaskedDiffuse;
                if(r.invertMask)d.layers|=utvk::Draw::InvertMask;
                if(r.mask==kExprVertexColor)d.surface|=utvk::Draw::VertexMask;
                if(bitmapMask&&r.invertMask&&(m.legacySlotMask&48)==48&&m.stages[4].isValid&&m.stages[5].isValid&&
                   m.stages[4].texCacheId==d.texture&&m.stages[5].texCacheId==d.texture)
                    d.surface|=utvk::Draw::GlowMask;
            }
        }
        if(m.legacySlotMask&2){
            if(second.hasConstColor){
                d.layers|=utvk::Draw::ConstantAlpha;
                tint.a*=second.constColor.a;
            }else if(second.isValid&&!second.isCubemap&&second.texCacheId!=d.texture){
                d.layers|=utvk::Draw::TextureAlpha;d.opacity=second.texCacheId;
            }
        }
    }
    SurfaceLayers surface;
    if(!pose&&persp&&!layer&&!projector.active&&!terrain.active){
        bool crt=false,bakedFloor=false,hull=false;
        if(!s.offscreenTarget&&((shader&&m.stages[3].isValid)||m.mode==MaterialMode::Combiner)){
            const auto bitmap=v.memory.texture.find(d.texture);
            crt=bitmap!=v.memory.texture.end()&&bitmap->second.crt;
            bakedFloor=bitmap!=v.memory.texture.end()&&bitmap->second.bakedFloor;
            if(shader&&m.stages[2].isCubemap&&m.stages[3].isValid){
                const auto spec=v.memory.texture.find(m.stages[3].texCacheId);
                if(spec!=v.memory.texture.end()){
                    hull=m.diffuseExprRef>=0&&spec->second.hyperblast;
                    if(spec->second.iceMask&&!d.blend&&!d.ui&&!d.layers&&!d.target&&
                       !m.stages[3].isCubemap&&m.stages[3].texCacheId!=d.texture){
                        d.specular=m.stages[3].texCacheId;
                        d.surface|=utvk::Draw::IceMaterial;
                    }
                }
            }
        }
        surface.bind(m,d,crt,bakedFloor,hull);
    }
    if(v.water&&persp&&!pose&&!d.ui&&!d.target&&!s.offscreenTarget&&d.zTest&&!terrain.active&&
       projector.active==bool(v.water->flags&utvk::Draw::PoolCaustics)&&
       (projector.active||std::any_of(v.water->origins.begin(),v.water->origins.end(),[&](Vec3 p){
           return std::abs(s.model.m[12]-p.x)<1.f&&std::abs(s.model.m[13]-p.y)<1.f&&std::abs(s.model.m[14]-p.z)<1.f;
       }))){
        const unsigned flags=v.water->flags;
        if((flags&utvk::Draw::IceMaterial)&&!(flags&utvk::Draw::RiverWater)&&
           shader&&d.layers==utvk::Draw::TextureAlpha&&m.stages[2].isValid&&m.stages[2].isCubemap){
            // cp_watertest1 uses separate diffuse, opacity and camera-space
            // environment inputs. Keep its original specular texture available
            // for the wave detail and for the non-ray-traced path.
            surface.env=&m.stages[2];
            d.specular=surface.env->texCacheId;
            d.layers|=utvk::Draw::IcePool;
        }
        if((flags&utvk::Draw::IceMaterial)&&m.mode==MaterialMode::Combiner&&
           m.combineOp==CombineOp::AlphaBlendWithMask&&second.isValid&&!second.isCubemap){
            surface.a=surface.b=&second;
            d.opacity=second.texCacheId;
            d.layers=utvk::Draw::TwinFlow;
        }
        if(flags&(utvk::Draw::SewerWater|utvk::Draw::IceMaterial)){
            d.surface|=flags;
            if(projector.active)d.staticProjector=false;
            else{
                d.blend=unsigned(BlendMode::AlphaBlend);
                // The deep, opaque Glacier reservoir is drawn before the
                // distant sky. Preserve depth so the sky cannot fill it.
                d.zWrite=(flags&utvk::Draw::IceMaterial)&&(flags&utvk::Draw::RiverWater);
            }
        }
        if(!_wcsicmp(v.water->name.c_str(),L"FaceWaterShader"))surface.oasis(m,d);
        if(v.reflections){
            d.surface|=flags;
            d.environment=true;
            // MotionPool's 42 x 38 fluid grid uses the same shader as a
            // BSP panel. Only the registered, translucent sheet is water.
            if(flags==utvk::Draw::ReflectWater&&d.count==42*38&&
               d.layers==(utvk::Draw::TextureAlpha|utvk::Draw::MaskedDiffuse)&&
               !_wcsicmp(v.water->name.c_str(),L"SC_WaterShader1"))
                d.surface|=utvk::Draw::ShallowWater;
            // Caustics belong below the pool, before the translucent
            // surface. Do not replay them as bullet holes after DLSS.
            if(projector.active)d.staticProjector=false;
        }
        const unsigned traceBit=flags==utvk::Draw::ReflectWater?flags:flags&~utvk::Draw::ReflectWater;
        if((v.tracing||v.timing)&&!(v.loggedWater&traceBit)){
            v.loggedWater|=traceBit;
            diagnostic("Water frame=%u flags=%x rt=%d loc=%.1f,%.1f,%.1f blend=%u layers=%u zWrite=%d cull=%u count=%u bitmap=%llu opacity=%llu",
                       v.submitted,flags,int(v.reflections),s.model.m[12],s.model.m[13],s.model.m[14],
                       d.blend,d.layers,int(d.zWrite),d.cull,d.count,d.texture,d.opacity);
        }
    }
    using W=utvk::WeaponFinish;
    using D=utvk::Draw;
    if(v.weapon!=W::None&&persp&&!d.target&&!s.offscreenTarget&&!terrain.active&&
       d.zTest&&d.texture&&!projector.active&&!m.softParticle){
        // The ONS ammunition meshes and AVRiL rocket reuse the weapon
        // atlas. Exclude their stock sections (ONSWeapons-SM/VMWeaponsSM).
        const auto n=indexCount?indexCount:count;
        const bool ammo=(!d.ui||pose)&&((v.weapon==W::MineLayer&&n==684*3)||
            (v.weapon==W::GrenadeLauncher&&n==282*3)||(v.weapon==W::AVRiL&&(n==148*3||n==120*3)));
        if(v.weapon>=W::ShockCell){
            // Exact opaque stock sections, shared across every map. An
            // unrelated draw reusing the atlas cannot light its own housing.
            if((!d.ui||pose)&&!d.blend){
                using A=utvk::AmmoMask;
                if(v.weapon==W::RocketCell&&n==258*3)d.ammo=A::Rocket;
                if(v.weapon==W::FlakCell&&n==260*3)d.ammo=A::Flak;
                if(v.weapon==W::LinkCell&&n==204*3)d.ammo=A::Link;
                if(v.weapon==W::ShockCell&&n==290*3)d.ammo=A::Shock;
            }
        }else if(v.weapon==W::LightningDisplay||v.weapon==W::LightningSight){
            if(d.ui&&!pose){
                if(first.isCubemap)d.surface|=D::QuarterReflection;
                d.surface|=D::LightningDisplay;
                surface.emissive=true;
                // Only the first-person main screen receives the view ray.
                // The smaller status panel stays a backlit readout.
                if(v.weapon==W::LightningSight&&!first.isCubemap)d.environment=true;
                if(!first.isCubemap&&m.mode==MaterialMode::Combiner&&
                   m.combineOp==CombineOp::AlphaBlendWithMask&&second.isValid&&
                   second.texCacheId==m.stages[2].texCacheId&&!d.layers&&!d.lightmap){
                    layer=&second;
                    d.layers|=D::MaskedDiffuse;
                }
            }
        }else if(!ammo&&v.weapon!=W::TransCore){
            const bool glass=v.weapon==W::ShockGlass||v.weapon==W::Glass||v.weapon==W::BioGlass;
            if(glass||!d.blend){
                // A plain pickup or attachment bitmap has no cube input.
                // Give it the same environment ray and scaling as the
                // weapon overlay, including mirror-only DrawActor poses.
                d.environment=true;
                d.surface|=D::HalfReflection;
                const bool shock=v.weapon==W::Shock||v.weapon==W::ShockGlass;
                if(v.weapon==W::Reduced||glass||shock||v.weapon==W::BioMetal||v.weapon==W::AVRiL||v.weapon==W::GrenadeLauncher)
                    d.surface|=D::QuarterReflection;
                if(v.weapon==W::BioMetal||v.weapon==W::BioGlass)d.surface|=D::Reflection50;
                if(shock||v.weapon==W::Satin||v.weapon==W::SniperLens||v.weapon==W::MineLayer)d.surface|=D::Reflection67;
                if(v.weapon==W::Redeemer)d.surface|=D::Reflection20;
                if(!glass){
                    d.surface|=D::WeaponMetal;
                    if(v.weapon==W::SniperLens&&d.ui&&!pose)d.surface|=D::SniperLens;
                    if(d.layers==D::AlbedoSpecular)d.layers=0;
                }
            }
        }
    }
    using E=utvk::Emission;
    E emission=E::None;
    bool fern=false;
    if(persp&&!d.target&&!pose&&!s.offscreenTarget&&!terrain.active&&d.texture){
        const auto tex=v.memory.texture.find(d.texture);
        if(tex!=v.memory.texture.end()){
            if(!d.ui&&!d.blend&&!projector.active&&!d.layers&&v.weapon==W::None)
                d.finish=tex->second.finish;
            // Opaque varnish and enamel reflect 3.5%, polished stone 7%.
            const auto glass=tex->second.glass;
            if((glass==Block::Laminate||glass==Block::Polished)&&!d.ui&&!d.blend&&!projector.active){
                d.environment=true;
                d.surface|=D::HalfReflection|D::Reflection20;
                if(glass==Block::Laminate)d.surface|=D::QuarterReflection;
            }
            if(tex->second.glass==Block::Magnifier&&!d.ui&&!projector.active){
                d.environment=true;
                d.surface|=D::Magnifier;
            }
            // The moving shaft is 256 units long in local +X. Use its
            // live transform for both the RT cone and the tiled light, so
            // the spot lands directly under the moving head in either mode.
            if(tex->second.glass==Block::StageBeam&&!d.ui&&!projector.active&&v.foundView){
                const auto& t=s.model.m;
                const float length=sqrtf(t[0]*t[0]+t[1]*t[1]+t[2]*t[2]);
                const unsigned slot=tint.r>tint.b?(tint.g>tint.b?1:0):(tint.g>tint.r?3:2);
                if(length>.1f&&length<4.f&&!(v.stageMask&(1u<<slot))){
                    const Vec3 axis{t[0]/length,t[1]/length,t[2]/length};
                    const Vec3 centre{t[12],t[13],t[14]};
                    const Vec3 colour{tint.r*tint.r,tint.g*tint.g,tint.b*tint.b};
                    const float power=std::clamp(tint.a,.5f,1.f);
                    if(addCone(v,centre,axis,length*448.f,.981f,colour,4.f*power,-5.f-slot-.5f*power)){
                        ++v.stageCount;
                        v.stageMask|=1u<<slot;
                    }
                }
            }
            if(tex->second.glass==Block::StageLED&&!d.ui&&!projector.active)
                d.surface|=D::StageLED;
            emission=v.weapon==W::TransCore?E::Arc:tex->second.emission;
            fern=tex->second.fern&&shader&&first.isValid&&!projector.active&&
                 second.isValid&&second.texCacheId==d.texture;
        }
        if(projector.active!=(emission==E::Splat))emission=E::None;
        switch(emission){
        case E::Damage:
            // PickupSkins.Shaders.UdamShader multiplies Panskin by the
            // authored violet constant. Use Dam_Env's camera-space UVs
            // for both its opacity and its separate additive highlight.
            if(shader&&!d.ui&&d.zTest&&d.layers==utvk::Draw::TextureAlpha&&
               d.blend==unsigned(BlendMode::AlphaBlend)&&second.coordSource==11&&
               m.stages[2].isValid&&m.stages[2].texCacheId==d.opacity){
                surface.env=&second;
                surface.emissive=true;
                d.layers=utvk::Draw::DoubleDamage;
                d.blend=unsigned(BlendMode::Premultiplied);
            }
            break;
        case E::Arc:
            if(!d.ui&&d.zTest&&!d.x&&!d.y&&d.w==s.mainViewport.w&&d.h==s.mainViewport.h&&
               (d.blend==unsigned(BlendMode::Translucent)||d.blend==unsigned(BlendMode::Additive)||
                d.blend==unsigned(BlendMode::AlphaBlend))&&
               (v.history.index()==0||!memcmp(s.view.m,Mat4::Identity().m,sizeof(s.view.m))))
                d.surface|=utvk::Draw::ElectricArc;
            break;
        case E::Keg:
            if(!d.ui&&d.zTest&&!d.x&&!d.y&&d.w==s.mainViewport.w&&d.h==s.mainViewport.h)
                d.surface|=utvk::Draw::BlueKeg;
            break;
        case E::Lamp:
            d.surface|=utvk::Draw::WarmLamp;
            surface.emissive=true;
            break;
        case E::Plasma:
            // PowerPulseShader adds two independently animated copies of
            // LinkPowerGreen. The spare lightmap UVs carry the second one.
            if(!layer&&!d.layers&&!d.lightmap){
                layer=second.isValid&&second.texCacheId==d.texture?&second:&base;
                d.surface|=utvk::Draw::GreenPlasma;
                surface.emissive=true;
            }
            break;
        case E::BioTank:
            if(d.ui){
                // BioRifle_1st always submits the liquid, even behind the
                // closed piston. Its local width stays 13.17 units while
                // the length grows from 4.96 at rest to over 15 on charge.
                // The short recoil and the tilted bring-up pose are empty.
                auto filled=[&](const auto* pts){
                    float x0=pts->x,x1=x0,y0=pts->y,y1=y0;
                    for(size_t i=1;i<count;++i){
                        x0=std::min(x0,pts[i].x);x1=std::max(x1,pts[i].x);
                        y0=std::min(y0,pts[i].y);y1=std::max(y1,pts[i].y);
                    }
                    return x1-x0>6.f&&fabsf(y1-y0-13.17f)<.2f;
                };
                if(!(prepared?filled(prepared->mesh->verts.data()):filled(vertices))){
                    emission=E::None;
                    break;
                }
            }else{
                // Only BioAmmoPickup has this section of BRPickupC.
                // BioRiflePickup and the attachment are metal and glass.
                auto canister=[&](const auto* pts){
                    float bottom=pts->z,top=bottom;
                    for(size_t i=1;i<count;++i){
                        bottom=std::min(bottom,pts[i].z);
                        top=std::max(top,pts[i].z);
                    }
                    return fabsf(bottom-6.7f)<.2f&&fabsf(top-19.7f)<.2f;
                };
                if(!d.zTest||!(prepared?canister(prepared->mesh->verts.data()):canister(vertices))){
                    emission=E::None;
                    break;
                }
                d.surface|=D::BioAmmo;
                d.ammo=utvk::AmmoMask::Bio;
            }
            d.surface|=utvk::Draw::BioTank;
            [[fallthrough]];
        case E::Liquid:
            d.surface|=utvk::Draw::GreenLiquid;
            surface.emissive=true;
            break;
        case E::Beam: case E::Particle:
            d.surface|=utvk::Draw::GreenParticle;
            break;
        case E::Splat:d.surface|=utvk::Draw::GreenDecal;break;
        case E::Shield:
            // The energy field can cover the entire view. Light nearby
            // receivers without amplifying its translucent overlay.
            break;
        default:break;
        }
    }
    if(persp&&!d.ui&&!d.target&&!pose&&!projector.active){
        // Only trace fragments of glass that UE2 still draws. This also
        // follows the curved table legs and disappears when glass breaks.
        if(d.blend&&d.texture&&(d.blend==unsigned(BlendMode::AlphaBlend)||m.twoSided)){
            const auto it=v.memory.texture.find(d.texture);
            const auto glass=it==v.memory.texture.end()?Block::None:it->second.glass;
            if(glass==Block::Tank&&m.twoSided&&d.zTest&&!d.zWrite){
                // A closed glass cylinder. Split the coverage between
                // both interfaces and keep the animated scene inside.
                d.environment=true;
                d.blend=unsigned(BlendMode::AlphaBlend);
                d.surface|=utvk::Draw::ReflectGlass|utvk::Draw::TankGlass;
            }else if(!d.environment&&d.blend==unsigned(BlendMode::AlphaBlend)&&glass==Block::Rankin){
                // A single two-sided sheet, including the swinging mover.
                // Its opacity also separates the glass from the grid.
                if(shader&&m.twoSided&&d.zTest&&!d.zWrite&&!d.layers&&
                   second.isValid&&second.texCacheId==d.texture){
                    d.environment=true;
                    d.layers=utvk::Draw::RankinPane;
                }
            }else if(!d.environment&&d.blend==unsigned(BlendMode::AlphaBlend)&&(glass==Block::Clear||glass==Block::Window)){
                d.environment=true;
                d.surface|=utvk::Draw::ReflectGlass;
                if(it->second.glass==Block::Window)d.surface|=utvk::Draw::PaydorWindow;
                if(d.cull==2)d.surface|=utvk::Draw::GlassShell;
            }
        }
        if(m.emissiveOverride){
            surface.emissive=true;
            if(m.emissiveScale>1.f&&!d.blend)d.surface|=utvk::Draw::HotSurface;
        }
        drawFog(d,s.fog);
    }
    if(d.layers&utvk::Draw::LayerMode)d.firstLayer=uint32_t(v.layerVerts.size());
    uint32_t radiance=0;
    if(surface.env&&surface.env->isCubemap&&surface.emissive&&
       (d.layers&utvk::Draw::LayerMode)!=utvk::Draw::AddSpecMask){
        const auto tex=v.memory.texture.find(surface.env->texCacheId);
        if(tex!=v.memory.texture.end())radiance=tex->second.tint;
    }
    const bool lit2x=!m.unlit&&!surface.emissive&&s.modulateLighting2X;
    float gain=lit2x&&(s.useDynamicLighting||s.useStaticLighting||d.lightmap)?2.f:1.f;
    // ColorModifier is its own modulation stage, after diffuse lighting.
    // Match the material adapter's second RGB-only 2x operation.
    if(lit2x&&m.modulateLighting2X&&m.hasColorMod&&!projector.active&&!d.ui)gain*=2.f;
    float alphaRef=m.alphaTest?m.alphaRef/255.f:-1.f;
    d.opaqueCoverage=!m.alphaTest&&!projector.active&&d.zWrite&&d.zTest&&!d.blend&&!d.ui&&!d.target;
    // Terrain decoration batches carry half-range lighting in the global
    // RGB and distance fade in its alpha. Keep the cutout on the bitmap:
    // testing faded alpha against a fixed threshold loses the far half of
    // the fade range. Static foliage with vertex lighting is a separate pass.
    // AbFernA/B in TerrainInfo.DecoLayers use the same bitmap in both
    // diffuse and opacity, unlike the grass in the self-illumination slot.
    const bool cutout=m.twoSided&&m.alphaTest&&!d.ui&&!d.target&&!d.layers&&!d.lightmap;
    const bool fernCover=fern&&cutout&&(d.blend==unsigned(BlendMode::AlphaBlend)||
                                        d.blend==unsigned(BlendMode::Overwrite));
    const bool terrainCover=fernCover||(cutout&&surface.emissive&&!first.isValid&&
       d.blend==unsigned(BlendMode::AlphaBlend)&&!hasColor&&!s.useStaticLighting&&!s.useDynamicLighting);
    if(terrainCover){
        if(fernCover){
            // Some terrain samples in caves approach black (8/255).
            // Lift only the low end in the baked fallback. RTGI replaces
            // this tint with the same direct light as the ground below.
            auto fill=[](float x){return x+.12f*std::max(0.f,1.f-2.f*x);};
            global.r=fill(global.r);global.g=fill(global.g);global.b=fill(global.b);
        }
        if(!s.useDynamicLighting&&!s.useStaticLighting){
            tint.r*=2.f;tint.g*=2.f;tint.b*=2.f;
        }
        alphaRef*=global.a;
    }
    // The RTGI hit shader replaces vertex lighting with the lighting at
    // the hit. Avoid evaluating all eight UE2 lights on every posed vertex.
    const bool posedAlbedo=pose&&(v.inventory||v.vehiclePose)&&!d.blend&&!m.unlit&&!surface.emissive;
    const bool deferLights=posedAlbedo&&v.relightPoses&&d.texture;
    if(v.timing&&!prepared){
        if(terrainCover)v.decoded.cover+=count;
        if(terrain.active)v.decoded.terrain+=count;
        if(!deferLights&&!surface.emissive&&!m.unlit&&s.useDynamicLighting&&!d.lightmap)v.decoded.lit+=count;
    }
    // Terrain decorations carry their tint and distance fade per draw.
    // Preserve the original conversion order, including rounding of alpha.
    const LightDesc* activeLights[kMaxLights];
    unsigned lightCount=0;
    if(!prepared&&!deferLights&&s.useDynamicLighting&&!m.unlit&&!surface.emissive&&!d.lightmap)
        for(const auto& light:s.lights)if(light.enabled)activeLights[lightCount++]=&light;
    const bool evaluateLights=lightCount!=0;
    const bool uniform=deferLights||(!hasColor&&!evaluateLights&&!(d.surface&utvk::Draw::VertexMask));
    const bool copyColor=hasColor&&(m.useVertexColor||s.useStaticLighting)&&
        !s.useDynamicLighting&&!surface.emissive&&!projector.active&&
        !(d.layers&(utvk::Draw::ConstantAlpha|utvk::Draw::TextureAlpha))&&
        s.globalColor==0xffffffffu&&tint.r==1&&tint.g==1&&tint.b==1&&tint.a==1;
    auto applyTint=[&](float r,float g,float b,uint32_t a){
        return tintedColor(tint,global,r,g,b,a);
    };
    const bool ambient=s.useDynamicLighting&&!m.unlit&&!surface.emissive&&!d.lightmap&&!projector.active;
    uint32_t uniformColor=deferLights?0xffffffffu:!uniform?0:ambient?
        applyTint(255*s.ambientLight.r,255*s.ambientLight.g,255*s.ambientLight.b,255):applyTint(255,255,255,255);
    if(d.mesh&&prepared->sharedCover){
        d.coverInstance=true;
        d.coverColor=uniformColor;
        d.coverAlpha=alphaRef;
    }
    if(deferLights&&v.vehiclePose){
        // The reflection pass samples the actual skin. A GI ray hitting
        // an unseen underside only has this vertex colour, so use the
        // diffuse mip average instead of bouncing full white into the road.
        const auto tex=v.memory.texture.find(d.texture);
        uniformColor=0xff000000u|(tex==v.memory.texture.end()?0x777777u:tex->second.tint);
    }
#if defined(_M_X64) || defined(__SSE2__)
    Color4f lit[4];
    uint32_t normals[4];
#endif
    auto vertexColor=[&](const GeoVertex& g,size_t i){
        if(uniform)return uniformColor;
        if(copyColor)return g.color;
        auto c=(hasColor&&(m.useVertexColor||s.useStaticLighting))?g.color:0xffffffffu;
        float red=float(c&255),green=float((c>>8)&255),blue=float((c>>16)&255);
        if(surface.emissive)red=green=blue=255;
        else if(!m.unlit&&s.useDynamicLighting&&!d.lightmap){
            auto light=s.ambientLight;
            if(evaluateLights){
#if defined(_M_X64) || defined(__SSE2__)
                if((i|size_t(3))<count){
                    if(!(i&3))vertexLighting4(s,&g,activeLights,lightCount,lit);
                    light=lit[i&3];
                }else
#endif
                light=vertexLighting(s,g,activeLights,lightCount);
            }
            // No diffuse stream means no baked light contribution.
            if(!hasColor||!s.useStaticLighting)red=green=blue=0;
            red+=255*light.r;green+=255*light.g;blue+=255*light.b;
        }
        // Projector diffuse RGB is unrelated to the underlying surface's
        // lighting. Static projector streams may still specify vertex fade.
        if(projector.active){
            red=green=blue=255;
            if(!m.useVertexColor)c|=0xff000000u;
        }
        if(d.surface&utvk::Draw::VertexMask)c=(c&0xffffffu)|(g.color&0xff000000u);
        else if(d.layers&(utvk::Draw::ConstantAlpha|utvk::Draw::TextureAlpha))c|=0xff000000u;
        return applyTint(red,green,blue,c>>24);
    };
    const auto& model=s.model.m;
    auto worldAxis=[&](int axis){
        const auto* r=model+axis*4;
        const float scale=1.f/std::max(1.e-14f,r[0]*r[0]+r[1]*r[1]+r[2]*r[2]);
        return Vec3{r[0]*scale,r[1]*scale,r[2]*scale};
    };
    const auto nx=worldAxis(0),ny=worldAxis(1),nz=worldAxis(2);
    if(prepared){
        if(!d.mesh){
            v.verts.insert(v.verts.end(),prepared->mesh->verts.begin(),prepared->mesh->verts.end());
            // Only ground cover permits a changed global colour on a hit.
            // Update both values together without replacing the cached mesh.
            if(prepared->globalColor!=s.globalColor){
                for(auto it=v.verts.begin()+d.first;it!=v.verts.end();++it){
                    it->color=uniformColor;it->alphaRef=alphaRef;
                }
            }
        }
        v.memory.reused+=count;
    }else for(size_t i=0;i<count;++i){
        const auto& g=vertices[i];
        const auto color=vertexColor(g,i);
        float x=g.uv[uv][0],y=g.uv[uv][1];
        // UT2004 feeds the homogeneous component in slot 2 for 2D TexMatrix.
        int bias=base.texCoordCount==2?8:12;
        float u=x*tm[0]+y*tm[4]+tm[bias],vv=x*tm[1]+y*tm[5]+tm[bias+1];
        v.verts.push_back({g.x,g.y,g.z,u,vv,color,g.uv[1][0],g.uv[1][1],gain,alphaRef});
        if(persp&&!pose&&!projector.active&&!s.offscreenTarget){
#if defined(_M_X64) || defined(__SSE2__)
            if(evaluateLights&&(i|size_t(3))<count){
                if(!(i&3))worldNormals4(&g,nx,ny,nz,normals);
                memcpy(v.verts.back().worldNormal,normals+(i&3),4);
            }else
#endif
                worldNormal(g,nx,ny,nz,v.verts.back().worldNormal);
        }
        if(terrainCover)v.verts.back().worldNormal[3]=127;
        if(terrain.active)terrain.map(g,v.verts.back());
        if(projector.active)projector.map(g,v.verts.back());
        if(d.layers&utvk::Draw::LayerMode){
            auto out=surface.map(s,g);
            if((d.layers&utvk::Draw::LayerMode)==utvk::Draw::ProjectorMask){
                out.a[0]=g.uv[0][0];
                out.a[1]=g.uv[0][1];
            }
            if((d.layers&utvk::Draw::LayerMode)==utvk::Draw::EnvGradient){
                // Preserve stable mesh UVs for VertexHistory. The unlit
                // gradient can use the spare lightmap UVs for the ray
                // atlas, while raster divides Q after interpolation.
                const auto& uv=out.reflection;
                const float q=std::isfinite(uv[2])&&fabsf(uv[2])>1.e-6f?uv[2]:1.f;
                auto& vert=v.verts.back();
                vert.u=x;vert.v=y;
                vert.lu=uv[0]/q;vert.lv=uv[1]/q;
            }
            out.b[3]=float(radiance);
            v.layerVerts.push_back(out);
        }
        if(layer){
            const auto& mat=layer->texMatrix.m;
            auto& out=v.verts.back();
            auto& tc=g.uv[layer->coordSource>=0&&layer->coordSource<8?layer->coordSource:0];
            int b=layer->texCoordCount==2?8:12;
            out.lu=tc[0]*mat[0]+tc[1]*mat[4]+mat[b];
            out.lv=tc[0]*mat[1]+tc[1]*mat[5]+mat[b+1];
        }
    }
    if(!persp&&!s.offscreenTarget&&!d.target&&v.foundView&&d.w*9>d.h*16&&
       d.w==s.mainViewport.w&&d.h==s.mainViewport.h){
        const auto tex=v.memory.texture.find(d.texture);
        if(tex!=v.memory.texture.end()&&tex->second.hud){
            const auto moved=centerHud(d,v.verts.data()+d.first,indices);
            if(v.tracing&&v.submitted%120==10)
                diagnostic("HUD %dx%d frame=%u atlas=%llu moved=%u tiles",
                           d.w,d.h,v.submitted,d.texture,moved);
        }
    }
    const auto* batchVertices=d.mesh?d.mesh->verts.data():v.verts.data()+d.first;
    if(pose&&!v.inventory&&!s.offscreenTarget&&!d.target&&d.texture){
        const auto it=v.memory.texture.find(d.texture);
        if(it!=v.memory.texture.end()){
            const auto tag=it->second.emission;
            if(tag==E::BioTank&&(indexCount?indexCount:count)==24*3&&d.zTest&&v.inventory)
                d.ammo=utvk::AmmoMask::Bio;
            if(tag==E::Spiral||tag==E::Jet||tag==E::Liquid||tag==E::Shield||tag==E::Particle||
               tag==E::Beam||tag==E::BeamRed||tag==E::BeamBlue||tag==E::BeamGold||tag==E::Lightning)
                emission=tag;
            if(tag==E::Arc&&d.zTest&&(d.blend==unsigned(BlendMode::Translucent)||
               d.blend==unsigned(BlendMode::Additive)||d.blend==unsigned(BlendMode::AlphaBlend))){
                d.surface|=utvk::Draw::ElectricArc;
                emission=tag;
            }
        }
    }
    if(d.ammo!=utvk::AmmoMask::None&&(pose||!v.history.index())){
        captureAmmo(v,s.model,d.ammo);
        const unsigned bit=1u<<(16u+unsigned(d.ammo));
        if((v.timing||v.tracing)&&!(v.loggedEmission&bit)){
            v.loggedEmission|=bit;
            diagnostic("Ammo mask %u triangles=%u pose=%d",unsigned(d.ammo),unsigned((indexCount?indexCount:count)/3),int(pose));
        }
    }
    if(emission==E::Spiral)spiralLight(v,s,d,batchVertices,indices,indexCount);
    else if(emission==E::Jet)flameJets(v,s,d,batchVertices,indices,indexCount);
    else if(emission==E::Arc){
        if(v.weapon!=W::TransCore)electricArc(v,s,d,batchVertices);
        else if((d.surface&D::ElectricArc)&&!pose&&(indexCount?indexCount:count)==6){
            const auto* p=s.proj.m;
            const auto* a=d.current.column;
            const auto* m=s.model.m;
            if(p[0]&&p[5])translocatorLight(v,p,{a[12]/p[0],-a[13]/p[5],a[15]},{m[12],m[13],m[14]});
        }
    }
    else if(emission!=E::None&&emission!=E::Lamp&&emission!=E::Keg&&emission!=E::Damage)
        weaponLight(v,s,d,emission,batchVertices);
    if(terrain.active)d.lightmap=terrain.weight;
    // ColorModifier enables alpha blending even on a solid, tinted skin.
    // In that case the usual no-Z-write rule would let later sections
    // (e.g. the cardboard lining) paint over the exterior. Only promote if
    // both the entire texture and every final vertex are fully opaque.
    if(!d.ui&&!d.target&&d.zTest&&!d.zWrite&&d.blend==unsigned(BlendMode::AlphaBlend)&&
       m.mode==MaterialMode::Simple&&m.hasColorMod&&!d.layers&&!m.alphaTest&&d.texture){
        const auto tex=v.memory.texture.find(d.texture);
        if(tex!=v.memory.texture.end()&&tex->second.opaque&&
           std::all_of(batchVertices,batchVertices+d.count,[](const auto& a){return (a.color>>24)==255;})){
            d.blend=unsigned(BlendMode::Overwrite);
            d.zWrite=true;
        }
    }
    if(persp&&!d.target&&!pose&&!projector.active){
        // Inspect every translated slot. Cubes in secondary specular and
        // combiner expressions need the same world rays as standalone cubes.
        // RockTest's cube colours the sky itself, in a separate camera.
        // It must never be replaced with a reflection of the playable map.
        if(d.layers!=D::RockSky)
            for(const auto& stage:m.stages)
                if(stage.isValid&&stage.isCubemap){d.environment=true;break;}
        v.reflectiveDraw|=d.environment&&!s.offscreenTarget;
        if(d.ui&&d.environment)d.surface|=utvk::Draw::HalfReflection;
        d.emissive=(surface.emissive||m.unlit)&&!terrainCover;
        const auto mode=d.layers&utvk::Draw::LayerMode;
        if(!d.ui&&((d.surface&utvk::Draw::BlueKeg)||mode==utvk::Draw::Vial||mode==utvk::Draw::DoubleDamage||
            (mode==utvk::Draw::EnvAddSpec&&d.blend==unsigned(BlendMode::AlphaModulate)&&
             surface.add.b>.5f&&surface.add.r==0&&surface.add.g==0)))
            healthLight(v,s,d);
        if(v.tracing||v.timing){
            if(mode>=D::TeamScreen&&mode<=D::LaserGrid){
                const unsigned tag=256u<<((mode-D::TeamScreen)>>7);
                if(!(v.loggedEmission&tag)){
                    v.loggedEmission|=tag;
                    diagnostic("Emission %s frame=%u loc=%.1f,%.1f,%.1f base=%llu layer=%llu mask=%llu blend=%u count=%u",
                               mode==D::TeamScreen?"TeamScreen":mode==D::LaserGrid?"LaserGrid":
                               mode==D::LavaRock?"LavaRock":"LavaFlow",v.submitted,model[12],model[13],model[14],
                               d.texture,d.opacity,d.specular,d.blend,d.count);
                }
            }
            const unsigned bit=emission==E::Beam?1u:emission==E::Plasma?2u:
                emission==E::BioTank?(d.ui?4u:8u):emission==E::Damage?16u:
                emission==E::Lightning?64u:(d.surface&utvk::Draw::MidHealth)?32u:0u;
            if(bit&&!(v.loggedEmission&bit)){
                v.loggedEmission|=bit;
                diagnostic("Emission %s frame=%u loc=%.1f,%.1f,%.1f layers=%u surface=%x blend=%u count=%u ui=%d zTest=%d firstLight=%.1f",
                    bit==1?"LinkBeam":bit==2?"LinkGun":bit==4?"BioRifle":bit==8?"BioAmmo":
                    bit==16?"DoubleDamage":bit==64?"Lightning":"MidHealth",v.submitted,model[12],model[13],model[14],
                    d.layers,d.surface,d.blend,d.count,int(d.ui),int(d.zTest),v.world.health.sources[0].radius);
            }
        }
        bool groundFade=false;
        if(d.blend==unsigned(BlendMode::AlphaBlend)&&!d.ui){
            const auto bitmap=v.memory.texture.find(d.texture);
            d.bakedShadow=bitmap!=v.memory.texture.end()&&bitmap->second.bakedShadow;
            // bUnlit on a static mesh switches off both UE lighting streams.
            // It need not mean the diffuse transition emits light. Only
            // accept simple, upward-facing ground layers on fixed streams,
            // or confirmed road materials even if a mip lacks the full ramp.
            const bool road=bitmap!=v.memory.texture.end()&&bitmap->second.roadOverlay;
            const bool fixed=s.useStaticLighting||(!s.useDynamicLighting&&s.streams.streamCount&&
                s.streams.streams[0].cacheId&&!m.twoSided&&m.alphaRef==0);
            groundFade=mode==utvk::Draw::LightmapBlend||
                (bitmap!=v.memory.texture.end()&&m.mode==MaterialMode::Simple&&
                 !d.environment&&!d.layers&&!d.lightmap&&!m.hasColorMod&&!m.softParticle&&
                 !d.bakedShadow&&!bitmap->second.contactMask&&bitmap->second.glass==Block::None&&
                 bitmap->second.emission==utvk::Emission::None&&
                 (road||(fixed&&bitmap->second.groundFade&&m.alphaTest&&d.zWrite&&
                    std::all_of(batchVertices,batchVertices+d.count,[](const auto& vert){
                        return vert.worldNormal[2]>=120;
                    }))));
            // PDAnstieg.Gefaelle is a thin decal, up to 2 UU above the road.
            // Keep the receiver's depth for RT normals even at alpha 1/255.
            // Evaluate lighting eligibility above with UE's original state.
            if((road||d.bakedShadow)&&
               d.zTest&&m.mode==MaterialMode::Simple&&!d.environment&&!d.layers&&!d.lightmap)
                d.zWrite=false;
            // Even a filtered alpha just above zero passes the UE2 cutout.
            // Preserve the actual receiver depth for AO and GI while the
            // contact colour still blends and tests against the scene.
            if(bitmap!=v.memory.texture.end()&&bitmap->second.contactMask&&
               d.zWrite&&d.zTest&&m.mode==MaterialMode::Simple&&m.alphaTest&&!m.alphaRef&&
               !m.hasColorMod&&!m.softParticle&&!d.environment&&!d.layers&&!d.lightmap&&
               !s.offscreenTarget&&contactQuad(d,batchVertices,indices,s.model))
                d.zWrite=false;
        }
        // All weight layers and the grass above them receive the same
        // sun visibility, including passes that blend without writing Z.
        d.relight=v.history.index()==0&&!d.ui&&!d.emissive&&d.zTest&&!(d.surface&utvk::Draw::ReflectWater)&&
            (terrain.active||terrainCover||groundFade||(d.zWrite&&d.blend==unsigned(BlendMode::Overwrite)&&
             (d.lightmap||s.useStaticLighting||s.useDynamicLighting)));
        if(!d.ui&&s.useDynamicLighting&&v.traceWorld&&v.history.index()==0){
            auto& lamps=v.world.frameLights;
            for(const auto& l:s.lights){
                if(!l.enabled||l.directional||!(l.radius>0)||lamps.size()>=48)continue;
                utvk::RayLight light{{l.position.x,l.position.y,l.position.z},l.radius,
                                     {l.color.x,l.color.y,l.color.z},1.f};
                if(l.spotCosCutoff>0.f){
                    light.cone[0]=l.direction.x;light.cone[1]=l.direction.y;
                    light.cone[2]=l.direction.z;light.cone[3]=l.spotCosCutoff;
                }
                if(std::none_of(lamps.begin(),lamps.end(),[&](const auto& a){
                    return !memcmp(a.position,light.position,sizeof(light.position));
                }))lamps.push_back(light);
            }
        }
    }
    if(v.tracing&&(d.environment||d.bakedShadow||d.layers==D::RockSky)&&v.submitted%24==0)
        diagnostic("Material frame=%u loc=%.1f,%.1f,%.1f id=%llu draws=%u blend=%u layer=%u unlit=%d relight=%d shadow=%d color=%08x",
                   v.submitted,model[12],model[13],model[14],d.texture,d.count,d.blend,d.layers,d.emissive,d.relight,d.bakedShadow,batchVertices->color);
    // DrawActor does not supply the main view's baked mesh lighting.
    // Use the same world lights on a reflected vehicle or pickup as
    // on its front. Leave luminous gauges and translucent lights alone.
    if(posedAlbedo)d.relight=true;
    if((d.surface&utvk::Draw::ReflectGlass)&&!d.ui)d.finish=utvk::Finish::Glass;
    else if(!d.relight||d.emissive)d.finish={};
    if(persp)addLiveGeometry(v,s,d,vp,indices,indexCount,terrain.active,d.coverInstance?nullptr:prepared);
    if(prepared&&d.mesh&&v.traceWorld&&!pose)selectDistant(v,s,*prepared,d);
    if(pose){
        v.verts.resize(d.first);
        return;
    }
    if(layer)d.lightmap=layer->texCacheId;
    if(trackVertices&&!projector.active)
        v.animation.capture(d,v.draws.size(),v.verts.data()+d.first,indices,
                            s.streams.streams[0].cacheId,s.model,vp,previous);
    if(d.target&&v.tracing){
        static unsigned logged=0;
        if(logged++<28){
            const auto& g=*batchVertices;
            diagnostic("Target draw frame=%u id=%llu texture=%llu blend=%u color=%08x UV=%g,%g count=%u",
                v.submitted,d.target,d.texture,d.blend,g.color,g.u,g.v,d.count);
        }
    }
    if(projector.active&&v.tracing){
        static unsigned logged=0;
        // Static impact projectors can remove their script actor immediately.
        // Report the centre of the submitted geometry, in level coordinates.
        if(!projector.dynamic&&!v.world.surfaces.mirrors.empty()&&v.submitted%20==0){
            float xyz[3]{};
            const auto& t=s.model.m;
            for(size_t i=0;i<d.count;++i){
                const auto& g=batchVertices[i];
                for(int k=0;k<3;++k)xyz[k]+=g.x*t[k]+g.y*t[4+k]+g.z*t[8+k]+t[12+k];
            }
            diagnostic("Static projector frame=%u xyz %.2f %.2f %.2f texture=%llu blend=%u",
                v.submitted,xyz[0]/d.count,xyz[1]/d.count,xyz[2]/d.count,d.texture,d.blend);
        }
        if(logged<24){
            ++logged;
            const auto& g=*batchVertices;
            diagnostic("Projector frame=%u dynamic=%d projected=%d gradient=%d blend=%u q=%.4g bias=%.2g vertices=%u texture=%llu",
                v.submitted,int(projector.dynamic),int(projector.projected),int(projector.gradient),
                d.blend,g.lightScale,d.depthBias,d.count,d.texture);
        }
    }
    if(v.submitted==12&&v.tracing){
        static int stamp=-1;
        int state=int(d.compare+d.passOp*8+d.zFailOp*64+512*d.stencilRef);
        auto camera=persp&&!s.offscreenTarget&&!v.foreground?v.history.index():-1;
        state+=camera*131072;
        if(state!=stamp||d.clearDepth||d.clearStencil){
            stamp=state;
            diagnostic("Pass %zu: compare %d ref=%u fail=%u zfail=%u pass=%u clearZ=%d clearS=%d depth=%g viewX=%.0f camera=%d history=%d ui=%d",v.draws.size(),d.compare,s.stencil.ref,d.failOp,d.zFailOp,d.passOp,d.clearDepth,d.clearStencil,d.depth,s.view.m[12],camera,int(previous!=nullptr),int(d.ui));
        }
    }
    v.draws.push_back(d);
    if(v.doorPending&&!d.ui&&!d.target&&!s.offscreenTarget&&d.zWrite&&d.zTest&&!d.blend&&
       !d.x&&!d.y&&d.w==s.mainViewport.w&&d.h==s.mainViewport.h&&v.history.index()==0)
        drawPaydorDoor(v,s,vp,previous);
}
// Rotation and new lights invalidate baked vertices. The input of a
// static indexed model is shared across instances until either buffer changes.
static ModelInput* modelInput(View& v,GLuint handle,const uint8_t* src,size_t count,
                              const uint8_t* key,size_t size){
    if(handle<=2||count<768||count>98304)return nullptr;
    auto& m=v.memory;
    const auto gen=m.generations.find(handle);
    const auto ib=m.data.find(handle);
    if(gen==m.generations.end()||ib==m.data.end())return nullptr;
    const auto offset=size_t(src-ib->second.data());
    const uint64_t slot=gen->second*1099511628211ull+offset;
    auto saved=m.models.find(slot);
    if(saved!=m.models.end()){
        auto& raw=saved->second;
        if(raw.generation!=gen->second||raw.offset!=offset||raw.key.size()!=size||
           memcmp(raw.key.data(),key,size)){
            if(v.timing)++v.modelStats.keyMiss;
            return nullptr;
        }
        if(raw.tooLarge){
            if(v.timing)++v.modelStats.budgetMiss;
            return nullptr;
        }
        return &raw;
    }
    // Keep only the input key on the first miss. Static meshes normally
    // hit the finished batch thereafter. A second miss with identical
    // streams but a different pose or light list merits a decoded copy.
    if(m.modelBudget+sizeof(ModelInput)+size+count*sizeof(uint32_t)>Memory::modelLimit){
        if(v.timing)++v.modelStats.budgetMiss;
        return nullptr;
    }
    ModelInput raw;
    raw.key.assign(key,key+size);
    const size_t cost=sizeof(ModelInput)+raw.key.capacity();
    if(m.modelBudget+cost>Memory::modelLimit){
        if(v.timing)++v.modelStats.budgetMiss;
        return nullptr;
    }
    raw.generation=gen->second;raw.offset=offset;
    m.models.emplace(slot,std::move(raw));
    m.modelBudget+=cost;
    if(v.timing)++v.modelStats.deferred;
    return nullptr;
}
// A confirmed single-bitmap patch has no vertex motion, material layers,
// projectors or ray geometry. Emit just its live instance data. Keep the
// same view history and raster state as a full submission, including clears.
static void drawCover(View& v,const RenderState& s,const PreparedBatch& cached,const Block* bitmap){
    const auto& mesh=*cached.mesh;
    auto& memory=v.memory;
    if(!v.active||!v.renderer||v.verts.size()+memory.retainedVerts+mesh.verts.size()>8000000||
       v.indices.size()+memory.retainedIndices+mesh.indices.size()>24000000)return;
    const auto& m=s.material;
    const auto& base=m.stages[4];
    auto& d=v.draws.emplace_back();
    d.mesh=cached.mesh;
    d.first=0;d.count=uint32_t(mesh.verts.size());
    d.indexCount=uint32_t(mesh.indices.size());
    d.texture=base.texCacheId;
    d.depthBias=float(s.zBias);
    rasterState(v,s,d,false,true);
    drawFog(d,s.fog);
    if(bitmap){
        d.bakedShadow=bitmap->bakedShadow;
        if((bitmap->roadOverlay||d.bakedShadow)&&d.zTest)d.zWrite=false;
    }
    const auto vp=Mat4::Multiply(s.view,s.proj);
    const auto previous=v.history.previous(s,vp,false);
    if(v.world.surfaces.skyValid)v.skyViews.observe(v.history.index(),s,d.count);
    d.current=clip(s.model,vp);
    d.previous=previous?clip(s.model,*previous):d.current;
    d.relight=v.history.index()==0&&d.zTest;
    auto tint=drawTint(m,base);
    tint.r*=2.f;tint.g*=2.f;tint.b*=2.f;
    const auto global=Color4f::FromBGRA(s.globalColor);
    d.coverInstance=true;
    d.coverColor=tintedColor(tint,global,255,255,255,255);
    d.coverAlpha=(m.alphaRef/255.f)*global.a;
    memory.reused+=d.count;
    memory.retainedVerts+=d.count;
    memory.retainedIndices+=d.indexCount;
}
// Reuse only buffers owned by the renderer. Dynamic indices are checked
// in full. An upload gives every static vertex stream a fresh generation.
template<class Decode>
static void preparedList(UrGLBackend& b,const uint8_t* src,size_t count,int baseIndex,
                         bool hasColor,bool hasUV1,Decode decode,size_t visible=0,
                         size_t indexOffset=size_t(-1)){
    auto& v=view(b);auto& m=v.memory;const auto& s=b.State();
    View::Measure measure(v,v.cpu.indexed);
    if(v.collecting||v.foreground||s.offscreenTarget||s.renderTargetCacheId||s.material.mode==MaterialMode::Projector||
       s.proj.m[15]!=0||count<96||!s.streams.streamCount)return decode();
    uint64_t id=uint32_t(baseIndex);
    auto hash=[&](uint64_t x){id=(id^x)*1099511628211ull;};
    // At most one copy of each state field, plus the index range and one
    // generation per buffer. Avoid a vector insertion per byte/flag on
    // every cache lookup. Static vertex data are still validated in full.
    static thread_local uint8_t key[sizeof(RenderState)+sizeof(count)+sizeof(indexOffset)+
                                    (kMaxVertexStreams+1)*sizeof(uint64_t)];
    size_t keySize=0;
    auto include=[&](const auto& a){
        memcpy(key+keySize,&a,sizeof(a));
        keySize+=sizeof(a);
    };
    for(unsigned i=0;i<s.streams.streamCount;++i){
        auto& stream=s.streams.streams[i];
        if(stream.vbo<=2)return decode();
        auto it=m.generations.find(stream.vbo);
        if(it==m.generations.end())return decode();
        include(it->second);hash(stream.vbo);
        include(stream);
    }
    // Terrain and batched cutouts keep the source vertex domain while
    // visibility changes the index list. Share a range per material layer.
    const size_t keyedCount=visible?0:count;
    hash(keyedCount);
    if(!visible){uint16_t first;memcpy(&first,src,sizeof(first));hash(first);}
    // Grass in the self-illumination slot uses one tint per patch. Share
    // only its local mesh. The actual translated draw must confirm this
    // classification before the first entry can enter the cache.
    const auto& mat=s.material;
    const auto& grass=mat.stages[4];
    bool shareCover=!visible&&!hasColor&&!s.useStaticLighting&&!s.useDynamicLighting&&
        s.streams.streams[0].cacheId&&mat.mode==MaterialMode::Shader&&
        mat.twoSided&&mat.alphaTest&&mat.blendMode==BlendMode::AlphaBlend&&
        !mat.stages[0].isValid&&grass.isValid&&!grass.isCubemap&&grass.texCacheId&&
        (mat.legacySlotMask&16)&&!mat.stages[5].isValid&&!mat.stages[5].hasConstColor&&
        mat.selfIllumMaskExpr<0&&!v.water&&v.weapon==utvk::WeaponFinish::None&&
        !(v.foundView&&v.pendingDepth);
    const Block* bitmap=nullptr;
    if(shareCover){
        const auto tex=m.texture.find(grass.texCacheId);
        if(tex!=m.texture.end())bitmap=&tex->second;
        if(bitmap&&(bitmap->glass!=Block::None||bitmap->emission!=utvk::Emission::None))
            shareCover=false;
    }
    // The opacity input may alias the colour bitmap. Reject separate
    // masks and combiners before taking the abbreviated material key.
    const auto& opacity=mat.stages[1];
    const bool simpleCover=shareCover&&!mat.numCombineNodes&&!opacity.hasConstColor&&
        (!opacity.isValid||(!opacity.isCubemap&&opacity.texCacheId==grass.texCacheId))&&
        !mat.stages[2].isValid&&!mat.stages[3].isValid&&
        (!hasUV1||!s.lightmapCacheId||mat.emissiveOverride);
    if(shareCover)hash(grass.texCacheId);
    else for(int k=12;k<15;++k){uint32_t n;memcpy(&n,&s.model.m[k],4);hash(n);}
    include(s.streams.streamCount);include(baseIndex);include(keyedCount);
    const size_t geometrySize=keySize;
    // DrawPrimitive has already bounds-checked the 16-bit list. Static
    // index uploads carry unique generations, even for an in-place update
    // with an unchanged UE revision. Dynamic lists still compare every byte.
    uint64_t generation=0;
    if(indexOffset!=size_t(-1)&&s.indexBufferHandle>2){
        const auto source=m.generations.find(s.indexBufferHandle);
        if(source!=m.generations.end())generation=source->second;
    }
    include(generation);
    if(generation){include(indexOffset);hash(indexOffset);}
    if(shareCover)include(simpleCover);
    if(simpleCover){
        // Only local UVs are baked. Colour modifiers and the cutout
        // threshold are applied anew on each instance, even on a hit.
        include(grass.texCacheId);include(grass.coordSource);
        include(grass.texCoordCount);include(grass.texMatrix);
    }else{
        if(!shareCover)include(s.model);
        include(s.lightmapCacheId);
        // Compare the actual material inputs. Padding and unused sidecar fields
        // in the ABI structs can differ between otherwise identical draws.
        hash(mat.stages[0].texCacheId);hash(s.lightmapCacheId);
        if(visible)hash(mat.stages[1].texCacheId);
        include(mat.mode);include(mat.blendMode);include(mat.twoSided);
        include(mat.alphaTest);include(mat.alphaRef);include(mat.unlit);
        include(mat.useVertexColor);include(mat.modulateLighting2X);
        include(mat.useConstantColor);include(mat.constantColor);
        include(mat.hasColorMod);include(mat.colorModTint);
        include(mat.performLightingOnSpecular);include(mat.modulateSpecular2X);
        include(mat.emissiveOverride);include(mat.emissiveScale);
        include(mat.legacySlotMask);include(mat.diffuseExprRef);include(mat.selfIllumExprRef);
        include(mat.specMaskExpr);include(mat.selfIllumMaskExpr);
        for(const auto& stage:mat.stages){
            include(stage.isValid);include(stage.isCubemap);include(stage.hasConstColor);
            if(stage.hasConstColor)include(stage.constColor);
            if(stage.isValid||&stage==&mat.stages[0]){
                include(stage.texCacheId);include(stage.coordSource);
                include(stage.texCoordCount);include(stage.texMatrix);
            }
        }
        include(mat.numCombineNodes);
        if(mat.numCombineNodes){include(mat.combineNodes);include(mat.extraConstColors);}
        include(s.useStaticLighting);include(s.useDynamicLighting);include(s.modulateLighting2X);
        if(s.useDynamicLighting){
            include(s.ambientLight);
            for(const auto& l:s.lights){
                include(l.enabled);
                if(!l.enabled)continue;
                include(l.directional);include(l.quadratic);include(l.position);
                include(l.direction);include(l.color);include(l.radius);include(l.spotCosCutoff);
            }
        }
    }
    auto hashState=[&](uint64_t state){
        auto mix=[&](uint64_t x){state=(state^x)*1099511628211ull;};
        size_t offset=0;
        for(;offset+8<=keySize;offset+=8){
            uint64_t word;
            memcpy(&word,key+offset,8);
            mix(word);
        }
        if(offset<keySize){
            uint64_t word=0;
            memcpy(&word,key+offset,keySize-offset);
            mix(word);
        }
        mix(s.globalColor);
        return state;
    };
    // Adjacent layers can share textures but have different UV transforms.
    if(visible)id=hashState(id);
    const size_t indexBytes=generation?0:keyedCount*2;
    auto it=m.batches.find(id);
    if(it!=m.batches.end()){
        auto& stored=it->second;
        if(stored.sharedCover==shareCover&&(stored.globalColor==s.globalColor||stored.cover)&&
           stored.key.size()==keySize+indexBytes&&
           !memcmp(stored.key.data(),key,keySize)&&
           (!indexBytes||!memcmp(stored.key.data()+keySize,src,indexBytes))){
            stored.lastUsed=v.submitted;
            // The first world draw publishes the camera for ray queries.
            // Leave that initialization and diagnostic logging on the full path.
            if(simpleCover&&v.foundView&&(!v.needCamera||v.world.view.column[15]!=0)&&
               !(v.tracing&&(v.submitted==12||(bitmap&&bitmap->bakedShadow&&v.submitted%24==0))))
                return drawCover(v,s,stored,bitmap);
            if(visible){
                if(visible!=stored.mesh->verts.size()||visible<128||stored.globalColor!=s.globalColor||
                   (mat.mode==MaterialMode::Terrain&&v.traceWorld&&!v.world.terrainLoaded))
                    return decode();
                // This path always binds a retained mesh. Neither loaded
                // terrain nor cutout batches need a solid live ray mesh.
                auto& list=stored.terrainIndices;
                if(!list||list->values.size()!=count||memcmp(list->values.data(),src,count*2)){
                    std::vector<uint16_t> data(count);
                    memcpy(data.data(),src,count*2);
                    auto next=std::make_shared<const utvk::TerrainIndices>(std::move(data));
                    if(next->largest>=visible)return;
                    m.batchBytes-=stored.bytes();
                    list=std::move(next);
                    m.batchBytes+=stored.bytes();
                }
            }
            return writeTriangles(b,nullptr,stored.mesh->verts.size(),hasColor,hasUV1,
                                  visible?nullptr:stored.mesh->indices.data(),count,&stored);
        }
    }
    // Static world batches are already cached with their final vertex
    // colours. Don't let a second copy displace source data for moving
    // models, whose transform and lighting change on every frame.
    const bool fixedWorld=s.streams.streamCount==1&&s.useStaticLighting&&!s.useDynamicLighting&&
        !memcmp(s.model.m,Mat4::Identity().m,sizeof(s.model.m));
    size_t draws=v.draws.size();
    if constexpr(std::is_invocable_v<Decode,ModelInput*>){
        auto* model=visible||fixedWorld?nullptr:modelInput(v,s.indexBufferHandle,src,count,key,geometrySize);
        if(!model)decode(nullptr);
        else if(!model->vertices.empty()){
            if(v.timing){
                ++v.modelStats.hits;
                v.modelStats.vertices+=model->vertices.size();
            }
            writeTriangles(b,model->vertices.data(),model->vertices.size(),hasColor,hasUV1,model->indices.data(),count);
            // Rotating pickups can invalidate their final colour/normal
            // stream every frame despite an immutable decoded source.
            // Keep the previous preparation until a replacement recurs.
            // The tag controls allocation only. A hit above still requires
            // a complete key match, even on a collision or buffer update.
            if(generation&&s.useDynamicLighting&&!s.useStaticLighting&&it!=m.batches.end()){
                auto& stored=it->second;
                const auto candidate=hashState(id);
                if(stored.candidate!=candidate){
                    stored.candidate=candidate;
                    if(v.timing)v.modelStats.skippedBytes+=model->vertices.size()*sizeof(utvk::Vertex)+count*4;
                    return;
                }
            }
        }else{
            // indexedList has already submitted this draw. Charge only
            // the compacted input, keeping the fallback valid if full.
            ModelInput decoded;
            decode(&decoded);
            if(!decoded.vertices.empty()&&decoded.indices.size()==count){
                const auto cost=decoded.geometryBytes();
                if(m.modelBudget+cost<=Memory::modelLimit){
                    model->vertices=std::move(decoded.vertices);
                    model->indices=std::move(decoded.indices);
                    m.modelBudget+=cost;
                    ++m.modelCount;
                    if(v.timing)++v.modelStats.added;
                }else{
                    // This cache only shrinks on a level reset.
                    model->tooLarge=true;
                    if(v.timing)++v.modelStats.budgetMiss;
                }
            }
        }
    }else decode();
    if(v.draws.size()!=draws+1)return;
    auto& d=v.draws.back();
    if(d.ui||d.indexCount!=count||d.staticProjector||(d.layers&(utvk::Draw::LayerMode|utvk::Draw::Projector)))return;
    if(shareCover&&(d.layers||d.lightmap||d.environment||d.emissive||d.target||
       d.blend!=unsigned(BlendMode::AlphaBlend)||(d.surface&utvk::Draw::VertexMask)||
       v.verts[d.first].worldNormal[3]!=127))return;
    if(m.full()){
        if(m.lastTrim==v.submitted)return;
        m.lastTrim=v.submitted;
        // Expire cold entries first, only evict recently visible meshes
        // when they really do not fit. Protect this and the prior frame.
        for(unsigned age:{120u,24u,1u}){
            for(auto i=m.batches.begin();i!=m.batches.end();){
                if(v.submitted-i->second.lastUsed<=age){++i;continue;}
                m.batchBytes-=i->second.bytes();
                i=m.batches.erase(i);
            }
            if(m.batchBytes<Memory::batchLimit*7/8&&m.batches.size()<Memory::batchCount*7/8)break;
        }
        if(m.full())return;
    }
    const auto entry=m.batches.try_emplace(id);
    if(entry.second)m.recent[v.submitted%Memory::probation].push_back(id);
    auto& stored=entry.first->second;
    m.batchBytes-=stored.bytes();
    stored.lastUsed=v.submitted;
    stored.terrainIndices.reset();
    stored.rays.clear();stored.uv.clear();
    stored.levelPart=~0u;stored.levelSkin.reset();
    stored.lod={};stored.detail=0;
    stored.key.reserve(keySize+indexBytes);
    stored.key.assign(key,key+keySize);
    stored.key.insert(stored.key.end(),src,src+indexBytes);
    stored.sharedCover=shareCover;
    if(shareCover){
        // The first instance also uses the retained mesh. The shader
        // takes the terrain normal from the W marker, so neither the
        // first patch's rotation nor its fade belongs in this buffer.
        d.coverInstance=true;
        d.coverColor=v.verts[d.first].color;
        d.coverAlpha=v.verts[d.first].alphaRef;
        for(size_t i=d.first;i<d.first+d.count;++i){
            auto& a=v.verts[i];
            a.color=0xffffffffu;a.alphaRef=-1;
            a.worldNormal[0]=a.worldNormal[1]=a.worldNormal[2]=0;
        }
    }
    const bool rigid=d.opaqueCoverage&&!d.layers&&!d.environment&&!shareCover&&
                     s.streams.streams[0].cacheId&&(!s.useDynamicLighting||s.useStaticLighting);
    stored.mesh=m.raster(v.verts.data()+d.first,d.count,v.indices.data()+d.firstIndex,keyedCount,rigid);
    if(shareCover){
        v.verts.resize(d.first);v.indices.resize(d.firstIndex);
        d.first=d.firstIndex=0;
        d.mesh=stored.mesh;
        m.retainedVerts+=d.count;m.retainedIndices+=d.indexCount;
    }
    stored.globalColor=shareCover?0:s.globalColor;
    // Only uniform cover can be retinted from the global colour alone.
    stored.cover=stored.mesh->verts.front().worldNormal[3]==127&&!hasColor&&
        !s.useDynamicLighting&&!s.useStaticLighting&&!(d.surface&utvk::Draw::VertexMask);
    m.batchBytes+=stored.bytes();
}
static bool variableTerrain(UrGLBackend& b){
    auto& v=view(b);
    return !v.collecting&&!v.foreground&&(!v.traceWorld||v.world.terrainLoaded);
}
// UE2 rebatches masked static meshes by visibility. Their VBO is stable
// even on frames with a completely different set of visible triangles.
// As in addLiveGeometry, never substitute a solid ray mesh for cutouts.
static bool variableCutouts(UrGLBackend& b){
    const auto& s=b.State();
    const auto& m=s.material;
    if(s.indexBufferHandle!=2||s.streams.streamCount!=1||!s.streams.streams[0].cacheId||
       !s.useStaticLighting||s.useDynamicLighting||s.offscreenTarget||s.renderTargetCacheId||
       m.mode!=MaterialMode::Simple||!m.alphaTest||!m.stages[0].isValid||m.stages[0].isCubemap||
       (m.blendMode!=BlendMode::Overwrite&&m.blendMode!=BlendMode::AlphaBlend))return false;
    auto& v=view(b);
    if(v.collecting||v.foreground||v.pendingDepth||v.water||v.weapon!=utvk::WeaponFinish::None)return false;
    auto it=v.memory.texture.find(m.stages[0].texCacheId);
    return it!=v.memory.texture.end()&&!it->second.opaque&&!it->second.groundFade&&
        it->second.glass==Block::None&&it->second.emission==utvk::Emission::None;
}
#include "Geometry.inl"
}
