// SPDX-License-Identifier: MPL-2.0
// Standalone CPU checks and timing of the bridge's grouping step.
#include "../../Renderer.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace urgl {
#include "../Batch.inl"
}
using utvk::Draw;
using urgl::canJoin;
using urgl::groupDraws;

static void check(bool valid,const char* message){
    if(!valid)throw std::runtime_error(message);
}

static void boundaries(){
    Draw a{};
    a.count=3;
    Draw b=a;
    b.first=3;
    check(canJoin(a,b),"consecutive lists");
    utvk::Vertex vertices[3]{};
    uint32_t triangle[]={0,1,2};
    b.mesh=std::make_shared<const utvk::RasterMesh>(vertices,3,triangle,3);
    check(!canJoin(a,b),"retained range joined to streamed vertices");
    a.mesh.swap(b.mesh);
    check(!canJoin(a,b),"streamed vertices joined to retained range");
    a.mesh.reset();
    auto split=[&](auto field){
        Draw changed=b;
        changed.*field=!(changed.*field);
        check(!canJoin(a,changed),"different draw states joined");
    };
    for(auto field:{&Draw::texture,&Draw::lightmap,&Draw::target,&Draw::opacity,&Draw::specular})split(field);
    for(auto field:{&Draw::x,&Draw::y,&Draw::w,&Draw::h})split(field);
    for(auto field:{&Draw::blend,&Draw::cull,&Draw::layers,&Draw::surface,&Draw::compare,&Draw::failOp,&Draw::zFailOp,
                    &Draw::passOp,&Draw::stencilRef,&Draw::stencilMask,&Draw::stencilWrite})split(field);
    for(auto field:{&Draw::zWrite,&Draw::zTest,&Draw::ui,&Draw::environment,&Draw::relight,&Draw::emissive,
                    &Draw::bakedShadow,&Draw::opaqueCoverage,&Draw::staticProjector})split(field);
    split(&Draw::depthBias);
    b.fog.rgb=123;
    check(!canJoin(a,b),"different fog");
    b.fog={};
    b.current.column[12]=1;
    check(!canJoin(a,b),"different transforms");
    b.current={};
    b.previous.column[12]=1;
    check(!canJoin(a,b),"different motion");
    b.previous={};
    b.first=6;
    check(!canJoin(a,b),"vertex gap");
    b.first=3;
    b.indexCount=3;
    check(!canJoin(a,b),"indexed and linear lists");
    b.indexCount=0;
    a.layers=b.layers=Draw::Projector|Draw::ModulateDecal;
    a.staticProjector=b.staticProjector=true;
    a.zWrite=b.zWrite=false;
    a.blend=b.blend=1;
    // A clear changes eligibility for display-resolution impact rendering.
    for(auto flag:{&Draw::clearDepth,&Draw::clearStencil,&Draw::clearColor}){
        a.*flag=true;
        check(!canJoin(a,b),"impact after a clear moved into the world pass");
        a.*flag=false;
        b.*flag=true;
        check(!canJoin(a,b),"clear lost");
        b.*flag=false;
    }
}

