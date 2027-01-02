// SPDX-License-Identifier: MPL-2.0
// Standalone CPU regression. Exercise the bridge without loading Vulkan.
#include "../Backend.cpp"

namespace utvk {
struct Renderer::Impl {};
Renderer::Renderer(Extent,Options,void*) {}
Renderer::Renderer() {}
void Renderer::attach(Extent,void*,const char*) {}
Renderer::~Renderer()=default;
std::string Renderer::control(std::u16string_view){return {};}
Stats Renderer::stats() const {return {};}
void Renderer::atlas(Extent,const uint32_t*){}
void Renderer::texture(uint64_t,Extent,const uint32_t*,bool,bool){}
bool Renderer::supportsBC() const{return false;}
void Renderer::texture(uint64_t,Extent,std::vector<uint32_t>,bool,bool,BlockFormat){}
void Renderer::target(uint64_t,Extent){}
void Renderer::forget(uint64_t){}
void Renderer::frame(const Vertex*,uint32_t,const Draw*,uint32_t,bool,const uint32_t*,uint32_t,
                     const RayScene*,const std::vector<LayerVertex>*){}
void Renderer::readback(uint32_t*,uint32_t){}
}

static int checkStaticLod(bool reversed){
    using namespace urgl;
    View v{};
    PreparedBatch b{};
    // ABC with two interior points D and E. First remove E, then D.
    // The package stores offsets into the expanded triangles, not vertex IDs.
    utvk::Vertex verts[]={{0,0,0},{6,0,0},{0,6,0},{1,1,0},{1,.5f,0}};
    for(unsigned i=0;i<5;++i)verts[i].color=i;
    uint32_t indices[]={0,1,4, 1,3,4, 3,0,4, 1,2,3, 2,0,3};
    if(reversed)for(unsigned i=0;i<15;i+=3)std::swap(indices[i+1],indices[i+2]);
    b.mesh=std::make_shared<const utvk::RasterMesh>(verts,5,indices,15);
    b.reversed=reversed;
    b.levelPart=0;
    v.world.surfaces.sections.push_back({0,15,{}});
    auto& part=v.world.surfaces.sections.front();
    part.centre[0]=part.centre[1]=part.extent[0]=part.extent[1]=3;
    part.lod[0].corners={0,1,4, 9,10,11, 12,13,14};
    part.lod[0].error=.55f;
    part.lod[1].corners={0,1,10};
    part.lod[1].error=2.5f;
    RenderState s{};
    s.proj=s.view=Mat4::Identity();
    s.proj.m[0]=s.proj.m[11]=1;
    s.proj.m[5]=1.6f;
    s.proj.m[14]=-1;
    s.proj.m[15]=0;
    utvk::Draw full{};
    full.mesh=b.mesh;
    full.count=5;full.indexCount=15;
    full.w=1920;full.h=1200;
    full.opaqueCoverage=true;
    auto& mem=v.memory;
    // Keep unrelated cache entries and draws in the accounting.
    size_t other=4096;
    mem.batchBytes=other+b.bytes();
    auto check=[&](utvk::Draw d,float depth,unsigned detail){
        s.view.m[14]=depth;
        const auto input=d.mesh;
        mem.retainedVerts=300+d.count;
        mem.retainedIndices=600+d.indexCount;
        selectDistant(v,s,b,d);
        if(b.detail!=detail||!d.mesh||d.mesh!=(detail?b.lod[detail-1]:input)||
           d.count!=5-detail||d.indexCount!=15-6*detail||
           mem.retainedVerts!=300+d.count||mem.retainedIndices!=600+d.indexCount||
           mem.batchBytes!=other+b.bytes())return false;
        if(!detail)return true;
        if(d.mesh->verts.size()!=d.count||d.mesh->indices.size()!=d.indexCount)return false;
        const unsigned medium[]={0,1,3, 1,2,3, 2,0,3},farIds[]={0,1,2};
        for(unsigned i=0;i<d.indexCount;++i){
            const auto idx=d.mesh->indices[i];
            const auto j=reversed&&i%3?i/3*3+3-i%3:i;
            if(idx>=d.count||d.mesh->verts[idx].color!=(detail==1?medium:farIds)[j])return false;
        }
        return true;
    };
    auto skip=full;
    skip.opaqueCoverage=false;
    if(!check(skip,5000,0))return 420;
    skip=full;skip.layers=utvk::Draw::Projector;
    if(!check(skip,5000,0))return 421;
    skip=full;skip.terrainIndices=std::make_shared<utvk::TerrainIndices>(std::vector<uint16_t>{0,1,2});
    if(!check(skip,5000,0))return 422;
    skip=full;skip.mesh=std::make_shared<const utvk::RasterMesh>(verts,5,indices,15);
    if(!check(skip,5000,0))return 423;
    b.levelPart=~0u;
    if(!check(full,5000,0))return 424;
    b.levelPart=0;part.count=12;
    if(!check(full,5000,0))return 425;
    part.count=15;
    // Even an almost exact reduction must leave a nearby object untouched.
    part.lod[0].error=.001f;
    if(!check(full,100,0)||b.lod[0]||b.lod[1])return 426;
    part.lod[0].error=.55f;
    const auto originalBytes=b.bytes();
    auto storage=[](const utvk::RasterMesh& m){
        return m.verts.capacity()*sizeof(utvk::Vertex)+m.indices.capacity()*sizeof(uint32_t);
    };
    if(!check(full,1200,1)||b.lod[1]||b.bytes()!=originalBytes+storage(*b.lod[0]))return 427;
    const auto mid=b.lod[0];
    const auto midBytes=b.bytes();
    // A cold coarse level cannot fit. Retain the already resident finer mesh.
    other=Memory::batchLimit-midBytes;
    mem.batchBytes=Memory::batchLimit;
    if(!check(full,5000,1)||b.lod[0]!=mid||b.lod[1]||b.bytes()!=midBytes)return 428;
    other=4096;
    mem.batchBytes=other+midBytes;
    if(!check(full,5000,2)||b.bytes()!=midBytes+storage(*b.lod[1])||b.lod[0]!=mid)return 429;
    const auto coarse=b.lod[1];
    const auto bothBytes=b.bytes();
    s.proj.m[0]=2.f;
    if(!check(full,100000,0))return 430;
    s.proj.m[0]=1.f;
    if(!check(full,5000,2)||!check(full,1200,1)||!check(full,100,0))return 431;
    if(b.lod[0]!=mid||b.lod[1]!=coarse||b.bytes()!=bothBytes)return 432;
    // At 450 units, only an already selected medium level should remain.
    if(!check(full,450,0)||!check(full,600,1)||!check(full,450,1)||!check(full,400,0))return 433;
    if(!check(full,1550,1)||!check(full,1800,2)||!check(full,1550,2)||!check(full,1400,1))return 434;
    v.lodScale=.8f;
    if(!check(full,1400,2)||!check(full,250,0))return 441;
    s.proj.m[0]=1.05f;
    if(!check(full,1400,1))return 442;
    s.proj.m[0]=1.f;
    v.lodScale=1.f;
    // Raster-only matches supply ordering without claiming the live ray
    // geometry or setting a skin (including with a mirrored actor).
    part.rasterOnly=true;
    utvk::RayVertex submitted[15]{};
    for(unsigned i=0;i<15;++i){
        auto& p=verts[indices[i]];
        submitted[i]={p.x,p.y,p.z,0};
    }
    v.world.level.assign(submitted,submitted+15);
    if(reversed)for(unsigned i=0;i<15;i+=3)std::swap(v.world.level[i+1],v.world.level[i+2]);
    PreparedBatch otherBatch;
    if(shareSection(v,otherBatch,submitted,nullptr,12)||otherBatch.levelPart!=~0u)return 435;
    if(shareSection(v,otherBatch,submitted,nullptr,15)||otherBatch.levelPart!=0||
       otherBatch.reversed!=reversed||part.skin||v.sharedLevel)return 436;
    return 0;
}