static void rigidRuns(){
    utvk::Vertex verts[3]{};
    uint32_t ix[3]={0,1,2};
    Draw a{};
    a.opaqueCoverage=true;a.texture=11;a.count=a.indexCount=3;
    a.mesh=std::make_shared<const utvk::RasterMesh>(verts,3,ix,3);
    auto b=a;
    b.current.column[12]=12;b.previous.column[12]=6;
    check(a.joinsRigid(b),"translated retained mesh with its own motion");
    for(auto field:{&Draw::clearDepth,&Draw::clearColor,&Draw::clearStencil,&Draw::ui,&Draw::staticProjector,
                    &Draw::coverInstance,&Draw::zWrite,&Draw::zTest,&Draw::environment,&Draw::opaqueCoverage}){
        Draw x=b;x.*field=!(x.*field);
        check(!a.joinsRigid(x)&&!x.joinsRigid(a),"incompatible rigid render state");
    }
    Draw changed=b;
    changed.finish=utvk::Finish::Metal;
    check(!a.joinsRigid(changed),"material finish changed");
    changed=b;changed.mesh=std::make_shared<const utvk::RasterMesh>(verts,3,ix,0);
    check(!changed.joinsRigid(changed),"visibility list not retained");
    changed=b;changed.layers=Draw::SharedMask;
    check(!changed.joinsRigid(changed),"extra material inputs");
    changed=b;changed.texture=20;
    auto c=b;c.coverInstance=true;
    const Draw mixed[]={a,b,b,changed,c,a,b,Draw{}};
    std::vector<utvk::InstanceRun> runs;
    check(utvk::planInstances(mixed,8,runs)==6&&runs.size()==8,"dense packing including single cover");
    check(runs[0].first==0&&runs[0].count==3&&runs[1].first==1&&runs[1].count==2&&
          !runs[3].count&&runs[4].first==3&&runs[4].count==1&&runs[5].first==4&&
          runs[5].count==2&&!runs[7].count,"instance ranges and split subpasses");
    check(!utvk::planInstances(mixed,1,runs)&&runs.empty(),"no stale instances in the next frame");
    puts("Rigid instancing, incompatible states and mixed density passed");
}

static void coverRuns(){
    utvk::Vertex verts[3]{};
    uint32_t ix[3]={0,1,2};
    Draw a{};
    a.coverInstance=true;a.blend=2;a.texture=11;a.count=a.indexCount=3;
    a.mesh=std::make_shared<const utvk::RasterMesh>(verts,3,ix,3);
    auto b=a;
    b.coverColor=0xff405060;b.coverAlpha=.3f;
    b.current.column[12]=12;b.previous.column[12]=6;
    check(a.joinsCover(b),"instance tint, cutoff and motion can differ");
    for(auto field:{&Draw::clearDepth,&Draw::clearColor,&Draw::clearStencil,&Draw::ui,&Draw::staticProjector}){
        Draw x=b;x.*field=true;
        check(!a.joinsCover(x)&&!x.joinsCover(a),"clear crosses instance group");
    }
    for(auto field:{&Draw::surface,&Draw::blend,&Draw::cull,&Draw::layers,&Draw::compare,
                    &Draw::stencilRef,&Draw::stencilMask,&Draw::stencilWrite}){
        Draw x=b;++(x.*field);
        check(!a.joinsCover(x),"draw state crosses instance group");
    }
    auto separate=[&](Draw x){check(!a.joinsCover(x)&&!x.joinsCover(a),"incompatible cover draws");};
    Draw x=b;x.coverInstance=false;separate(x);
    x=b;x.texture=42;separate(x);
    x=b;x.target=44;separate(x);
    x=b;x.fog.rgb=1;separate(x);
    x=b;x.h=64;separate(x);
    x=b;x.mesh=std::make_shared<const utvk::RasterMesh>(verts,3,ix,3);separate(x);
}

static void geometry(){
    std::vector<Draw> draws(5);
    for(unsigned i=0;i<draws.size();++i){
        auto& d=draws[i];
        d.first=6*i;d.count=6;d.texture=i==2?22:11;
        d.ui=true;d.blend=2;
    }
    std::vector<uint32_t> indices;
    groupDraws(draws,indices);
    check(draws.size()==3&&draws[0].count==12&&draws[1].texture==22&&draws[1].first==12&&
          draws[2].first==18&&draws[2].count==12&&indices.empty(),"Canvas ordering");

    Draw a{};
    a.layers=Draw::SharedMask;a.first=15;a.firstLayer=9;a.count=65536;
    a.firstIndex=3;a.indexCount=3;
    Draw b=a;
    b.count=4;b.indexCount=6;b.first+=a.count;b.firstLayer+=a.count;b.firstIndex+=a.indexCount;
    ++b.firstLayer;
    check(!canJoin(a,b),"layer gap");
    --b.firstLayer;
    ++b.firstIndex;
    check(!canJoin(a,b),"index gap");
    --b.firstIndex;
    Draw c=b;
    c.first+=b.count;c.firstLayer+=b.count;c.firstIndex+=b.indexCount;
    Draw clear{};
    clear.target=9;clear.clearColor=true;clear.clearRGBA=0xff112233;
    draws={a,b,c,clear};
    indices={0,1,2,65534,65535,0,0,1,2,0,2,3,3,1,2,1,0,2};
    groupDraws(draws,indices);
    check(draws.size()==2&&draws[0].count==65544&&draws[0].indexCount==15&&
          draws[0].first==15&&draws[0].firstLayer==9&&draws[0].firstIndex==3&&
          !draws[1].count&&draws[1].target==9&&draws[1].clearRGBA==clear.clearRGBA,"compaction");
    check(indices==std::vector<uint32_t>{0,1,2,65534,65535,0,65536,65537,65538,65536,65538,65539,
                                         65543,65541,65542,65541,65540,65542},"32-bit local indices");
}

static void bench(unsigned run,bool indexed){
    constexpr unsigned count=4096;
    std::vector<Draw> input(count);
    std::vector<uint32_t> source;
    for(unsigned i=0;i<count;++i){
        auto& d=input[i];
        d.texture=1+(i/run)%4;
        d.count=indexed?4:6;d.first=i*d.count;
        if(indexed){
            d.firstIndex=i*6;d.indexCount=6;
            source.insert(source.end(),{0,1,2,0,2,3});
        }
    }
    using Clock=std::chrono::steady_clock;
    std::vector<double> us;
    std::vector<Draw> draws;
    std::vector<uint32_t> indices;
    for(int i=-16;i<200;++i){
        draws=input;indices=source;
        const auto start=Clock::now();
        groupDraws(draws,indices);
        const auto elapsed=Clock::now()-start;
        check(draws.size()==count/run&&(!indexed||indices.back()==4*run-1),"benchmark output");
        if(i>=0)us.push_back(std::chrono::duration<double,std::micro>(elapsed).count());
    }
    std::sort(us.begin(),us.end());
    printf("Synthetic %s quads, texture run %u: %u -> %zu draws, CPU grouping median %.2f us, p95 %.2f us\n",
           indexed?"indexed":"linear",run,count,draws.size(),(us[99]+us[100])*.5,us[189]);
}

static void visibility(){
    utvk::Vertex v[3]={{-1.f,-1.f,0.f},{1.f,-1.f,0.f},{0.f,1.f,0.f}};
    uint32_t ix[]={0,1,2};
    Draw centre{};
    centre.mesh=std::make_shared<const utvk::RasterMesh>(v,3,ix,3);
    centre.opaqueCoverage=true;
    centre.w=1920;centre.h=1200;
    centre.count=centre.indexCount=3;
    auto& m=centre.current.column;
    m[0]=m[5]=m[10]=m[15]=1;
    for(unsigned axis:{12u,13u})for(float sign:{-1.f,1.f}){
        Draw placed=centre;
        placed.current.column[axis]=sign*2;
        check(!urgl::outsideView(placed),"touching edge survives");
        placed.current.column[axis]=sign*2.002f;
        check(!urgl::outsideView(placed),"jitter guard band");
        placed.current.column[axis]=sign*2.1f;
        check(urgl::outsideView(placed),"offscreen instance");
        std::vector<Draw> list{centre,placed,centre};
        std::vector<uint32_t> indices;
        check(groupDraws(list,indices)==1&&list.size()==2,"only remove invisible placement");
        placed.clearDepth=true;
        check(!urgl::outsideView(placed),"preserve side effects");
        placed.clearDepth=false;placed.current.column[3]=3;
        check(!urgl::outsideView(placed),"straddles eye plane");
    }
}
int main() try {
    boundaries();
    visibility();
    rigidRuns();
    coverRuns();
    geometry();
    bench(1,true);
    bench(8,true);
    bench(8,false);
}catch(const std::exception& e){
    fprintf(stderr,"Batch check failed: %s\n",e.what());
    return 1;
}