int main(){
    using namespace urgl;
    for(bool reversed:{false,true})if(int error=checkStaticLod(reversed))return error;
    puts("Static LOD: both windings, zoom, near protection, cache reuse and budget fallback passed");
    {
        OutputRate counter;
        utvk::Stats sample{};
        auto update=[&](int ms,unsigned presents,unsigned expected){
            sample.presents=presents;
            counter.sample(sample,OutputRate::Clock::time_point{}+std::chrono::milliseconds(ms));
            if(counter.fps!=expected)throw std::runtime_error("Framegen FPS count");
        };
        update(0,100,0);
        sample.generation=2;
        update(10,101,0);
        update(20,103,200); update(36,105,125); // consecutive frames
        update(48,106,83);                      // no interpolation this frame
        update(58,106,0); update(68,108,200);   // missed presentation
        ++sample.swapchainBuilds; update(78,110,0);
        update(98,112,100); update(1199,114,0);
        update(1209,116,200);
        sample.generation=0;update(1219,118,0);
        sample.generation=4;update(1229,0xfffffffeu,0);
        update(1239,2,400); update(1239,3,0);
        update(1249,7,400);
        sample.generation=2;update(1259,9,0); update(1269,11,200);
    }
    {
        View v{};
        PreparedBatch b{};
        auto& world=v.world;
        using P=utvk::RayVertex;
        const P a{0,0,0,1},c{12,0,0,2},d{0,12,0,3},e{12,12,0,4};
        world.level={a,c,d,d,c,e};
        world.surfaces.sections.push_back({0,6,{}});
        auto& s=world.surfaces.sections.front();
        P draw[]={a,d,c,d,e,c};
        utvk::RayUV uv[6]{};
        for(unsigned i=0;i<6;++i)uv[i]={float(i),0,42,16u|(8u<<16)};
        draw[5].x+=.01f;
        if(shareSection(v,b,draw,uv,6)||s.skin)return 311;
        draw[5]=c;
        world.surfaces.coords.resize(3);
        if(shareSection(v,b,draw,uv,6))return 312;
        world.surfaces.coords.clear();
        if(!shareSection(v,b,draw,uv,6)||!s.skin||!b.reversed||v.sharedLevel!=6)return 313;
        const auto& skin=*s.skin;
        if(skin[1].u!=2||skin[2].u!=1||skin[4].u!=5||skin[5].u!=4||
           skin[1].offset!=1||skin[1].shape!=2||skin[2].offset!=3||
           skin[4].offset!=3||skin[4].shape!=2||skin[5].offset!=4||
           skin[0].shape!=(uv[0].shape|0x20000000u)||skin[3].offset!=42)return 314;
        if(shareSection(v,b,draw,uv,6))return 315;
        v.beginResident();
        if(s.skin||v.sharedLevel||!b.levelSkin)return 316;
        puts("Static overlap: position mismatch, UV coverage, reversed colours and removal passed");
    }
    {
        TextureUploadDesc desc{};
        desc.numMips=3;
        uint8_t bytes[1+4*(15+2+1)];
        for(unsigned i=0;i<sizeof(bytes);++i)bytes[i]=(i%4)?uint8_t(i*17):255;
        desc.mips[0][0]={bytes+1,60,5,3};
        desc.mips[0][1]={bytes+61,8,2,1};
        desc.mips[0][2]={bytes+69,4,1,1};
        std::vector<uint32_t> expected,result;
        int w=0,h=0;
        bool opaque=false;
        for(int alpha:{0,1,7,14,16,17}){
            bytes[4*(alpha+1)]=alpha?128:255;
            result.clear();
            if(!decodeRGBA(desc,expected,w,h,true)||!packBGRA(desc,result,w,h,opaque)||
               result!=expected||opaque!=(alpha==0))return 299;
            bytes[4*(alpha+1)]=255;
        }
        desc.mips[0][1].size=7;
        result.clear();
        if(!packBGRA(desc,result,w,h,opaque)||result.size()!=15||!opaque)return 300;
        std::vector<uint32_t> owned(15);
        memcpy(owned.data(),bytes+1,60);
        const auto* old=owned.data();
        desc.mips[0][0].data=old;
        if(!packBGRA(desc,owned,w,h,opaque)||owned.data()!=old||owned!=result||!opaque)return 301;
        puts("BGRA lightmap in place, unaligned mips, alpha and truncated chains passed");
    }
    {
        static UrGLBackend car;
        auto& v=registry()[&car];
        v.renderer=std::make_unique<utvk::Renderer>(utvk::Extent{1920,1200},utvk::Options{});
        car.BeginFrame(1920,1200);
        auto command=[](const wchar_t* t){return ExecVulkan(car,t);};
        const auto lamp=L"VULKANMENU HEADLAMP 4,-6,25 1000,16384,0";
        if(command(lamp)!="OFF")return 287;
        v.traceWorld=v.foundView=v.relightPoses=true;
        auto camera=car.State();
        camera.proj.m[15]=0;
        v.history.previous(camera,camera.proj,false);
        const utvk::RayLight flag{{10,20,30},175,{.14f,.07f,.07f},1.f};
        SetFlagLight(car,flag);SetFlagLight(car,flag);
        if(v.world.frameLights.size()!=1)return 443;
        v.world.frameLights.clear();
        if(command(lamp)!="OK"||command(L"VULKANMENU HEADLAMP nan,0,0 0,0,0")!="OFF")return 288;
        car.EndFrame();
        const auto& scene=v.world;
        if(scene.frameLights.size()!=1||scene.fireflies.active())return 289;
        const auto& light=scene.frameLights.front();
        if(std::abs(light.position[1]-10.f)>.001f||light.cone[1]<.999f||light.cone[3]<.93f)return 290;
        car.BeginFrame(1920,1200);
        if(!scene.frameLights.empty()||v.lampCount)return 291;
        v.foundView=true;
        auto* p=v.world.projection.column;
        p[0]=p[5]=p[11]=1;p[14]=-1;
        auto* m=v.world.view.column;
        m[0]=m[5]=m[10]=m[15]=1;
        m[12]=100;
        if(command(lamp)!="OK"||!scene.fireflies.active()||
           std::abs(scene.fireflies.lampSources[0].x-104.f)>.01f||
           scene.fireflies.lampSources[1].y<.999f||scene.fireflies.lampTiles[0]!=1)return 292;
        car.EndFrame();
        car.BeginFrame(1920,1200);
        if(scene.fireflies.active()||scene.fireflies.lampTiles[0]!=0||!scene.frameLights.empty())return 293;
        // A live curved display contributes two lights. Destruction stops
        // both immediately, with no change to the car lamp profile.
        const auto panel=L"VULKANMENU SCREEN 1883,-1083,218.5 0,0,0";
        v.foundView=v.traceWorld=v.relightPoses=true;
        if(command(panel)!="OK"||command(panel)!="OFF"||v.panelCount!=2)return 401;
        car.EndFrame();
        if(scene.frameLights.size()!=2||scene.fireflies.active())return 402;
        const auto& leftPanel=scene.frameLights[0];
        const auto& rightPanel=scene.frameLights[1];
        if(std::abs(leftPanel.position[2]-223.92f)>.01f||leftPanel.position[0]>=1883||
           leftPanel.position[1]!=-1100||rightPanel.position[1]!=-1066||
           leftPanel.color[2]<=leftPanel.color[0]||rightPanel.color[0]<=rightPanel.color[2]||
           leftPanel.cone[0]>=0||leftPanel.cone[2]>=0)return 403;
        car.BeginFrame(1920,1200);
        if(!scene.frameLights.empty()||v.lampCount||v.panelCount)return 404;
        v.foundView=true;
        v.traceWorld=v.relightPoses=false;
        p[0]=p[5]=p[11]=1;p[14]=-1;
        m[0]=m[5]=m[10]=m[15]=1;
        m[12]=0;
        if(command(L"VULKANMENU SCREEN nan,0,25 0,0,0")!="OFF"||
           command(L"VULKANMENU SCREEN 0,0,100 0,0,0")!="OK"||v.lampSlots!=2||
           scene.fireflies.lampSources[1].w!=-1||scene.fireflies.lampSources[3].w!=-2)return 405;
        car.EndFrame();
        car.BeginFrame(1920,1200);
        if(scene.fireflies.active()||v.lampSlots||v.panelCount||!scene.frameLights.empty())return 406;
        // A monitor hit leaves the tower powered. A tower hit takes both
        // out of the next frame, including the depth fallback.
        const auto tower=L"VULKANMENU TOWER 1871,-1103,173.1 0,0,0";
        v.foundView=v.traceWorld=v.relightPoses=true;
        if(command(tower)!="OK"||command(tower)!="OFF"||command(panel)!="OK"||
           v.towerCount!=5||v.panelCount!=2||v.lampCount!=7)return 407;
        car.EndFrame();
        if(scene.frameLights.size()!=7||scene.frameLights[0].position[0]>=1856||
           scene.frameLights[0].cone[0]>=0||scene.frameLights[0].cone[2]>=0||
           scene.frameLights[1].cone[2]<=0||scene.frameLights[2].cone[1]>=0||
           scene.frameLights[4].cone[0]<=0)return 408;
        car.BeginFrame(1920,1200);
        v.foundView=v.traceWorld=v.relightPoses=true;
        if(command(tower)!="OK"||v.panelCount||v.towerCount!=5)return 409;
        car.EndFrame();
        if(scene.frameLights.size()!=5)return 410;
        car.BeginFrame(1920,1200);
        v.foundView=true;
        v.traceWorld=v.relightPoses=false;
        p[0]=p[5]=p[11]=1;p[14]=-1;
        m[0]=m[5]=m[10]=m[15]=1;
        if(command(L"VULKANMENU TOWER 0,0,100 0,16384,0")!="OK"||v.lampSlots!=5||
           scene.fireflies.lampSources[1].w!=-3||scene.fireflies.lampSources[3].w!=-4||
           scene.fireflies.lampSources[1].y>=0)return 411;
        car.EndFrame();
        car.BeginFrame(1920,1200);
        if(scene.fireflies.active()||v.lampSlots||v.panelCount||v.towerCount||
           v.lampCount||!scene.frameLights.empty())return 412;
        puts("Display and RGB emission in RT and raster paths, power loss and cleanup passed");
        auto* stream=dynamicVertices(car,2048);
        if(!stream||dynamicVertices(car,0)||dynamicVertices(car,size_t(-1)))return 294;
        stream[2047]=42;
        if(!dynamicIndices(car,4096)||dataFor(car,1)->at(2047)!=42)return 295;
        car.EndFrame();
        puts("Switched vehicle lamps in RT and depth passes, dynamic vertex/index isolation passed");
    }
    {
        std::vector<utvk::RayVertex> rays;
        std::vector<utvk::RayUV> coords;
        const uint32_t order[]={3,0,2,2,1,3};
        const float m[]={-.62f,.34f,.23f,0, .8f,.3f,-.2f,0, -.03f,.67f,1.2f,0, 17034.f,-19.f,6.f,1};
        utvk::Vertex verts[6]{};
        for(unsigned i=0;i<6;++i)
            verts[i]={.17f*i,i-2.31f,-.19f*i,i*.07f,i*.43f,0xff800001u+i,i*.1f,i*.6f,i%2?2.f:1.f};
        for(bool indexed:{true,false})for(bool mirror:{true,false})for(bool gradient:{false,true}){
            const auto first=rays.size(),uv=coords.size();
            expandRayVertices(rays,coords,verts,indexed?order:nullptr,6,m,mirror,gradient,7,17);
            if(rays.size()!=first+6||coords.size()!=uv+(mirror?6:0))return 247;
            for(unsigned i=0;i<6;++i){
                const auto& a=verts[indexed?order[i]:i];
                auto axis=[&](int k){return a.x*m[k]+a.y*m[4+k]+a.z*m[8+k]+m[12+k];};
                const utvk::RayVertex expected{axis(0),axis(1),axis(2),a.color};
                const utvk::RayUV mapped{gradient?a.lu:a.u,gradient?a.lv:a.v,
                    7u|(a.lightScale>1.5f?0x80000000u:0),17};
                if(memcmp(&expected,&rays[first+i],sizeof(expected))||
                   (mirror&&memcmp(&mapped,&coords[uv+i],sizeof(mapped))))return 248;
            }
        }
        puts("Ray expansion matches scalar XYZ, packed colours, UV modes and index order bit for bit");
    }
    {
        View v{};
        v.traceWorld=true;
        auto& world=v.world;
        auto& lights=world.frameLights;
        // Two moving jets and an ordinary lamp. The sprite stream is
        // in eye space and includes a third, unrelated LargeFlames quad.
        world.view.column[0]=world.view.column[5]=world.view.column[10]=world.view.column[15]=1;
        world.view.column[12]=-211;
        for(float x:{211.f,711.f,1211.f})world.surfaces.lights.push_back({{x,0,1000},825,{1,.39f,.075f},1});
        world.surfaces.flameLights={utvk::jetAnchor,utvk::jetAnchor,1};
        RenderState state{};
        state.model=state.view=Mat4::Identity();
        utvk::Draw d{};
        d.w=state.mainViewport.w=800;d.h=state.mainViewport.h=600;
        d.texture=30;d.zWrite=false;d.blend=unsigned(BlendMode::Additive);d.count=12;
        auto& sheet=v.skins[30];
        sheet.shape=16|(16u<<16);
        sheet.pixels.assign(256,44);
        for(int y=0;y<4;y++)for(int x=4;x<8;x++)sheet.pixels[y*16+x]=132;
        utvk::Vertex verts[12]{};
        for(int i=0;i<12;i++){
            float u=(i%4==1||i%4==2)?1.f:0.f,t=i%4>=2?1.f:0.f;
            verts[i]={500.f*(i/4)+80*u-40,80*t-40,1000,u*.25f,t*.25f,0xff0040ffu};
        }
        const uint32_t indices[]={0,1,2,0,2,3,4,5,6,4,6,7,8,9,10,8,10,11};
        flameJets(v,state,d,verts,indices,18);
        if(lights.size()!=2||lights[0].position[0]!=211||lights[1].position[0]!=711)return 181;
        const float initial=lights[0].strength;
        for(int i=0;i<4;i++){verts[i].u+=.25f;verts[i].z=1200;}
        flameJets(v,state,d,verts,indices,6);
        if(lights.size()!=2||std::abs(lights[0].position[2]-1150)>.01f||
           lights[0].strength<=initial||lights[1].strength!=initial)return 182;
        verts[0].color=verts[1].color=verts[2].color=verts[3].color=0xff000000;
        const float peak=lights[0].strength;
        flameJets(v,state,d,verts,indices,6);
        if(lights[0].strength!=peak)return 183;
        puts("LargeFlames: two columns, separate lamp, camera recovery, animated intensity and fade passed");
    }
    {
        RenderState state{};
        state.model=Mat4::Identity();
        state.ambientLight={0,0,0,1};
        auto& back=state.lights[1];
        auto& front=state.lights[7];
        back.enabled=front.enabled=true;
        back.position.z=-1;front.position.z=1;
        back.radius=front.radius=2;
        back.color={1,0,0};front.color={0,1,0};
        const LightDesc* lights[]={&back,&front};
        GeoVertex vertex{};
        vertex.normal[2]=1;
        auto rgb=vertexLighting(state,vertex,lights,2);
        if(rgb.r!=0||rgb.g!=.5625f)return 161;
        back.quadratic=true;
        rgb=vertexLighting(state,vertex,lights,2);
        if(rgb.r!=.25f||rgb.g!=.5625f)return 162;
        back.spotCosCutoff=.5f;
        back.direction.z=-1;
        if(vertexLighting(state,vertex,lights,2).r!=0)return 163;
        back.direction.z=1;
        if(vertexLighting(state,vertex,lights,2).r!=.25f)return 164;
        puts("Noncontiguous lights, back faces, quadratic falloff and cone rejection passed");
    }
#if defined(_M_X64) || defined(__SSE2__)
    {
        RenderState state{};
        state.model=Mat4::Identity();
        state.model.m[0]=-.8f;state.model.m[4]=.64f;state.model.m[9]=.4f;
        state.model.m[6]=-.36f;state.model.m[10]=1.82f;state.model.m[13]=-2.81f;
        state.ambientLight={.1f,.07f,.035f,.9f};
        const LightDesc* lights[kMaxLights];
        for(unsigned j=0;j<kMaxLights;++j){
            auto& light=state.lights[j];
            lights[j]=&light;
            light.directional=j==0;
            light.quadratic=(j&2)!=0;
            light.position={j*.37f,1.f-j*.63f,j*.45f};
            light.direction={.36f,.48f,-.8f};
            light.radius=j==7?0.f:.74f+j*1.25f;
            light.spotCosCutoff=j&1?.255f:0;
            light.color={j*.041f,.3f-j*.02f,.27f};
        }
        uint32_t seed=123;
        auto sample=[&](){seed=seed*1664525u+1013904223u;return float(seed>>8)/8388608.f-1.f;};
        for(unsigned k=0;k<1024;++k){
            GeoVertex group[4]{};
            for(auto& g:group){
                g.x=sample()*4;g.y=sample()*4;g.z=sample()*4;
                for(float& component:g.normal)component=sample();
            }
            if(!(k%8))group[1]=GeoVertex{}; // no normal
            Color4f result[4];
            const auto count=1+k%kMaxLights;
            vertexLighting4(state,group,lights,count,result);
            uint32_t packed[4];
            Vec3 nx{-.08f,.7f,-.2f},ny{0.f,.42f,.27f},nz{1.3f,.04f,1.8f};
            worldNormals4(group,nx,ny,nz,packed);
            for(unsigned i=0;i<4;++i){
                auto scalar=vertexLighting(state,group[i],lights,count);
                if(memcmp(&scalar,&result[i],sizeof(scalar)))return 298;
                int8_t normal[4]{};
                worldNormal(group[i],nx,ny,nz,normal);
                if(memcmp(normal,packed+i,4))return 306;
            }
        }
        puts("Packed normals match scalar rotation, nonuniform scaling and the zero marker");
        puts("Packed dynamic vertex lighting matches scalar RGB and alpha bit for bit");
        auto channel=[](float f){return uint32_t(std::clamp(f,0.f,255.f)+.5f);};
        for(unsigned k=0;k<8192;++k){
            Color4f tint{1+sample(),1+sample(),1+sample(),1+sample()};
            Color4f scale{1+sample(),1+sample(),1+sample(),1+sample()};
            const auto r=sample()*512,g=sample()*512,b=sample()*512;
            const auto a=k&255u;
            const auto expected=channel(r*tint.r*scale.r)|(channel(g*tint.g*scale.g)<<8)|
                                (channel(b*tint.b*scale.b)<<16)|(channel(a*tint.a*scale.a)<<24);
            if(tintedColor(tint,scale,r,g,b,a)!=expected)return 301;
        }
        if(tintedColor({},{},.5f,254.5f,255.5f,128)!=0x80ffff01u)return 302;
        puts("Packed RGBA modulation matches scalar saturation and rounding passed");
    }
#endif
    static UrGLBackend backend;
    auto& v=registry()[&backend];
    v.renderer=std::make_unique<utvk::Renderer>(utvk::Extent{1920,1200},utvk::Options{});
    v.active=v.reflections=v.traceWorld=v.needCamera=true;
    v.world.surfaces.mirrors.emplace_back();
    auto& s=backend.State();
    auto perspective=Mat4::Identity();
    perspective.m[11]=1;
    perspective.m[15]=0;
    s.proj=perspective;
    GeoVertex vertices[4]{};
    vertices[1].x=vertices[2].x=vertices[2].y=vertices[3].y=1;
    const uint32_t indices[]={0,1,2,0,2,3};
    auto draw=[&](){writeTriangles(backend,vertices,4,true,false,indices,6);};
    draw(); // Main view.
    const auto camera=v.world.worldToClip;
    s.proj=Mat4::Identity();
    s.material.blendMode=BlendMode::AlphaBlend;
    s.material.zWrite=false;
    s.material.stages[0].isValid=true;
    s.material.stages[0].texCacheId=17;
    draw(); // Highlight.
    backend.Clear(false,0,0,0,0,true,.75f,true,3);
    if(ExecVulkan(backend,L"VULKANMENU POSE")!="POSE")return 1;
    // DrawActor flushes the pending glyph batch while POSE is active.
    s.material.stages[0].texCacheId=19;
    v.skins[19].shape=1|(1<<16);
    v.skins[19].pixels.push_back(0xffffffffu);
    draw();
    if(v.draws.size()!=3||v.verts.size()!=12||v.indices.size()!=18)return 2;
    const auto& text=v.draws.back();
    if(!text.ui||text.texture!=19||text.first!=8||text.firstIndex!=12||text.indexCount!=6||
       !text.clearDepth||text.depth!=.75f||!text.clearStencil||text.stencilClear!=3)return 3;
    if(v.world.transient.size()!=6||!v.world.effects.empty()||!v.world.skinTexels.empty())return 4;

    backend.PushState();
    s.proj=perspective;
    s.view.m[12]=64;
    s.material=MaterialDesc{};
    backend.Clear(false,0,0,0,0,true,1,true,0);
    draw(); // Pose contributes to the mirror only.
    backend.PopState();
    if(ExecVulkan(backend,L"VULKANMENU ENDPOSE")!="OK"||v.draws.size()!=3||
       v.world.transient.size()!=12||v.history.index()!=0||
       memcmp(&camera,&v.world.worldToClip,sizeof(camera)))return 5;
    draw(); // Ordinary HUD after the pose pass.
    if(v.draws.size()!=4||v.verts.size()!=16||v.indices.size()!=24||
       v.draws.back().clearDepth||v.draws.back().clearStencil)return 6;
    v.world.surfaces.mirrors.clear();
    if(ExecVulkan(backend,L"VULKANMENU POSE")!="OFF")return 7;
    v.loadedLevel=&v;
    for(int i=0;i<2;++i){
        ++v.world.skinRevision;
        if(ExecVulkan(backend,L"VULKANMENU POSE")!="POSE"||
           ExecVulkan(backend,L"VULKANMENU PICKUPS")!="OK"||
           ExecVulkan(backend,L"VULKANMENU ENDPOSE")!="OK"||
           ExecVulkan(backend,L"VULKANMENU POSE")!="OFF")return 217;
    }
    v.loadedLevel=nullptr;
    v.reflectiveDraw=true;
    if(ExecVulkan(backend,L"VULKANMENU POSE")!="POSE"||
       ExecVulkan(backend,L"VULKANMENU ENDPOSE")!="OK")return 154;
    v.reflections=false;
    if(ExecVulkan(backend,L"VULKANMENU POSE")!="OFF")return 155;
    v.reflections=true;v.reflectiveDraw=false;
    writeTriangles(backend,vertices,3,true,false);
    if(v.draws.size()!=5||!v.draws.back().ui||v.draws.back().indexCount||
       v.world.transient.size()!=12||!v.world.effects.empty())return 8;
    puts("Canvas text, indices, clears and camera preserved during mirror pose capture");

    {
        v.reflectiveDraw=true;
        auto command=[&](const wchar_t* t){return ExecVulkan(backend,t);};
        if(command(L"VULKANMENU POSE")!="POSE"||command(L"VULKANMENU PICKUPS")!="OK"||
           command(L"VULKANMENU RECORD 3 65535 1.0,0.0,0.0")!="OK")return 165;
        backend.PushState();
        s.proj=perspective;
        s.material=MaterialDesc{};
        draw();
        s.material.blendMode=BlendMode::AlphaBlend;
        s.material.zWrite=false;
        draw();
        backend.PopState();
        if(command(L"VULKANMENU ENDPOSE")!="OK"||v.itemVertices!=12)return 166;
        auto restore=[&](){
            v.world.transient.resize(12);v.world.liveUV.resize(12);
            v.world.effects.clear();v.world.effectUV.clear();
        };
        restore();
        command(L"VULKANMENU POSE");command(L"VULKANMENU PICKUPS");
        if(command(L"VULKANMENU ITEMS 212991 0")!="OK 2"||v.world.transient.size()!=18||
           v.world.liveUV.size()!=18||v.world.effects.size()!=6||v.world.effectUV.size()!=6)return 167;
        for(auto p:{v.world.transient[12],v.world.effects[0]})
            if(std::abs(p.x-1)>.0001f||std::abs(p.y+1)>.0001f)return 168;
        restore();
        if(command(L"VULKANMENU ITEMS 67108864")!="MISS"||command(L"VULKANMENU ITEMS 212991 x")!="MISS"||
           v.world.transient.size()!=12)return 169;
        ++v.world.skinRevision;
        command(L"VULKANMENU PICKUPS");
        if(command(L"VULKANMENU ITEMS 196608")!="OK 1"||v.itemVertices!=0)return 170;
        command(L"VULKANMENU ENDPOSE");
        v.reflectiveDraw=false;
        if(v.memory.reusedRays!=12)return 171;
        v.memory.reusedRays=0;
        puts("Pickup pose replay, wrapped yaw, FX, bounds and atlas invalidation passed");
    }
    {
        static UrGLBackend pawn;
        auto& world=registry()[&pawn];
        world.renderer=std::make_unique<utvk::Renderer>(utvk::Extent{1920,1200},utvk::Options{});
        pawn.BeginFrame(1920,1200);
        world.reflections=world.traceWorld=world.needCamera=world.reflectiveDraw=true;
        auto& state=pawn.State();
        state.proj=perspective;state.proj.m[5]=1.6f;state.proj.m[14]=-1;
        state.model.m[14]=200;
        auto part=[&](){writeTriangles(pawn,vertices,4,true,false,indices,6);};
        auto& atlas=world.world.skinTexels;
        auto& tile=world.skins[80];
        tile.shape=64u|(64u<<16);
        tile.pixels.assign(4096,0xff556677);
        world.cachedTexels=tile.pixels.size();
        world.memory.texture[80].revision=7;
        state.material.stages[0].isValid=true;
        state.material.stages[0].texCacheId=80;
        part();
        if(atlas.size()!=4096||tile.offset||WantsPlayerSkin(pawn,80)||
           ExecVulkan(pawn,L"VULKANMENU POSE")!="POSE"||
           ExecVulkan(pawn,L"VULKANMENU PLAYER 1 Custom.Body_0 Faces.Blue.Head")!="OK"||
           !WantsPlayerSkin(pawn,80)||!MatchesPlayerSkin(pawn,L"custom.BODY_0")||
           !MatchesPlayerSkin(pawn,L"Faces.Blue.Head")||MatchesPlayerSkin(pawn,L"Custom.Body")||
           MatchesPlayerSkin(pawn,L"Blue.Head")||MatchesPlayerSkin(pawn,L"weapon.Gun"))return 361;
        SetPlayerSkin(pawn,80,6,2,2,{1,2,3,4});
        SetPlayerSkin(pawn,80,7,513,1,std::vector<uint32_t>(513));
        SetPlayerSkin(pawn,80,7,512,512,{7});
        if(tile.playerShape||atlas.size()!=4096)return 362;
        const uint32_t large=512u|(512u<<16);
        SetPlayerSkin(pawn,80,7,512,512,std::vector<uint32_t>(512*512,0xff224466));
        SetPlayerSkin(pawn,80,7,1,1,{7});
        part();
        if(WantsPlayerSkin(pawn,80)||tile.playerShape!=large||tile.playerOffset!=4096||
           atlas.size()!=4096+512*512||atlas[4095]!=0xff556677||atlas.back()!=0xff224466||
           world.cachedTexels!=4096||world.playerTexels!=512*512||world.world.liveUV.size()!=12||
           world.world.liveUV.front().shape!=tile.shape||world.world.liveUV.back().shape!=(large|0x800u)||
           world.world.liveUV.back().offset!=4096)return 363;
        world.skins[81].shape=tile.shape;
        world.memory.texture[81].revision=2;
        SkipPlayerSkin(pawn,81,1);
        if(!WantsPlayerSkin(pawn,81))return 366;
        SkipPlayerSkin(pawn,81,2);
        if(WantsPlayerSkin(pawn,81))return 367;
        world.skins[81]={}; // fresh texture revision
        world.playerTexels=utvk::RayScene::playerSkinLimit-512*512;
        if(!WantsPlayerSkin(pawn,81)||ExecVulkan(pawn,L"VULKANMENU PLAYER 0 Custom.Body_1")!="OK"||
           WantsPlayerSkin(pawn,81)||ExecVulkan(pawn,L"VULKANMENU ENDPLAYER")!="OK"||
           MatchesPlayerSkin(pawn,L"Custom.Body_1")||ExecVulkan(pawn,L"VULKANMENU ENDPOSE")!="OK")return 364;
        pawn.FlushAllResources();
        if(!atlas.empty()||world.playerTexels||world.cachedTexels||!world.skins.empty())return 365;
        puts("Player mirror path, mip, atlas stability, local reserve and flush passed");
    }
    {
        static UrGLBackend loot;
        auto& view=registry()[&loot];
        view.renderer=std::make_unique<utvk::Renderer>(utvk::Extent{1920,1200},utvk::Options{});
        auto& state=loot.State();
        auto command=[&](const wchar_t* text){return ExecVulkan(loot,text);};
        auto part=[&](){writeTriangles(loot,vertices,4,true,false,indices,6);};
        // Record, move the camera, collect, then reuse the slot for an
        // older RECORD with no light. Only live submissions emit light.
        for(int frame=0;frame<5;++frame){
            loot.BeginFrame(1920,1200);
            view.reflections=view.traceWorld=view.needCamera=view.reflectiveDraw=true;
            state.proj=perspective;state.proj.m[5]=1.6f;state.proj.m[14]=-1;
            state.view.m[12]=frame?-100.f:0.f;
            state.model.m[12]=100;state.model.m[14]=200;
            part();
            if(command(L"VULKANMENU POSE")!="POSE"||
               command(frame<3?L"VULKANMENU PICKUPS LIGHTS":L"VULKANMENU PICKUPS")!="OK")return 290;
            if(frame==0||frame==3){
                if(command(frame?L"VULKANMENU RECORD 3 65535 100.0,0.0,200.0 0":
                                 L"VULKANMENU RECORD 3 65535 100.0,0.0,200.0 0 100")!="OK")return 291;
                part();
            }else if(frame!=2&&command(L"VULKANMENU ITEMS 196608")!="OK 0")return 292;
            if(command(L"VULKANMENU ENDPOSE")!="OK")return 293;
            const auto& light=view.world.fireflies.pickupSources;
            if(frame<2){
                if(light[0].x!=(frame?0.f:100.f)||light[0].y||light[0].z!=200||
                   light[0].w!=100||light[1].w)return 294;
            }else if(view.world.pickupLights())return 295;
        }
        puts("Pickup light replay, current camera, collection and legacy slot reuse passed");
    }
    {
        View replay{};
        replay.items.emplace_back();
        auto& item=replay.items.front();
        item.pivot={17923.75f,-421.5f,-20.f};
        item.yaw=62532;
        // Odd numbers of triangles exercise both pairs and the final corner.
        for(unsigned i=0;i<9;++i){
            item.solid.rays.push_back({i*3.25f,i*21.37f,9.f-i,0xff800005u+i});
            item.solid.uv.push_back({i*.07f,i*.11f,5,72});
        }
        item.effects=item.solid.rays;
        item.uv=item.solid.uv;
        for(unsigned yaw:{62532u,0u,319u,27161u,65535u}){
            const auto first=replay.world.transient.size();
            if(!replay.replayItem(0,yaw))return 249;
            const float turn=(int(yaw)-int(item.yaw))*(6.28318530718f/65536.f);
            const float c=std::cos(turn),s=std::sin(turn);
            for(size_t i=0;i<9;++i){
                auto p=item.solid.rays[i];
                if(yaw!=item.yaw){
                    const float x=p.x-item.pivot.x,y=p.y-item.pivot.y;
                    p.x=item.pivot.x+x*c-y*s;
                    p.y=item.pivot.y+x*s+y*c;
                }
                if(memcmp(&p,&replay.world.transient.at(first+i),sizeof(p))||
                   memcmp(&p,&replay.world.effects.at(first+i),sizeof(p)))return 250;
            }
        }
        puts("Pickup XY pairs and odd tails match original yaw rotations in both streams");
    }
    {
        static UrGLBackend cars;
        auto& view=registry()[&cars];
        view.renderer=std::make_unique<utvk::Renderer>(utvk::Extent{1920,1200},utvk::Options{});
        auto& scene=view.world;
        auto& state=cars.State();
        auto command=[&](const wchar_t* text){return ExecVulkan(cars,text);};
        auto part=[&](){writeTriangles(cars,vertices,4,true,false,indices,6);};
        auto& paint=view.skins[991];
        paint.shape=0x10001;paint.pixels.push_back(0xff775544);
        for(int frame=1;frame<=14;++frame){
            cars.BeginFrame(1920,1200);
            view.reflections=view.traceWorld=view.needCamera=view.reflectiveDraw=true;
            state.proj=perspective;
            state.view.m[12]=-100;
            state.model.m[12]=100;state.model.m[14]=200;
            state.material.stages[0].isValid=true;
            state.material.stages[0].texCacheId=991;
            part();
            if(command(L"VULKANMENU POSE")!="POSE"||command(L"VULKANMENU VEHICLES")!="OK")return 240;
            view.foreground=true;
            part(); // Already in the main view.
            if(scene.transient.size()!=6||view.vehicleDuplicates!=6)return 241;
            if(frame<14){
                // Off-camera turret. Its stream is already in eye space.
                state.view=Mat4::Identity();
                state.model.m[12]=-40;state.model.m[14]=-200;
                if(frame==13)vertices[2].x+=8; // A bone moves without actor motion.
                part();
                if(frame==13)vertices[2].x-=8;
            }
            if(command(L"VULKANMENU PICKUPS")!="OK"||view.vehiclePose||
               command(L"VULKANMENU ENDPOSE")!="OK"||view.draws.size()!=1)return 242;
            view.truncateResident();
            if(frame==12){
                if(scene.resident.size()!=6||scene.transient.size()!=6||view.vehicleReused!=6)return 243;
            }else if(!scene.resident.empty())return 244;
            else if(frame<14){
                if(scene.transient.size()!=12||scene.liveUV.size()!=12||
                   scene.transient[8].x!=(frame==13?69.f:61.f)||scene.transient[8].z!=-200.f||
                   !(scene.liveUV[8].offset&0x10000000u)||scene.liveUV[8].shape!=0x10001)return 245;
            }else if(scene.transient.size()!=6||!scene.effects.empty())return 246;
        }
        view.memory.texture[991].tint=0x775544;
        // A hull and turret share a skin. Enter PARK while visible,
        // turn away, change visible sections and invalidate the atlas.
        // Neither the record frame nor a replay may submit both the lit
        // main draw and a second opaque copy for an indirect-light ray.
        for(int frame=0;frame<7;++frame){
            view.relightPoses=false; // BeginFrame reads the stub's disabled RT profile.
            cars.BeginFrame(1920,1200);
            view.reflections=view.traceWorld=view.needCamera=view.reflectiveDraw=true;
            view.relightPoses=true;
            state.material.stages[0].isValid=true;
            state.material.stages[0].texCacheId=991;
            state.view=Mat4::Identity();
            state.proj=perspective;state.view.m[12]=-100;
            state.model.m[12]=frame==1?140.f:frame==2?180.f:100.f;
            part();
            if(frame==3){state.model.m[12]=140.f;part();}
            const auto main=scene.transient.front();
            if(command(L"VULKANMENU POSE")!="POSE"||command(L"VULKANMENU VEHICLES")!="OK")return 251;
            if(frame==4)++scene.skinRevision;
            if(frame<5){
                auto result=command(frame?L"VULKANMENU PARK 2 1":L"VULKANMENU PARK 2 0");
                if(result!=((!frame||frame==4)?"DRAW":"OK"))return 252;
                if(result=="DRAW"){
                    state.model.m[12]=100.f;part();
                    state.model.m[12]=140.f;part();
                }
            }else if(frame==5){
                // A driver takes over and a suspension bone changes. The
                // active pose keeps the moving geometry, even on this skin.
                vertices[2].x+=8;
                part();
                vertices[2].x-=8;
            }
            if(command(L"VULKANMENU PICKUPS")!="OK"||command(L"VULKANMENU ENDPOSE")!="OK"||
               scene.transient.size()!=(frame==2?18:frame==6?6:12)||
               scene.liveUV.size()!=scene.transient.size()||!scene.resident.empty())return 253;
            if(memcmp(&main,scene.transient.data(),sizeof(main))||
               view.vehicleDuplicates!=(frame==2||frame>=5?0:frame==3?12:6))return 264;
            if(frame<5&&frame!=3){
                if(scene.transient[6].color!=0xff775544u||
                   scene.transient[6].x!=(frame==1||frame==2?100.f:140.f)+vertices[0].x)return 265;
                if(frame==2&&scene.transient[12].x!=140.f+vertices[0].x)return 266;
            }
        }
        puts("Vehicle pose, shared hull, off-camera turret, parked reuse, moving bones and despawn passed");
    }
    {
        static UrGLBackend doors;
        auto& view=registry()[&doors];
        view.renderer=std::make_unique<utvk::Renderer>(utvk::Extent{1920,1200},utvk::Options{});
        auto& scene=view.world;
        AddMover(doors,"Mover14",{{1,0,0,~0u},{0,1,0,~0u},{0,0,1,~0u}},
                 {{0,0,30,0x10001},{1,0,30,0x10001},{0,1,30,0x10001}});
        auto command=[&](const wchar_t* text){return ExecVulkan(doors,text);};
        for(int frame=1;frame<=14;++frame){
            doors.BeginFrame(1920,1200);
            view.foundView=view.reflections=view.traceWorld=view.reflectiveDraw=true;
            if(command(L"VULKANMENU POSE")!="POSE"||
               command(L"VULKANMENU MOVER Mover15 0,0,0 0,0,0")!="OFF")return 254;
            if(frame<14){
                // No raster draw. The same transform twice must only emit one mesh.
                const auto text=frame==13?L"VULKANMENU MOVER Mover14 0,10,-1022 0,16384,0":
                                          L"VULKANMENU MOVER Mover14 0,10,0 0,0,0";
                if(command(text)!="OK"||command(text)!="OK")return 255;
            }
            if(command(L"VULKANMENU ENDPOSE")!="OK"||!view.draws.empty())return 256;
            view.truncateResident();
            if(frame==12){
                if(scene.resident.size()!=3||!scene.transient.empty())return 257;
            }else if(!scene.resident.empty())return 258;
            else if(frame<14){
                if(scene.transient.size()!=3||scene.liveUV.size()!=3||scene.liveUV[0].shape!=0x80010001u||
                   scene.liveUV[0].offset!=30)return 259;
                const auto& p=scene.transient[0];
                if(frame==13?(std::abs(p.x)>.001f||p.y!=11||p.z!=-1022):(p.x!=1||p.y!=10||p.z!=0))return 260;
            }else if(!scene.transient.empty())return 261;
        }
        puts("Batched door: off-camera pose, level UV, motion and hidden state passed");
    }

    // Exercise the same bridge with a static indexed stream. The cached
    // raster and expanded ray data must invalidate together.
    s.proj=perspective;
    s.material=MaterialDesc{};
    s.material.stages[0].isValid=true;
    s.material.stages[0].texCacheId=19;
    s.streams.streamCount=1;
    auto& stream=s.streams.streams[0];
    stream.vbo=9;
    stream.cacheId=11;
    v.memory.generations[9]=42;
    uint16_t src[192]{};
    uint32_t expanded[192]{};
    for(unsigned i=0;i<192;++i)src[i]=uint16_t(indices[i%6]);
    int decoded=0;
    auto batch=[&](){
        preparedList(backend,reinterpret_cast<const uint8_t*>(src),192,0,true,false,[&](){
            ++decoded;
            std::copy_n(src,192,expanded);
            writeTriangles(backend,vertices,4,true,false,expanded,192);
        });
    };
    batch();batch();batch();
    if(decoded!=1||v.memory.reused!=8||v.memory.reusedRays!=192)return 9;
    s.material.stages[0].texMatrix.m[8]=.5f;
    batch();
    if(decoded!=2||v.memory.reusedRays!=192)return 10;
    ++v.memory.generations[9];
    vertices[3].x=7;
    batch();
    if(decoded!=3||v.world.transient.back().x!=7)return 11;
    src[191]=1;
    batch();
    if(decoded!=4||v.world.transient.back().x!=1)return 12;
    s.model.m[12]=11;
    batch();
    if(decoded!=5||v.world.transient.back().x!=12)return 13;
    s.useDynamicLighting=true;
    batch();
    s.lights[0].enabled=true;
    batch();
    if(decoded!=7)return 14;
    stream.vbo=1;
    batch();batch();
    if(decoded!=9)return 15;
    puts("Static raster and ray cache reuse, invalidation and dynamic bypass passed");
    {
        static UrGLBackend traffic;
        auto& view=registry()[&traffic];
        view.renderer=std::make_unique<utvk::Renderer>(utvk::Extent{1920,1200},utvk::Options{});
        auto& state=traffic.State();
        auto& mem=view.memory;
        mem.generations[9]=42;
        uint16_t source[192]{};
        for(unsigned i=0;i<192;++i)source[i]=uint16_t(expanded[i]=i%4);
        unsigned misses=0;
        auto instance=[&](float x){
            state.model.m[12]=x;
            preparedList(traffic,reinterpret_cast<const uint8_t*>(source),192,0,true,false,[&](){
                ++misses;
                writeTriangles(traffic,vertices,4,true,false,expanded,192);
            });
        };
        for(unsigned frame=0;frame<32;++frame){
            traffic.BeginFrame(1920,1200);
            state.proj=perspective;state.streams.streamCount=1;
            state.streams.streams[0].vbo=9;state.streams.streams[0].cacheId=11;
            instance(float(frame+1));
            // Return to the stationary object after a long turn away.
            if(frame<2||frame==31)instance(0);
            traffic.EndFrame();
            size_t bytes=0;
            for(const auto& item:mem.batches)bytes+=item.second.bytes();
            if(bytes!=mem.batchBytes||mem.batches.size()>Memory::probation)return 296;
        }
        if(misses!=33||mem.reused!=4||mem.batches.size()!=Memory::probation)return 297;
        puts("One-shot translations expire, retained instance survives camera turn and cache bytes agree");
    }
    // Two generations of one VBO can coexist in a command list. Only
    // fresh vertices should occupy the transient stream in this case.
    {
        s.useDynamicLighting=false;
        stream.vbo=9;
        GeoVertex large[192]{};
        uint16_t source[192];uint32_t local[192];
        for(unsigned i=0;i<192;++i)source[i]=uint16_t(local[i]=i);
        auto submit=[&](){
            preparedList(backend,reinterpret_cast<const uint8_t*>(source),192,0,true,false,[&](){
                writeTriangles(backend,large,192,true,false,local,192);
            });
        };
        size_t start=v.verts.size(),at=v.indices.size();
        large[191].x=71;
        submit();submit();
        auto old=v.draws.back().mesh;
        if(!old||old->verts.back().x!=71||old->indices.back()!=191||
           v.verts.size()!=start+192||v.indices.size()!=at+192)return 101;
        ++v.memory.generations[9];large[191].x=11;
        submit();submit();
        auto next=v.draws.back().mesh;
        if(!next||next==old||next->verts.back().x!=11||old->verts.back().x!=71||
           v.verts.size()!=start+384||v.indices.size()!=at+384)return 102;
        s.useDynamicLighting=true;
        submit();submit();
        if(v.draws.back().mesh||v.verts.size()!=start+768)return 103;
        s.useDynamicLighting=false;
        // The dynamic key can evict the earlier static preparation. Restore
        // the stationary object before testing two successive cache hits.
        submit();
        const auto x=s.model.m[12];
        s.model.m[12]=x+12;
        submit();submit();
        s.model.m[12]=x;
        submit();
        const auto& left=v.draws[v.draws.size()-2];
        const auto& right=v.draws.back();
        if(!left.joinsRigid(right)||left.current.column[12]==right.current.column[12])return 206;
        s.useDynamicLighting=true;
        stream.vbo=1;
        puts("Separate model transforms submit identical retained vertices for rigid instancing");
        puts("Retained raster meshes, mid-frame VBO replacement and per-vertex motion bypass passed");
    }
    {
        utvk::Vertex verts[192]{};
        uint32_t ids[]={0,1,2};
        auto share=[&](bool enabled=true){return v.memory.raster(verts,192,ids,3,enabled);};
        auto mesh=share();
        if(!mesh||share()!=mesh||share(false)==mesh)return 201;
        // Changes outside the sampled hash positions still have to miss.
        verts[11].worldNormal[0]=1;
        auto normal=share();
        if(!normal||normal==mesh||share()!=normal)return 202;
        verts[29].color=123;
        auto colour=share();
        if(colour==normal)return 203;
        ids[2]=9;
        auto changed=share();
        if(changed==colour)return 204;
        std::weak_ptr<const utvk::RasterMesh> last=changed;
        changed.reset();
        if(!last.expired()||!share())return 205;
        auto detail=v.memory.raster(verts,32,ids,3,true);
        if(v.memory.raster(verts,32,ids,3,true)!=detail)return 207;
        verts[27].lu=.125f;
        if(v.memory.raster(verts,32,ids,3,true)==detail)return 208;
        puts("Retained raster aliases require identical vertices, lighting and indices, and expire weakly");
    }
    // A rotating pickup can reuse model-space positions across different
    // poses. A replacement of either source buffer must take effect at once.
    {
        const auto old=s;
        s=RenderState{};s.proj=perspective;
        s.streams.streamCount=1;
        auto& input=s.streams.streams[0];
        input.cacheId=555;input.stride=12;input.attribCount=1;input.attribs[0]={0,1,0};
        float xyz[256][3]{};
        for(int i=0;i<256;++i)xyz[i][0]=float(i);
        input.vbo=backend.UploadVertexBuffer(555,1,xyz,sizeof(xyz));
        uint16_t src[6144];
        for(int i=0;i<6144;++i)src[i]=uint16_t(i%256);
        s.indexSize=2;
        s.indexBufferHandle=backend.UploadIndexBuffer(556,1,src,sizeof(src),2);
        auto model=[&](float rotation){
            s.model.m[0]=rotation;
            backend.DrawPrimitive(PrimitiveType::TriangleList,0,256,0,255);
            return v.verts[v.draws.back().first].x;
        };
        if(model(1)!=0||model(-1)!=0||v.memory.models.size()!=1)return 110;
        // A rotating pickup must still receive its current lighting when
        // admission to the prepared cache is deferred. Once motion stops,
        // the cached path should resume automatically.
        s.useDynamicLighting=true;
        const auto initial=v.memory.reused;
        for(unsigned i=1;i<=5;++i){
            s.ambientLight={float(i)/10,0.f,0.f,1.f};
            model(float(i)*.08f);
            const auto& d=v.draws.back();
            if(d.mesh||(v.verts[d.first].color&255u)!=uint32_t(float(i)*25.5f+.5f))return 303;
        }
        if(v.memory.reused!=initial)return 304;
        model(.08f*5);model(.08f*5);
        if(v.memory.reused!=initial+256)return 305;
        s.useDynamicLighting=false;s.ambientLight={};
        puts("Rotating cache admissions preserve live colours and resume after settling");
        src[0]=3;
        s.indexBufferHandle=backend.UploadIndexBuffer(556,2,src,sizeof(src),2);
        if(model(-1)!=3)return 111;
        xyz[3][0]=51;
        input.vbo=backend.UploadVertexBuffer(555,2,xyz,sizeof(xyz));
        if(model(1)!=51)return 112;
        // Same initial index, stream and count, different slice. Check
        // firstIndex and buffer-byte offset, then replace the static IBO
        // without changing its UE revision or leading index.
        auto second=[&](int first){
            backend.DrawPrimitive(PrimitiveType::TriangleList,first,256,0,255);
            const auto& d=v.draws.back();
            return d.mesh?d.mesh->verts[1].x:v.verts[d.first+1].x;
        };
        src[768]=3;src[769]=9;
        s.indexBufferHandle=backend.UploadIndexBuffer(556,2,src,sizeof(src),2);
        if(second(0)!=1||second(768)!=9||second(0)!=1)return 171;
        s.indexBufferByteOffset=768*2;
        if(second(0)!=9||!v.draws.back().mesh)return 172;
        src[769]=15;
        s.indexBufferHandle=backend.UploadIndexBuffer(556,2,src,sizeof(src),2);
        if(second(0)!=15||second(0)!=15)return 173;
        s.indexBufferHandle=backend.UploadDynamicIndexBuffer(src,sizeof(src),2,nullptr);
        src[769]=27;
        if(second(0)!=15)return 174;
        s.indexBufferHandle=backend.UploadDynamicIndexBuffer(src,sizeof(src),2,nullptr);
        if(second(0)!=27)return 175;
        s.indexBufferByteOffset=0;
        s.material.mode=MaterialMode::Terrain;
        s.indexBufferHandle=2;v.world.terrainLoaded=true;
        auto terrain=[&](){
            memcpy(dynamicIndices(backend,sizeof(src)),src,sizeof(src));
            backend.DrawPrimitive(PrimitiveType::TriangleList,0,2048,0,255);
        };
        terrain();terrain();
        const auto cached=v.draws.back().mesh;
        if(!cached||!cached->indices.empty()||cached->verts[3].x!=51)return 113;
        const auto first=v.draws.back().terrainIndices;
        if(!first||first->values.size()!=6144||first->values.front()!=src[0])return 176;
        terrain();
        if(v.draws.back().terrainIndices!=first)return 177;
        src[0]=163;
        terrain();
        if(v.draws.back().mesh!=cached||!v.draws.back().terrainIndices||
           v.draws.back().terrainIndices->values.front()!=163||first->values.front()==163)return 114;
        const auto valid=v.draws.size();
        src[6143]=256;
        terrain();
        if(v.draws.size()!=valid)return 115;
        // Moving through trees changes the index list each frame. Keep
        // the complete static stream, never the previous camera's indices.
        v.world.terrainLoaded=false;
        src[6143]=17;
        s.material.mode=MaterialMode::Simple;
        s.material.alphaTest=true;
        s.material.stages[0].isValid=true;
        s.material.stages[0].texCacheId=807;
        auto& cutout=v.memory.texture[807];
        s.useStaticLighting=true;
        const auto tracing=v.traceWorld;
        v.traceWorld=true;
        terrain();terrain();
        const auto plants=v.draws.back().mesh;
        if(!plants||!plants->indices.empty()||plants->verts[3].x!=51)return 327;
        src[0]=222;src[6143]=120;
        terrain();
        const auto& changed=v.draws.back();
        if(changed.mesh!=plants||!changed.terrainIndices||
           changed.terrainIndices->values.front()!=222||changed.terrainIndices->values.back()!=120)return 328;
        src[6143]=256;
        const auto limit=v.draws.size();
        terrain();
        if(v.draws.size()!=limit)return 329;
        src[6143]=120;
        cutout.opaque=true;
        terrain();terrain();
        if(v.draws.back().terrainIndices||v.draws.back().mesh==plants)return 330;
        v.memory.texture.erase(807);
        v.traceWorld=tracing;
        s=old;
        puts("Model input generations, changing terrain visibility and out-of-bounds rejection passed");
    }
    // Verify each occurrence independently of submission order. A shorter
    // frame must never keep the preceding frame's occluders.
    {
        View test;
        test.reflections=true;
        PreparedBatch a,b,c;
        a.stampRays(1);a.rays.resize(3);a.uv.resize(3);
        b.stampRays(2);b.rays.resize(6);b.uv.resize(6);
        c.stampRays(3);c.rays.resize(3);c.uv.resize(3);
        a.rays[0].x=7;b.rays[0].x=11;b.uv[0].offset=12;
        bool exact=true;
        auto first=[&](PreparedBatch& batch,unsigned copy=0){
            return test.residentRanges.at(batch.visibility.at(copy).slot).first;
        };
        auto collect=[&](std::initializer_list<PreparedBatch*> batches,unsigned frames=1){
            while(frames--){
                test.beginResident();
                std::vector<std::pair<unsigned,PreparedBatch*>> visible;
                size_t used=0;
                for(auto batch:batches){
                    if(!test.reuseResident(*batch))continue; // Submitted unchanged to the moving stream.
                    visible.emplace_back(batch->visibility[batch->rayUses-1].slot,batch);
                }
                test.truncateResident();
                for(unsigned slot:test.residentOrder){
                    auto match=std::find_if(visible.begin(),visible.end(),[&](const auto& pair){return pair.first==slot;});
                    if(match==visible.end()){exact=false;break;}
                    auto batch=match->second;
                    visible.erase(match);
                    const auto& range=test.residentRanges.at(slot);
                    const auto n=batch->rays.size();
                    exact&=range.first==used&&range.count==n&&range.stamp==batch->rayStamp;
                    exact&=test.world.resident.size()>=used+n&&
                        !memcmp(test.world.resident.data()+used,batch->rays.data(),n*sizeof(utvk::RayVertex));
                    if(test.reflections)exact&=test.world.residentUV.size()>=used+n&&
                        !memcmp(test.world.residentUV.data()+used,batch->uv.data(),n*sizeof(utvk::RayUV));
                    used+=n;
                }
                exact&=visible.empty();
                exact&=test.world.resident.size()==used&&test.world.residentUV.size()==(test.reflections?used:0);
            }
            return test.world.residentRevision;
        };
        collect({&a,&b,&a},11);
        if(!test.world.resident.empty())return 98;
        auto generation=collect({&a,&b,&a});
        if(collect({&a,&b,&a})!=generation||test.world.resident.size()!=12||
           test.world.residentUV[3].offset!=12)return 91;
        if(collect({&a,&b})==generation||test.world.resident.size()!=9||
           test.world.residentBase!=generation||test.world.residentPrefix!=9)return 92;
        generation=test.world.residentRevision;
        for(unsigned i=0;i<8;++i)
            if(collect({&a,&b})!=generation||collect({&a,&c,&b,&a})!=generation||
               test.world.resident.size()!=9)return 96;
        if(collect({&b,&a})!=generation||test.world.resident[first(b)].x!=11||
           test.world.resident[first(a)].x!=7)return 93;
        a.stampRays(4);a.uv[0].offset=42;
        if(collect({&b,&a})==generation||test.world.resident.size()!=6||test.world.residentPrefix!=0)return 94;
        collect({&b,&a},4); // At frame 36 the new stamp has only five observations.
        if(test.world.resident.size()!=6)return 99;
        collect({&b,&a},12);
        if(test.world.resident.size()!=9||test.world.residentUV[first(a)].offset!=42)return 97;
        // Check reordered, shortened and expanded frames with duplicates.
        c.rays[0].x=27;c.uv[0].offset=73;
        generation=collect({&b,&a,&c},24);
        if(collect({&c,&a,&b})!=generation||test.world.residentUV[first(a)].offset!=42||
           test.world.resident[first(b)].x!=11)return 116;
        generation=collect({&c,&a,&a,&b},24);
        if(collect({&c,&a,&b,&a})!=generation||test.world.resident.size()!=15||
           test.world.residentUV[first(a,1)].offset!=42)return 117;
        collect({&c,&a,&a});
        if(test.world.resident.size()!=9||test.world.residentUV[first(a,1)].offset!=42)return 119;
        collect({&b,&a,&c},24);
        if(test.world.resident.size()!=12||test.world.resident[first(c)].x!=27)return 118;
        collect({});
        test.reflections=false;
        collect({&b},11);
        if(!exact||test.world.resident.size()!=6||!test.world.residentUV.empty())return 95;
        puts("Resident subset, intermittent and duplicate batches, UV changes and reflection toggle passed");
    }

    // Opaque Z writes are also used for two-sided alpha-tested grass.
    // Only the raster pass can see through the transparent texels.
    s.useStaticLighting=s.useDynamicLighting=false;
    auto& mat=s.material;
    mat=MaterialDesc{};
    mat.stages[0].isValid=true;
    mat.stages[0].texCacheId=19;
    mat.twoSided=mat.alphaTest=true;
    mat.alphaRef=127;
    v.memory.texture[19].opaque=false;
    const auto solids=v.world.transient.size();
    const auto draws=v.draws.size();
    draw();
    if(v.world.transient.size()!=solids||v.draws.size()!=draws+1||!v.draws.back().zWrite)return 16;
    mat.twoSided=false;
    draw();
    if(v.world.transient.size()!=solids||v.draws.size()!=draws+2||!v.draws.back().zWrite)return 16;
    mat.twoSided=true;
    v.memory.texture[19].opaque=true;
    draw();
    if(v.world.transient.size()!=solids+6)return 17;

    // Both terrain layers must receive the sun, even the blended pass.
    mat=MaterialDesc{};
    mat.mode=MaterialMode::Terrain;
    mat.stages[0].isValid=mat.stages[1].isValid=true;
    mat.stages[0].texCacheId=19;
    mat.stages[1].texCacheId=21;
    draw();
    if(!v.draws.back().relight||v.draws.back().lightmap!=21||!v.draws.back().zWrite)return 18;
    mat.blendMode=BlendMode::AlphaBlend;
    mat.alphaTest=true;
    mat.zWrite=false;
    draw();
    if(!v.draws.back().relight||v.draws.back().zWrite||v.verts.back().lightScale>=0)return 19;

    // Terrain decoration stores its bitmap in the self-illumination slot.
    mat=MaterialDesc{};
    mat.mode=MaterialMode::Shader;
    mat.stages[4].isValid=true;
    mat.stages[4].texCacheId=19;
    mat.legacySlotMask=16;
    mat.twoSided=mat.alphaTest=true;
    mat.alphaRef=128;
    mat.blendMode=BlendMode::AlphaBlend;
    // At 32 triangles we can reuse the decoded stream. A change to the
    // distance fade still invalidates both alpha and the cutout threshold.
    stream.vbo=9;
    int coverDecodes=0;
    auto cover=[&](){
        preparedList(backend,reinterpret_cast<const uint8_t*>(src),96,0,false,false,[&](){
            ++coverDecodes;
            std::copy_n(src,96,expanded);
            writeTriangles(backend,vertices,4,false,false,expanded,96);
        });
    };
    s.globalColor=0x80306091u;
    {
        const auto start=v.verts.size(),at=v.indices.size(),rays=v.world.transient.size();
        const auto model=s.model;
        cover();
        const auto a=v.draws.back();
        if(!a.coverInstance||!a.mesh||!a.relight||a.emissive||a.mesh->verts.back().worldNormal[3]!=127||
           a.mesh->indices.size()!=96||a.mesh->verts.back().color!=0xffffffffu)return 20;
        if(coverDecodes!=1||a.coverColor!=0x80ffc060u||
           fabsf(a.coverAlpha-(128.f/255.f)*(128.f/255.f))>1.e-6f)return 64;
        s.globalColor=0x40306091u;
        s.model.m[12]+=125;s.model.m[0]*=-1;
        cover();
        const auto b=v.draws.back();
        if(coverDecodes!=1||!a.joinsCover(b)||b.coverColor!=0x40ffc060u||
           fabsf(b.coverAlpha-(128.f/255.f)*(64.f/255.f))>1.e-6f||
           !memcmp(&a.current,&b.current,sizeof(a.current))||!memcmp(&a.previous,&b.previous,sizeof(a.previous)))
            return 65;
        s.model=model;s.globalColor=0x80306091u;
        cover();
        if(coverDecodes!=1||v.draws.back().coverColor!=a.coverColor||v.draws.back().mesh!=a.mesh||
           v.verts.size()!=start||v.indices.size()!=at||v.world.transient.size()!=rays)return 66;
        // Compare direct replay with the full material path on the exact
        // same immutable mesh while the per-draw state keeps changing.
        const auto initial=s;
        PreparedBatch reference;
        reference.mesh=a.mesh;reference.sharedCover=reference.cover=true;
        for(unsigned j=0;j<16;++j){
            s.model.m[12]=float(j*61);
            s.zBias=int(j)-7;s.stencil.ref=271+j;
            s.fog.enabled=(j&1)!=0;s.fog.end=650.f+j;
            s.globalColor=0x70df051u*(j+1);
            mat.zTest=(j&2)!=0;mat.zWrite=(j&4)!=0;
            mat.alphaRef=uint8_t(j*17);mat.hasColorMod=(j&8)!=0;
            mat.colorModTint={.5f,.28f,.61f,.7f};
            mat.stages[4].hasConstColor=(j&1)!=0;
            mat.stages[4].constColor={.82f,.16f,.1f,.4f};
            cover();
            const auto instance=v.draws.back();
            writeTriangles(backend,nullptr,a.count,false,false,a.mesh->indices.data(),a.indexCount,&reference);
            const auto& full=v.draws.back();
            if(coverDecodes!=1||!instance.joinsCover(full)||instance.coverColor!=full.coverColor||
               instance.coverAlpha!=full.coverAlpha||memcmp(&instance.current,&full.current,sizeof(full.current))||
               memcmp(&instance.previous,&full.previous,sizeof(full.previous)))return 306;
        }
        s=initial;
        src[95]^=1;cover();
        if(coverDecodes!=2||v.draws.back().mesh==a.mesh||!v.draws.back().mesh||
           v.draws.back().mesh->indices.back()!=src[95])return 302;
        src[95]^=1;
        ++v.memory.generations[9];cover();
        const auto changed=v.draws.back().mesh;
        if(coverDecodes!=3||!changed||changed==a.mesh)return 303;
        mat.stages[4].texMatrix.m[8]+=.25f;cover();
        if(coverDecodes!=4||!v.draws.back().mesh||v.draws.back().mesh==changed)return 304;
        mat.stages[4].texMatrix.m[8]-=.25f;
        s.useStaticLighting=true;cover();
        if(v.draws.back().coverInstance)return 305;
        s.useStaticLighting=false;
        mat.legacySlotMask|=2;
        mat.stages[1].isValid=true;mat.stages[1].texCacheId=21;
        cover();
        if(v.draws.back().coverInstance||v.draws.back().opacity!=21)return 307;
        s=initial;
        coverDecodes=0;
        puts("Shared grass geometry, independent motion, colour, cutoff and replacement passed");
    }
    // Lostfaith uses two-sided ferns with one diffuse/opacity texture.
    // An untagged two-sided alpha blend must remain untouched.
    mat.stages[4].isValid=false;
    mat.stages[0].isValid=mat.stages[1].isValid=true;
    mat.stages[0].texCacheId=mat.stages[1].texCacheId=95;
    mat.legacySlotMask=3;
    mat.zWrite=false;
    mat.alphaRef=0;
    v.memory.texture[95].opaque=false;
    s.globalColor=0x80080604u;
    draw();
    if(v.draws.back().relight||v.verts.back().color!=0x80040608u)return 130;
    TagFern(backend,95);
    cover();
    if(!v.draws.back().relight||v.draws.back().emissive||v.verts.back().worldNormal[3]!=127||
       (v.verts.back().color&255)<70||(v.verts.back().color>>24)!=128)return 131;
    s.globalColor=0x40080604u;
    cover();
    if(coverDecodes!=1||v.draws.back().coverInstance||(v.verts.back().color>>24)!=64||v.verts.back().alphaRef!=0)return 132;
    s.useStaticLighting=true;
    draw();
    if(!v.draws.back().relight||v.verts.back().worldNormal[3]!=127)return 133;
    s.useStaticLighting=false;
    puts("Fern lighting, distance fade and untagged material control passed");
    stream.vbo=1;
    s.globalColor=0xffffffffu;
    puts("Masked live geometry, terrain weights and ground cover lighting passed");

    // The two different textures in the stock CTF cloth are added,
    // and slot 3 controls the reflection independently of cutout alpha.
    using D=utvk::Draw;
    // Stock duct shader with alpha carried by its base map. The same
    // bitmap used on a held skin must retain the weapon's own weight.
    mat=MaterialDesc{};
    mat.mode=MaterialMode::Shader;
    mat.legacySlotMask=13;
    mat.stages[0].isValid=true;mat.stages[0].texCacheId=100;
    mat.stages[3]=mat.stages[0];
    mat.stages[2].isValid=mat.stages[2].isCubemap=true;
    mat.stages[2].texCacheId=101;
    draw();
    if(!v.draws.back().environment||v.draws.back().layers!=D::AlbedoSpecular)return 191;
    v.foreground=true;
    draw();
    if(v.draws.back().layers||v.draws.back().surface!=D::HalfReflection)return 192;
    v.foreground=false;
    mat.stages[3].texCacheId=102;
    draw();
    if(v.draws.back().layers==D::AlbedoSpecular)return 193;
    mat=MaterialDesc{};
    mat.mode=MaterialMode::Shader;
    for(unsigned i=0;i<5;++i){
        mat.stages[i].isValid=true;
        mat.stages[i].texCacheId=100+i;
    }
    mat.stages[1]=mat.stages[0];
    mat.stages[2].isCubemap=true;
    mat.legacySlotMask=15;
    mat.diffuseExprRef=kExprNodeBase;
    mat.numCombineNodes=1;
    auto& node=mat.combineNodes[0];
    node.op=CombineOp::Add;node.arg1=0;node.arg2=4;
    draw();
    const auto cloth=v.draws.back();
    if(cloth.layers!=D::AddSpecMask||cloth.opacity!=104||cloth.specular!=102||
       cloth.lightmap!=103||cloth.emissive||!cloth.environment||cloth.surface)return 21;
    mat.alphaTest=mat.twoSided=true;
    mat.alphaRef=83;
    mat.blendMode=BlendMode::AlphaBlend;
    s.useStaticLighting=s.modulateLighting2X=true;
    vertices[0].color=0xff252525;
    draw();
    const auto flag=v.draws.back();
    if(!flag.emissive||flag.relight||flag.layers!=D::AddSpecMask||
       v.verts[flag.first].color!=0xffffffffu||v.verts[flag.first].lightScale!=1)return 38;
    s.useStaticLighting=s.modulateLighting2X=false;

    // AS-Mothership: the planet is an opaque sky BSP face. Its authored
    // terminator must survive a black lightmap and a dark vertex stream.
    mat=MaterialDesc{};
    mat.stages[0].isValid=true;mat.stages[0].texCacheId=121;
    s.lightmapCacheId=122;
    s.useStaticLighting=s.modulateLighting2X=true;
    writeTriangles(backend,vertices,4,true,true,indices,6);
    if(v.draws.back().lightmap!=122||v.draws.back().emissive)return 201;
    mat.emissiveOverride=true;
    writeTriangles(backend,vertices,4,true,true,indices,6);
    const auto earth=v.draws.back();
    if(earth.lightmap||!earth.emissive||earth.relight||earth.blend||earth.layers||earth.surface||
       !earth.zWrite||earth.texture!=121||v.verts[earth.first].color!=0xffffffffu||
       v.verts[earth.first].lightScale!=1)return 202;
    s.lightmapCacheId=0;
    s.useStaticLighting=s.modulateLighting2X=false;
    puts("Mothership planet keeps the authored day/night gradient without a second shadow");

    mat=MaterialDesc{};
    mat.mode=MaterialMode::Shader;
    mat.stages[0].isValid=true;mat.stages[0].texCacheId=123;
    mat.stages[4]=mat.stages[0];
    draw();
    if(!v.draws.back().emissive||v.draws.back().relight)return 22;
    mat.legacySlotMask=1;
    mat.stages[1]=mat.stages[0];mat.stages[1].texCacheId=124;
    mat.diffuseExprRef=kExprNodeBase;mat.numCombineNodes=1;
    node.op=CombineOp::AlphaBlendWithMask;node.arg1=0;node.arg2=1;
    node.invertMask=true;node.mask=kExprVertexColor;
    mat.emissiveOverride=true;mat.emissiveScale=1.35f;
    vertices[0].color=0x44ffffffu;
    backend.SetFog({true,100,300,{1,.5f,0,0}});
    backend.Clear(true,1,.5f,0,0,false,1,false,0);
    draw();
    const auto lava=v.draws.back();
    if(lava.layers!=(D::MaskedDiffuse|D::InvertMask)||lava.lightmap!=124||
       lava.surface!=(D::HotSurface|D::VertexMask|D::DistanceFog)||
       !lava.clearColor||lava.clearRGBA!=0x80ff||lava.fog.start!=100||
       lava.fog.rgb!=0x80ff||v.verts[lava.first].color>>24!=0x44)return 23;
    mat=MaterialDesc{};
    mat.mode=MaterialMode::Combiner;
    mat.stages[0].isValid=mat.stages[0].isCubemap=true;
    mat.stages[1].isValid=true;mat.stages[1].texCacheId=432;
    v.foreground=true;
    draw();
    if(v.draws.back().surface!=D::HalfReflection||v.draws.back().clearColor||
       v.draws.back().texture!=432)return 24;
    // Same finish on WeaponSpecMap2, plain pickup bitmap, and
    // mirror-only attachment poses, with no emission from the body.
    using W=utvk::WeaponFinish;
    constexpr unsigned reduced=D::WeaponMetal|D::HalfReflection|D::QuarterReflection;
    SetWeaponFinish(backend,W::Reduced);
    draw();
    if(v.draws.back().surface!=reduced||
       !v.draws.back().environment||v.draws.back().emissive)return 180;
    v.foreground=false;
    backend.PushState();
    backend.SetFog({});
    backend.SetMaterial(MaterialDesc{});
    mat.stages[0].isValid=true;mat.stages[0].texCacheId=432;
    draw();
    if(v.draws.back().surface||v.draws.back().environment)return 201;
    SetWeaponFinish(backend,W::Reduced);
    draw();
    if(v.draws.back().surface!=reduced||!v.draws.back().environment||v.draws.back().emissive||
       v.world.liveUV.empty()||(v.world.liveUV.back().offset&0x47000000u)!=0x47000000u)return 181;
    SetWeaponFinish(backend,W::Metal);
    draw();
    if(v.draws.back().surface!=(D::WeaponMetal|D::HalfReflection)||!v.draws.back().environment||
       v.draws.back().emissive||v.world.health.active())return 202;
    auto beforePose=v.world.liveUV.size();
    v.collecting=true;
    draw();
    v.collecting=false;
    if(v.world.liveUV.size()!=beforePose+6||
       (v.world.liveUV.back().offset&0x47000000u)!=0x46000000u)return 203;
    // Both Shock variants, the classic sniper, Minigun and the
    // Redeemer have distinct weights on their previous finishes.
    auto checkFinish=[&](W skin,unsigned flags,unsigned profile,unsigned lens=0){
        SetWeaponFinish(backend,skin);
        for(bool held:{true,false}){
            v.foreground=held;
            draw();
            const auto& d=v.draws.back();
            const auto expected=D::HalfReflection|flags|(held?lens:0u);
            if(!d.environment||d.emissive||d.ui!=held||d.surface!=expected)return false;
        }
        v.collecting=true;
        draw();
        v.collecting=false;
        const auto& uv=v.world.liveUV.back();
        return (((uv.offset>>24)&7u)|((uv.shape>>27)&8u))==profile;
    };
    if(!checkFinish(W::Shock,D::WeaponMetal|D::QuarterReflection|D::Reflection67,5)||
       !checkFinish(W::ShockGlass,D::QuarterReflection|D::Reflection67,2)||
       !checkFinish(W::Glass,D::QuarterReflection,1)||
       !checkFinish(W::BioGlass,D::QuarterReflection|D::Reflection50,8)||
       !checkFinish(W::BioMetal,D::WeaponMetal|D::QuarterReflection|D::Reflection50,9)||
       !checkFinish(W::Redeemer,D::WeaponMetal|D::Reflection20,3)||
       !checkFinish(W::Satin,D::WeaponMetal|D::Reflection67,4)||
       !checkFinish(W::SniperLens,D::WeaponMetal|D::Reflection67,4,D::SniperLens)||
       !checkFinish(W::MineLayer,D::WeaponMetal|D::Reflection67,4)||
       !checkFinish(W::GrenadeLauncher,D::WeaponMetal|D::QuarterReflection,7)||
       !checkFinish(W::AVRiL,D::WeaponMetal|D::QuarterReflection,7))return 225;
    SetWeaponFinish(backend,W::ShockGlass);
    mat.blendMode=BlendMode::AlphaBlend;
    draw();
    if(v.draws.back().surface!=(D::HalfReflection|D::QuarterReflection|D::Reflection67)||
       !v.draws.back().environment)return 204;
    SetWeaponFinish(backend,W::AVRiL);
    mat.blendMode=BlendMode::Overwrite;
    std::vector<uint32_t> ammoIndices(148*3);
    writeTriangles(backend,vertices,4,true,false,ammoIndices.data(),ammoIndices.size());
    if(v.draws.back().surface||v.draws.back().environment)return 205;
    backend.PopState();
    if(v.weapon!=W::Reduced)return 206;
    SetWeaponFinish(backend,W::LightningDisplay);
    draw();
    if(v.draws.back().emissive||v.draws.back().surface&D::LightningDisplay)return 182;
    v.foreground=true;
    draw();
    if(!v.draws.back().emissive||
       v.draws.back().surface!=(D::HalfReflection|D::QuarterReflection|D::LightningDisplay))return 183;
    mat.stages[0].isCubemap=false;
    mat.stages[0].texCacheId=432;
    mat.stages[1].texCacheId=433;
    mat.stages[2]=mat.stages[1];
    mat.combineOp=CombineOp::AlphaBlendWithMask;
    draw();
    if(!v.draws.back().emissive||v.draws.back().surface!=D::LightningDisplay||
       v.draws.back().lightmap!=433||v.draws.back().layers!=D::MaskedDiffuse||v.draws.back().environment)return 184;
    SetWeaponFinish(backend,W::LightningSight);
    draw();
    if(!v.draws.back().emissive||!v.draws.back().environment||
       v.draws.back().surface!=(D::HalfReflection|D::LightningDisplay)||
       v.draws.back().lightmap!=433||v.draws.back().layers!=D::MaskedDiffuse)return 237;
    v.foreground=false;
    draw();
    if(v.draws.back().environment||v.draws.back().surface&D::LightningDisplay)return 238;
    SetWeaponFinish(backend,W::None);
    puts("CTF colour, sky, lava, fog, weapon finishes on held, pickup and mirrored meshes passed");

    mat=MaterialDesc{};
    mat.stages[0].isValid=true;mat.stages[0].texCacheId=877;
    v.memory.texture.try_emplace(877);
    const unsigned coating=D::HalfReflection|D::Reflection20;
    const unsigned reflectance=D::HalfReflection|D::Reflection50|D::QuarterReflection;
    TagLaminate(backend,877,false);
    draw();
    if(!v.draws.back().environment||(v.draws.back().surface&reflectance)!=(coating|D::QuarterReflection))return 281;
    TagLaminate(backend,877,true);
    draw();
    if(!v.draws.back().environment||(v.draws.back().surface&reflectance)!=coating)return 282;
    mat.blendMode=BlendMode::AlphaBlend;
    draw();
    if(v.draws.back().environment)return 283;
    puts("Opaque varnish, enamel and polished stone reflectance and translucent isolation passed");

    // Rankin's panes share a single bitmap for diffuse and opacity.
    // A web or another shader using different opacity must not inherit it.
    v.foreground=false;
    mat=MaterialDesc{};
    mat.mode=MaterialMode::Shader;
    mat.twoSided=mat.alphaTest=true;
    mat.blendMode=BlendMode::AlphaBlend;
    mat.zWrite=false;
    mat.stages[0].isValid=true;mat.stages[0].texCacheId=871;
    mat.stages[1]=mat.stages[0];
    v.memory.texture.try_emplace(871);
    draw();
    if(v.draws.back().environment||v.draws.back().layers)return 226;
    TagRankinPane(backend,871);
    draw();
    if(!v.draws.back().environment||v.draws.back().layers!=D::RankinPane||
       v.draws.back().zWrite||(v.draws.back().surface&D::GlassShell))return 227;
    mat.stages[1].texCacheId=872;
    draw();
    if(v.draws.back().environment||v.draws.back().layers!=D::TextureAlpha)return 228;
    puts("Rankin single pane, two-sided transparency and unrelated mask isolation passed");

    mat=MaterialDesc{};
    mat.mode=MaterialMode::Shader;
    mat.legacySlotMask=13;
    mat.stages[0].isValid=true;mat.stages[0].texCacheId=873;
    mat.stages[2]=mat.stages[3]=mat.stages[0];
    mat.stages[2].isCubemap=true;mat.stages[2].texCacheId=874;
    mat.stages[3].texCacheId=875;
    v.memory.texture.try_emplace(875);
    draw();
    if(v.draws.back().surface&D::IceMaterial)return 270;
    TagIceMask(backend,875);
    draw();
    if(!v.draws.back().environment||v.draws.back().surface&D::ReflectWater)return 271;
    if(!(v.draws.back().surface&D::IceMaterial))return 272;
    if(v.draws.back().specular!=875||v.draws.back().layers)return 273;
    puts("IceTomb solid ice uses the separate gloss bitmap without water transmission");

    // Graded paving overlays receive the same light as the ground below.
    // The alpha pattern alone must not relight glass, cloth or emitters.
    v.foreground=false;
    s.useStaticLighting=true;
    mat=MaterialDesc{};
    mat.stages[0].isValid=true;
    mat.stages[0].texCacheId=900;
    mat.blendMode=BlendMode::AlphaBlend;
    mat.alphaTest=true;
    uint32_t road[32*64]{};
    for(unsigned i=512;i<2048;++i)road[i]=i<1024?0x80505050u:0xff707070u;
    TextureUploadDesc image{};
    image.cacheId=900;
    image.numMips=1;
    image.mips[0][0]={road,sizeof(road),64,32};
    if(!backend.UploadTexture2D(image))return 25;
    for(auto& vertex:vertices)vertex.normal[2]=1;
    draw();
    if(!v.draws.back().relight||v.draws.back().bakedShadow||!v.draws.back().zWrite)return 26;
    // A named seam may have no baked vertex lighting at all. UE2
    // bUnlit disables both lighting streams, not MaterialDesc::unlit.
    TagRoadOverlay(backend,900);
    s.useStaticLighting=false;
    draw();
    if(!v.draws.back().relight||v.draws.back().zWrite||!v.draws.back().zTest)return 281;
    mat.unlit=true;
    draw();
    if(v.draws.back().relight||v.draws.back().zWrite||!v.draws.back().zTest)return 282;
    s.useStaticLighting=true;
    mat.unlit=false;
    if(!backend.UploadTexture2D(image))return 283;
    draw();
    if(!v.draws.back().zWrite)return 284;
    vertices[0].normal[2]=0;
    draw();
    if(v.draws.back().relight)return 27;
    vertices[0].normal[2]=1;
    mat.mode=MaterialMode::Shader;
    draw();
    if(v.draws.back().relight)return 28;
    mat.mode=MaterialMode::Simple;
    mat.emissiveOverride=true;
    draw();
    if(v.draws.back().relight)return 29;
    mat.emissiveOverride=false;
    // No material names or road tags. Repack the same three alpha bands
    // in a square atlas. A static, unlit stream must still receive the
    // sun, without changing Z or treating particles as ground.
    {
        uint32_t square[32*32];
        for(unsigned i=0;i<1024;++i)square[i]=road[2*i];
        image.mips[0][0]={square,sizeof(square),32,32};
        if(!backend.UploadTexture2D(image)||v.memory.texture[900].roadOverlay)return 370;
        const auto layout=s.streams;
        s.streams.streamCount=1;
        s.streams.streams[0].cacheId=417;
        const auto alphaRef=mat.alphaRef;
        mat.alphaRef=0;
        for(bool lit:{true,false}){
            s.useStaticLighting=lit;
            draw();
            if(!v.draws.back().relight||!v.draws.back().zWrite||v.draws.back().emissive)return 371;
        }
        s.streams.streams[0].cacheId=0;
        draw();
        if(v.draws.back().relight)return 372;
        s.streams.streams[0].cacheId=417;
        mat.twoSided=true;
        draw();
        if(v.draws.back().relight)return 373;
        mat.twoSided=false;
        for(auto& c:square)c=(c&0xff000000u)|0x808080u;
        if(!backend.UploadTexture2D(image))return 374;
        draw();
        if(v.draws.back().relight)return 375;
        for(auto fmt:{TexFormat::DXT3,TexFormat::DXT5}){
            uint32_t bc[16][4]{};
            for(unsigned i=4;i<16;++i){
                if(fmt==TexFormat::DXT3)bc[i][0]=bc[i][1]=i<8?0x88888888u:0xffffffffu;
                else bc[i][0]=i<8?128:255;
                bc[i][2]=i<8?0x4208u:0x8300u;
            }
            if(!gradedDiffuse(fmt,&bc[0][0],16,16))return 376;
            if(gradedDiffuse(fmt,&bc[0][0],15,16))return 377;
        }
        mat.alphaRef=alphaRef;
        s.useStaticLighting=true;
        s.streams=layout;
    }
    for(unsigned ink:{0x030406u,0x050709u})for(int width:{32,64}){
        for(auto& pixel:road)pixel=(pixel&0x80000000u)|ink;
        image.mips[0][0]={road,sizeof(road),width,2048/width};
        if(!backend.UploadTexture2D(image))return 30;
        draw();
        if(!v.draws.back().bakedShadow||v.draws.back().relight||
           v.draws.back().zWrite||!v.draws.back().zTest)return 31;
    }
    puts("Paving overlay lighting and baked shadow isolation passed");

    // Graded, nearly transparent shadow quads must leave the carpet depth
    // alone. Do not lose their ink or promote them to skippable baked AO.
    {
        static UrGLBackend contact;
        auto& world=registry()[&contact];
        world.renderer=std::make_unique<utvk::Renderer>(utvk::Extent{1920,1200},utvk::Options{});
        contact.BeginFrame(1920,1200);
        auto& state=contact.State();
        state.proj=perspective;
        auto& material=state.material;
        material.unlit=material.alphaTest=true;
        material.blendMode=BlendMode::AlphaBlend;
        material.stages[0].isValid=true;
        material.stages[0].texCacheId=901;
        TextureUploadDesc stamp{};
        stamp.cacheId=901;stamp.numMips=1;
        uint32_t mask[32*32];
        for(unsigned j=0;j<32;++j)for(unsigned i=0;i<32;++i){
            const auto edge=std::min({i,j,31-i,31-j});
            mask[j*32+i]=0x000e0908u|((edge*edge/3)<<24);
        }
        stamp.mips[0][0]={mask,sizeof(mask),32,32};
        if(!contact.UploadTexture2D(stamp))return 317;
        GeoVertex quad[4]{};
        for(unsigned i=0;i<4;++i){
            quad[i].x=quad[i].uv[0][0]=float(i==1||i==2);
            quad[i].y=quad[i].uv[0][1]=float(i>=2);
        }
        auto submit=[&](){writeTriangles(contact,quad,4,false,false,indices,6);};
        auto valid=[&](){
            const auto& d=world.draws.back();
            return d.zTest&&!d.zWrite&&!d.bakedShadow&&d.texture==901&&
                   d.blend==unsigned(BlendMode::AlphaBlend)&&d.indexCount==6;
        };
        submit();
        if(!valid())return 318;
        PreparedBatch cache;
        cache.globalColor=state.globalColor;
        cache.mesh=std::make_shared<const utvk::RasterMesh>(world.verts.data(),4,indices,6);
        writeTriangles(contact,nullptr,4,false,false,indices,6,&cache);
        if(!valid()||world.memory.reused!=4)return 319;
        state.model.m[6]=1.f;
        submit();
        if(!world.draws.back().zWrite)return 320;
        state.model.m[6]=0;
        quad[1].uv[0][0]=.5f;
        submit();
        if(!world.draws.back().zWrite)return 321;
        quad[1].uv[0][0]=1;
        material.alphaRef=64;
        submit();
        if(!world.draws.back().zWrite)return 322;
        material.alphaRef=0;
        for(auto index:{0,500,700}){
            const auto old=mask[index];
            mask[index]^=index==0?0x11000000u:index==500?1u:0xff000000u;
            if(!contact.UploadTexture2D(stamp))return 323;
            submit();
            if(!world.draws.back().zWrite)return 324;
            mask[index]=old;
        }
        for(auto format:{TexFormat::DXT3,TexFormat::DXT5}){
            uint32_t blocks[16*4]{};
            for(unsigned k=0;k<4;++k){
                auto* b=blocks+(5+(k/2)*4+k%2)*4;
                if(format==TexFormat::DXT3)b[0]=b[1]=(1+k)*0x11111111u;
                else b[0]=(1+k)*17;
            }
            if(!contactMask(format,blocks,16,16))return 325;
            blocks[0]=1;
            if(contactMask(format,blocks,16,16))return 326;
        }
        puts("Transparent contact shadow colour, receiver depth, cache, non-decal and BC controls passed");
    }

    // Outrigger's sky is an unlit panner with a rotating world cube,
    // not a reflection receiver. Keep the sky zone's orange fog.
    s=RenderState{};
    s.proj=perspective;
    s.model.m[14]=10;
    backend.SetFog({true,100,1250,{1,.5f,0,0}});
    mat.mode=MaterialMode::Shader;
    mat.modulateSpecular2X=true;
    mat.legacySlotMask=20;
    mat.stages[4].isValid=true;
    mat.stages[4].texCacheId=81;
    mat.stages[2].isValid=mat.stages[2].isCubemap=true;
    mat.stages[2].texCacheId=82;
    mat.stages[2].coordSource=10;
    mat.stages[2].texMatrix.m[0]=mat.stages[2].texMatrix.m[10]=0;
    mat.stages[2].texMatrix.m[8]=1;
    mat.stages[2].texMatrix.m[2]=-1;
    draw();
    if(v.draws.back().layers||!v.draws.back().environment)return 247;
    mat.emissiveOverride=true;
    draw();
    const auto& sky=v.draws.back();
    if(sky.layers!=D::RockSky||sky.environment||sky.relight||!sky.emissive||
       sky.texture!=81||sky.specular!=82||sky.surface!=D::DistanceFog||
       v.layerVerts[sky.firstLayer].reflection[0]!=-10)return 248;
    puts("Outrigger sky, cube orientation and independent fog passed");

    // ShieldFinal uses a projected camera-space gradient for both
    // diffuse and emission. Static meshes must follow camera movement.
    s=RenderState{};
    s.proj=perspective;
    s.model.m[14]=10;
    mat.mode=MaterialMode::Shader;
    auto& env=mat.stages[0];
    env.isValid=env.projected=true;
    env.texCacheId=19;
    env.coordSource=11;
    env.texMatrix.m[8]=.125f;
    env.texMatrix.m[10]=2;
    mat.stages[4]=env;
    draw();
    const auto core=v.draws.back();
    if(core.layers!=D::EnvGradient||!core.environment||!core.emissive||core.relight||
       core.blend||!core.zWrite||core.lightmap)return 32;
    const auto& uv=v.layerVerts[core.firstLayer].reflection;
    if(uv[0]!=.625f||uv[1]!=.5f||uv[2]!=2||v.verts[core.first].u!=vertices[0].uv[0][0]||
       v.world.liveUV.size()<6||
       v.world.liveUV[v.world.liveUV.size()-6].u!=.3125f)return 33;
    s.view.m[12]=10;
    draw();
    if(fabsf(v.layerVerts[v.draws.back().firstLayer].reflection[0]-.9785534f)>.00001f)return 34;
    mat.blendMode=BlendMode::Translucent;
    mat.zWrite=false;
    env.coordSource=mat.stages[4].coordSource=0;
    draw(); // ShieldPanFinal.
    if(v.draws.back().environment||v.draws.back().layers||!v.draws.back().emissive)return 35;
    mat.blendMode=BlendMode::Brighten;
    mat.zWrite=true;
    env.coordSource=mat.stages[4].coordSource=11;
    draw(); // The health pickup's translucent 2D glass.
    if(v.draws.back().environment||v.draws.back().layers)return 36;
    env.isCubemap=mat.stages[4].isCubemap=true;
    draw(); // FinalHealthGlass.
    if(!v.draws.back().environment||v.draws.back().layers!=D::EnvBase)return 37;
    puts("Shield gradient, reflected UVs and separate pickup effects passed");

    // MHInnerS is additive. Its centre cannot be recovered from depth.
    backend.BeginFrame(1920,1200);
    s.proj=perspective;
    s.proj.m[5]=1.6f;
    s.proj.m[14]=-1;
    s.model.m[12]=32;
    s.model.m[14]=128;
    mat.mode=MaterialMode::Shader;
    mat.blendMode=BlendMode::Additive;
    mat.zWrite=false;
    for(unsigned i=0;i<4;++i){
        mat.stages[i].isValid=true;
        mat.stages[i].texCacheId=100+i;
    }
    mat.stages[1].texMatrix.m[9]=.375f;
    mat.stages[2].isCubemap=true;
    mat.legacySlotMask=13;
    mat.diffuseExprRef=mat.selfIllumExprRef=kExprNodeBase;
    mat.numCombineNodes=1;
    node.op=CombineOp::AlphaBlendWithMask;
    node.arg1=0;node.arg2=node.mask=1;
    draw();draw();
    const auto& health=v.world.health;
    const auto vial=v.draws.back();
    if(vial.layers!=D::Vial||!vial.environment||!vial.emissive||vial.relight||vial.zWrite||
       vial.opacity!=101||vial.lightmap!=103||vial.specular!=102||
       v.layerVerts[vial.firstLayer].a[1]!=.375f)return 39;
    const auto& pickups=v.world.fireflies.pickupSources;
    if(health.active()||pickups[0].x!=32.f||pickups[0].z!=128||pickups[0].w!=76||
       pickups[1].w||health.projection[1]!=-.625f||health.projection[3]!=-1)return 40;
    // FinalHealthCore on a thin +25 cross and on the broader +100 keg.
    s.model.m[12]=0;
    mat.blendMode=BlendMode::AlphaModulate;
    mat.zWrite=mat.twoSided=true;
    mat.stages[1].isCubemap=true;
    mat.stages[2].isCubemap=false;
    mat.stages[2].coordSource=11;
    mat.stages[3]=mat.stages[0];
    mat.extraConstColors[0]={0,0,.55f,0};
    mat.numCombineNodes=2;
    auto& sum=mat.combineNodes[1];
    sum.op=CombineOp::Add;sum.arg1=kExprConstBase;sum.arg2=1;
    node.op=CombineOp::Add;node.arg1=kExprNodeBase+1;node.arg2=node.mask=0;
    vertices[3].x=0;
    draw();
    if(v.draws.back().layers!=D::EnvAddSpec||(v.draws.back().surface&(D::MidHealth|D::BlueKeg))||pickups[1].w)return 41;
    vertices[2].y=vertices[3].y=.14f;
    draw();
    if(!(v.draws.back().surface&D::MidHealth)||pickups[1].x!=0||pickups[1].w!=144||
       pickups[0].x!=32.f||pickups[2].w)return 42;
    backend.BeginFrame(1920,1200);
    if(v.world.pickupLights())return 43;
    puts("Health liquid, gloss, pickup light positions, duplicate suppression and removal passed");

    // The projected light block is shared with green weapons. Canvas
    // previews and other team colours must not affect the depth scene.
    using E=utvk::Emission;
    mat={};
    s.model=Mat4::Identity();
    s.model.m[14]=160;
    mat.stages[0].isValid=true;
    mat.stages[0].texCacheId=500;
    v.memory.texture[500]={};
    TagEmission(backend,500,E::Plasma);
    s.proj=Mat4::Identity();
    draw();
    if(v.draws.back().surface||health.active())return 44;
    s.proj=perspective;s.proj.m[5]=1.6f;s.proj.m[14]=-1;
    mat.stages[0].texCacheId=501;
    draw();
    if(v.draws.back().surface||health.active())return 45;
    mat.stages[0].texCacheId=500;
    mat.stages[1]=mat.stages[0];
    mat.stages[1].texMatrix.m[8]=.375f;
    backend.SetViewport(120,50,640,480);
    draw();
    if(health.active())return 51;
    backend.SetViewport(0,0,1920,1200);
    backend.Clear(false,0,0,0,0,true,1,false,0);
    s.proj.m[0]=1.6f;
    draw();draw();
    const auto& tube=v.draws.back();
    if(!tube.ui||!(tube.surface&D::GreenPlasma)||tube.lightmap!=500||!tube.emissive||
       v.verts[tube.first].lu!=.375f||!health.active()||health.sources[0].radius!=utvk::HealthLights::linkGun||
       health.sources[1].radius||health.projection[0]!=1.f)return 46;
    backend.BeginFrame(1920,1200);
    auto place=[&](){
        s.proj=perspective;s.proj.m[5]=1.6f;s.proj.m[14]=-1;
        s.model.m[14]=160;
        mat.stages[0].isValid=true;
        mat.stages[0].texCacheId=500;
    };
    place();
    mat.mode=MaterialMode::Projector;
    mat.blendMode=BlendMode::Modulate;
    mat.zWrite=false;
    TagEmission(backend,500,E::Splat);
    draw();
    if(!health.active()||!v.draws.back().staticProjector||!(v.draws.back().surface&D::GreenDecal)||
       !(v.draws.back().layers&D::ModulateDecal))return 47;
    mat.blendMode=BlendMode::Additive;
    mat.stages[0].coordSource=12;
    mat.stages[2].isValid=true;
    mat.stages[2].texCacheId=521;
    vertices[0].uv[0][0]=.25f;
    vertices[0].uv[0][1]=.75f;
    draw();
    const auto& maskedRoad=v.draws.back();
    if(maskedRoad.layers!=(D::Projector|D::AdditiveDecal|D::ProjectorMask)||
       maskedRoad.staticProjector||maskedRoad.opacity!=521||
       v.layerVerts.at(maskedRoad.firstLayer).a[0]!=.25f||
       v.layerVerts.at(maskedRoad.firstLayer).a[1]!=.75f)return 249;
    mat.stages[2]={};
    draw();
    if(v.draws.back().layers!=(D::Projector|D::AdditiveDecal)||v.draws.back().opacity)return 250;
    vertices[0].uv[0][0]=vertices[0].uv[0][1]=0;
    backend.BeginFrame(1920,1200);
    place();
    TagEmission(backend,500,E::Lamp);
    draw();
    if(health.active()||!(v.draws.back().surface&D::WarmLamp)||!v.draws.back().emissive||v.draws.back().relight)return 48;
    TagEmission(backend,500,E::Beam);
    vertices[0].x=-100;vertices[1].x=-45;vertices[2].x=0;vertices[3].x=100;
    draw();draw();
    if(!(v.draws.back().surface&D::GreenParticle)||health.sources[0].radius!=utvk::HealthLights::beam||
       health.sources[1].radius!=utvk::HealthLights::beam||health.sources[2].radius||
       fabsf(health.sources[1].x-health.sources[0].x)!=1.25f)return 49;
    // The effect's origin alone cannot cull a crossing beam. A second
    // projection from DrawActor must not change its endpoints or count.
    if(ExecVulkan(backend,L"VULKANMENU LIGHTFX 5 -900,0,160")!="DRAW")return 237;
    s.proj.m[0]=1.25f;
    draw();
    s.proj.m[0]=1.f;
    if(ExecVulkan(backend,L"VULKANMENU ENDPOSE")!="OK"||health.sources[2].radius||
       fabsf(health.sources[1].x-health.sources[0].x)!=1.25f)return 238;
    addLight(v.world.health,s.proj.m,0,0,80,144);
    if(health.sources[2].radius!=144||health.sources[1].radius!=utvk::HealthLights::beam)return 50;
    linkBeam(v.world.health,s.proj.m,{-60,0,60},{130,0,60},utvk::HealthLights::beamBlue);
    addLight(v.world.health,s.proj.m,0,0,50,180);
    if(health.sources[1].radius!=utvk::HealthLights::beamBlue||health.sources[3].radius!=utvk::HealthLights::beam||
       health.sources[4].radius!=180||health.sources[5].radius!=144)return 153;
    backend.BeginFrame(1920,1200);
    place();
    s.view.m[12]=-24;
    mat.stages[0].texCacheId=501;
    draw(); // Opaque camera, followed by a camera-space LinkBeamEffect.
    s.view=Mat4::Identity();
    mat.stages[0].texCacheId=500;
    draw();
    if(v.history.index()==0||health.sources[0].radius!=utvk::HealthLights::beam)return 150;
    backend.BeginFrame(1920,1200);
    place();
    mat.mode=MaterialMode::Shader;
    mat.blendMode=BlendMode::AlphaBlend;
    mat.legacySlotMask=7;
    mat.stages[1]=mat.stages[0];
    mat.stages[1].texCacheId=501;
    mat.stages[1].coordSource=11;
    mat.stages[2]=mat.stages[1];
    TagEmission(backend,500,E::Damage);
    draw();draw();
    if(!v.draws.back().emissive||v.draws.back().layers!=D::DoubleDamage||
       v.draws.back().opacity!=501||v.draws.back().blend!=unsigned(BlendMode::Premultiplied)||
       pickups[0].w!=utvk::HealthLights::damage||pickups[1].w)return 151;
    backend.BeginFrame(1920,1200);
    place();
    TagEmission(backend,500,E::Shield);
    draw();
    if(!health.active()||(v.draws.back().surface&D::GreenParticle))return 52;
    puts("Green tube UVs, decals, beam positions, shared light budget, lamps and UI isolation passed");

    // The +100's unique shell supplies its centre. The shared core alone
    // was rejected above. Repeated passes must not add another blue light.
    backend.BeginFrame(1920,1200);
    place();
    s.model.m[12]=-40;
    TagEmission(backend,500,E::Keg);
    draw();draw();
    if(!(v.draws.back().surface&D::BlueKeg)||health.active()||pickups[0].w!=208||
       pickups[0].x!=-40||pickups[0].z!=160||pickups[1].w)return 53;
    backend.BeginFrame(1920,1200);
    if(v.world.pickupLights())return 54;
    place();
    backend.SetViewport(80,60,640,480);
    draw();
    if((v.draws.back().surface&D::BlueKeg)||health.active())return 55;
    backend.SetViewport(0,0,1920,1200);
    mat.stages[0].texCacheId=501;
    draw();
    if((v.draws.back().surface&D::BlueKeg)||health.active())return 56;
    puts("Keg light, duplicate suppression, pickup removal and preview isolation passed");

    backend.BeginFrame(1920,1200);
    place();
    v.traceWorld=v.needCamera=true;
    for(auto& pt:vertices)pt=GeoVertex{};
    mat.stages[0].texCacheId=501;
    s.view.m[12]=-30;
    draw(); // Opaque world pass establishes the camera.
    s.view=Mat4::Identity();
    mat.blendMode=BlendMode::Additive;
    mat.zWrite=false;
    mat.stages[0].texCacheId=500;
    TagEmission(backend,500,E::Arc);
    draw();draw();
    const auto& arcs=v.world.frameLights;
    if(!(v.draws.back().surface&D::ElectricArc)||arcs.size()!=1||!health.active()||
       health.sources[1].radius||fabsf(arcs[0].strength-.725f)>.0001f||arcs[0].color[2]<=arcs[0].color[0]||
       arcs[0].position[0]!=30||arcs[0].position[2]!=160)return 57;
    backend.BeginFrame(1920,1200);
    if(!arcs.empty()||health.active())return 58;
    place();
    mat.blendMode=BlendMode::AlphaBlend;
    mat.zWrite=false;
    for(auto& pt:vertices)pt.color=0x00ffffff;
    draw();
    if(health.active()||!arcs.empty())return 59;
    for(auto& pt:vertices)pt.color=0xffffffff;
    backend.SetViewport(80,60,640,480);
    draw();
    if(v.draws.back().surface&D::ElectricArc||health.active())return 60;
    puts("Beam cluster lighting, camera-space recovery, fade, preview and removal passed");

    // TranslocatorCENTER's rotating bolt is off centre. The light stays
    // at the live actor pivot and is not submitted twice by the menu.
    for(float side:{-1.f,1.f}){
        backend.BeginFrame(1920,1200);
        place();
        v.traceWorld=v.needCamera=true;
        mat.stages[0].texCacheId=501;
        draw();
        s.model.m[12]=12;
        s.model.m[0]=s.model.m[5]=.2f*side;
        s.model.m[10]=.2f;
        for(auto& pt:vertices)pt.x=-70;
        mat.stages[0].texCacheId=500;
        mat.blendMode=BlendMode::Translucent;
        mat.zWrite=false;
        SetWeaponFinish(backend,W::TransCore);
        draw();
        if(arcs.size()!=1||arcs[0].position[0]!=12||arcs[0].position[2]!=160||
           arcs[0].cone[3]!=-4||arcs[0].radius!=420||health.sources[0].radius!=421||
           fabsf(arcs[0].strength-.145f)>.0001f||
           fabsf(health.sources[0].x*health.sources[0].w-12)>.001f)return 280;
        if(ExecVulkan(backend,L"VULKANMENU LIGHTS 421 12,0,160")!="OK"||
           arcs.size()!=1||health.sources[1].radius||pickups[0].w!=99)return 281;
        for(auto& pt:vertices)pt.x=0;
    }
    backend.BeginFrame(1920,1200);
    place();
    v.traceWorld=v.needCamera=true;
    mat.stages[0].texCacheId=501;
    draw();
    if(ExecVulkan(backend,L"VULKANMENU LIGHTS 421 700,0,500")!="OK"||
       arcs.size()!=1||arcs[0].position[0]!=700||health.sources[0].radius!=421)return 282;
    backend.BeginFrame(1920,1200);
    if(!arcs.empty()||v.world.pickupLights())return 283;
    place();
    v.traceWorld=v.needCamera=true;
    mat.stages[0].texCacheId=501;
    draw();
    if(ExecVulkan(backend,L"VULKANMENU PULSE 1 0,0,10 0,0,530 1")!="OK"||
       arcs.size()!=5||arcs.back().position[2]!=530)return 321;
    if(ExecVulkan(backend,L"VULKANMENU PULSE 5 0,0,30 0,0,0 0.5")!="OK"||
       arcs.size()!=6||arcs.back().strength<3||arcs.back().radius<2000)return 322;
    if(ExecVulkan(backend,L"VULKANMENU PULSE 1 nan,0,10 0,0,530 1")!="OFF"||
       arcs.size()!=6)return 323;
    backend.BeginFrame(1920,1200);
    if(!arcs.empty())return 324;
    puts("Translocator core, stable pivot, offscreen glow, menu deduplication and removal passed");

    // HotSpot is shared. Only XEffects.Spiral's gold UParticleMaterial
    // sprites should produce lights, one per visible particle.
    backend.BeginFrame(1920,1200);
    place();
    TagEmission(backend,500,E::Spiral);
    mat.blendMode=BlendMode::Additive;
    mat.zWrite=false;
    mat.useVertexColor=true;
    for(auto& pt:vertices)pt.color=0xff00aaff;
    draw(); // Ordinary textured quad, no particle material.
    if(v.world.pickupLights())return 68;
    mat.softParticle=true;
    for(auto& pt:vertices)pt.color=0xffff4080;
    draw(); // FX_NewIonPlasmaBeam.
    if(v.world.pickupLights())return 69;
    GeoVertex sprites[12]{};
    for(unsigned i=0;i<12;++i){
        sprites[i].x=(i<6?-8.f:8.f)+(indices[i%6]==1||indices[i%6]==2?4.f:-4.f);
        sprites[i].y=indices[i%6]>=2?4.f:-4.f;
        sprites[i].color=i<6?0xffffffff:0xff00d9ff;
    }
    auto spiral=[&](){writeTriangles(backend,sprites,12,true,false);};
    backend.SetViewport(80,60,640,480);
    spiral();
    if(v.world.pickupLights())return 70;
    backend.SetViewport(0,0,1920,1200);
    spiral();spiral();
    const auto& flies=v.world.fireflies;
    if(health.active()||!v.world.pickupLights()||flies.bounds[0].x!=0||flies.bounds[0].z!=160||
       flies.bounds[1].w||flies.sources[0][0].x!=-8||flies.sources[0][1].x!=8||
       flies.sources[0][2].w||flies.tiles[8*16+8]!=1u||
       v.verts.back().color!=0xff00d9ff||v.draws.back().emissive)return 71;
    // DrawActor resubmits the same orbit and a second one behind the
    // camera. Only the former belongs in the primary view's tile list.
    v.traceWorld=v.needCamera=v.reflections=v.reflectiveDraw=true;
    if(ExecVulkan(backend,L"VULKANMENU POSE")!="POSE")return 165;
    spiral();
    s.model.m[14]=-200;
    spiral();
    if(ExecVulkan(backend,L"VULKANMENU ENDPOSE")!="OK"||flies.bounds[1].z!=-200||
       flies.bounds[2].w||flies.tiles[8*16+8]!=1u)return 166;
    // Indexed quads, reversed order, 15 different centres and fades.
    s.model.m[14]=600;
    GeoVertex swarm[60]{};
    uint32_t order[90]{};
    for(unsigned k=0;k<15;++k){
        for(unsigned j=0;j<4;++j){
            auto& a=swarm[k*4+j];
            a.x=float(k*2)+(j==1||j==2?4.f:-4.f);
            a.y=j>=2?4.f:-4.f;
            a.color=0xff000000u|((48u+4*k)<<8)|(72u+6*k);
        }
        for(unsigned j=0;j<6;++j)order[k*6+j]=(14-k)*4+indices[j];
    }
    writeTriangles(backend,swarm,60,true,false,order,90);
    if(flies.bounds[2].z!=600||flies.tiles[8*16+8]!=5u||flies.tiles[0]&4u)return 167;
    for(unsigned k=0;k<15;++k){
        const auto& a=flies.sources[2][k];
        if(a.x!=float((14-k)*2)||a.y!=0||a.z!=600||
           fabsf(a.w-float(72+6*(14-k))/(255*15))>1.e-6f)return 168;
    }
    // Coincident centres, dim sprites, a batch crossing 15 quads and
    // the upper word of the per-tile mask. Retain distant orbits too.
    for(unsigned i=0;i<12;++i){
        sprites[i].color=0xff000102;
        sprites[i].x+=i<6?-1.f:1.f;
    }
    s.model.m[14]=160;
    spiral();
    if(flies.sources[3][0].x!=-9.f||flies.sources[3][1].x!=9.f||!flies.sources[3][1].w)return 211;
    s.model.m[14]=8000;
    uint32_t batched[96]{};
    std::copy_n(order,90,batched);
    std::copy_n(indices,6,batched+90);
    writeTriangles(backend,swarm,60,true,false,batched,96);
    if(flies.sources[4][14].z!=8000||flies.sources[5][0].z!=8000||flies.sources[5][1].w)return 212;
    for(unsigned k=6;k<64;++k){
        s.model.m[14]=float(600+k);
        spiral();
    }
    if(flies.bounds[63].z!=663||flies.tiles[256+8*16+8]!=0xffffffffu)return 213;
    backend.BeginFrame(1920,1200);
    if(v.world.pickupLights()||flies.tiles[8*16+8])return 72;
    // BioAmmoPickup and the held Bio-Rifle share BRPickupC. The goo
    // projectile and other green weapons retain their original intensity.
    place();
    TagEmission(backend,500,E::BioTank);
    draw();
    if(v.draws.back().surface||v.draws.back().emissive||health.active())return 73;
    v.world.health={};
    backend.Clear(false,0,0,0,0,true,1,false,0);
    s.proj.m[0]=1.6f;
    // Reproduce the local extent of the stock 10-triangle piston
    // throughout the raise, idle, charge and recoil animations.
    auto goo=[&](float length,float width){
        GeoVertex tank[30]{};
        for(unsigned j=0;j<30;++j){
            tank[j].x=64.f-(j%2?length:0.f);
            tank[j].y=13.656f+(j%3?width:0.f);
        }
        writeTriangles(backend,tank,30,true,false);
    };
    goo(11.05f,13.784f); // bring-up
    goo(4.964f,13.173f); // idle
    if(!v.draws.back().ui||v.draws.back().surface||v.draws.back().emissive||health.active())return 185;
    goo(15.506f,13.173f);
    if(!v.draws.back().ui||v.draws.back().surface!=(D::BioTank|D::GreenLiquid)||
       !v.draws.back().emissive||health.active()||v.world.pickupLights())return 74;
    v.world.health={};
    goo(5.88f,13.174f);
    if(v.draws.back().surface||v.draws.back().emissive||health.active())return 186;
    puts("Held rocket and lightning reflections, two backlit screens and Bio-Rifle charge passed");
    backend.BeginFrame(1920,1200);
    place();
    vertices[0].z=vertices[1].z=6.7f;
    vertices[2].z=vertices[3].z=19.7f;
    draw();
    if(v.draws.back().surface!=(D::BioTank|D::GreenLiquid|D::BioAmmo)||
       health.active()||pickups[0].w!=150||fabsf(pickups[0].z-173.2f)>.001f)return 152;
    if(ExecVulkan(backend,L"VULKANMENU BIOPOS 0,0,173.2")!="OK"||pickups[1].w)return 214;
    for(auto& pt:vertices)pt.z=0;
    backend.BeginFrame(1920,1200);
    place();
    TagEmission(backend,500,E::None);
    draw();
    // The centre is outside the viewport. Only the near edge of the
    // pool still reaches the scene, without a mesh draw or RT poses.
    ExecVulkan(backend,L"VULKANMENU BIOPOS 600,0,500");
    ExecVulkan(backend,L"VULKANMENU BIOPOS -750,0,500");
    if(!v.world.pickupLights()||pickups[0].x!=600||pickups[1].w||
       !flies.pickupTiles[8*16+15]||flies.pickupTiles[8*16+8]||health.active())return 215;
    // The light volume reaches the right or left plane even when the
    // mesh and centre are culled. The second record duplicates BIOPOS.
    if(ExecVulkan(backend,L"VULKANMENU LIGHTS 190 -680,0,500 150 600,0,500 100 605,0,500 76 10,0,-12")!="OK"||
       pickups[1].w!=190||pickups[2].w!=100||pickups[3].z!=-12||pickups[4].w||
       !(flies.pickupTiles[8*16]&2u)||!(flies.pickupTiles[8*16+15]&4u))return 230;
    if(ExecVulkan(backend,L"VULKANMENU LIGHTS 144 15,0,-150 196 0,0,750 120 0,0,550 160 0,0,500")!="OK"||
       pickups[4].w!=196||pickups[5].w!=100||pickups[6].w!=160||pickups[7].w||
       health.active())return 231;
    // Even a dense pickup field must leave projectile and beam slots
    // untouched. Exercise the top bit in the fourth tile mask.
    for(unsigned i=7;i<128;++i)
        addPickupLight(v,s.proj.m,{0,0,800.f+32.f*i},144);
    if(pickups[127].w!=144||flies.pickupTiles[768+8*16+8]!=0xffffffffu||health.active())return 232;
    addPickupLight(v,s.proj.m,{580,0,500},144);
    if(pickups[127].x!=580||flies.pickupTiles[768+8*16+8]!=0x7fffffffu||
       !(flies.pickupTiles[768+8*16+15]&(1u<<31)))return 239;
    if(ExecVulkan(backend,L"VULKANMENU POSE")!="OFF"||
       ExecVulkan(backend,L"VULKANMENU LIGHTFX 1 -1500,0,500")!="OFF"||v.collecting||
       ExecVulkan(backend,L"VULKANMENU LIGHTFX 4 805,0,500")!="OFF"||
       ExecVulkan(backend,L"VULKANMENU LIGHTFX 1 540,0,500")!="DRAW"||!v.lightPose)return 233;
    const auto visibleDraws=v.draws.size();
    s.model.m[12]=540;s.model.m[14]=500;
    mat.softParticle=true;mat.zWrite=false;mat.blendMode=BlendMode::Additive;
    TagEmission(backend,500,E::Spiral);
    spiral();
    if(flies.bounds[0].x!=540||v.draws.size()!=visibleDraws||!v.world.effects.empty()||
       ExecVulkan(backend,L"VULKANMENU LIGHTFX 1 540,0,500")!="OFF"||
       ExecVulkan(backend,L"VULKANMENU ENDPOSE")!="OK"||v.collecting||v.lightPose)return 234;
    backend.BeginFrame(1920,1200);
    if(v.world.pickupLights()||flies.pickupTiles[8*16+15]||flies.pickupTiles[768+8*16+8])return 216;
    puts("Off-screen pickups, 128 lights, reflection-free particle capture and instant removal passed");
    place();
    TagEmission(backend,500,E::Liquid);
    draw();
    if(v.draws.back().surface!=D::GreenLiquid||health.sources[0].radius!=-150.f)return 75;
    puts("Independent Spiral lights, indexed fades, off-camera pose, preview isolation and Bio-Rifle tank separation passed");

    backend.BeginFrame(1920,1200);
    SetPaydorDoor(backend,true);
    draw(); // Canvas must never consume the pending draw.
    if(!v.doorPending||v.draws.size()!=1)return 61;
    place();
    mat.stages[0].texCacheId=501;
    // At (145,-1636,192), looking west. Right is -Y, up is +Z.
    const float west[16]={0,0,-1,0, -1,0,0,0, 0,1,0,0, -1636,-192,145,1};
    memcpy(s.view.m,west,sizeof(west));
    draw();draw();
    if(v.doorPending||v.draws.size()!=4||!v.draws[2].mesh||!v.draws[2].zWrite||
       v.draws[2].ui||!v.draws[2].zTest||!v.draws[2].relight)return 62;
    std::vector<utvk::RayVertex> rays;
    appendPaydorDoor(rays,3);
    if(!rays.empty())return 63;
    appendPaydorDoor(rays,6000);
    if(rays.empty()||rays.size()!=v.draws[2].indexCount)return 64;
    for(auto& p:rays)if(p.x< -97.6f||p.x> -92.72f||p.y< -1681.16f||p.y> -1590.88f||
                         p.z<140.30f||p.z>283.04f)return 65;
    backend.BeginFrame(1920,1200);
    place();
    memcpy(s.view.m,west,sizeof(west));
    draw();
    if(v.draws.size()!=1)return 66; // Same viewpoint after level change.
    backend.BeginFrame(1920,1200);
    SetPaydorDoor(backend,true);
    place();
    draw();
    if(v.draws.size()!=1)return 67; // Outside the frustum.
    puts("Door bounds, static rays, raster-only mode, Canvas and level isolation passed");
}
