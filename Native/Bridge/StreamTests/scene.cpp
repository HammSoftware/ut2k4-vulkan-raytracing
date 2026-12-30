// SPDX-License-Identifier: MPL-2.0
// Headless RT timing fixture. No UE2 process, swapchain, animation or HUD.
#include "../../../external/UrGLDrv/include/ue2_abi_3374_win64.h"
#include "../../Renderer.h"
#include "../LevelBsp.inl"
#include "../LevelMeshes.inl"
#include "../LevelTerrain.inl"
#include <chrono>
#include <cstdio>
using namespace utvk;

int wmain(int argc,wchar_t** argv) try {
    if(argc!=2)return 2;
    level::LevelPackage map(argv[1]);
    level::MaterialColors palette(map);
    RayScene scene;
    level::appendBsp(map,scene.level,6000000,palette,&scene.surfaces);
    level::appendStaticMeshes(map,scene.level,6000000,palette);
    level::appendTerrain(map,scene.level,6000000,palette);
    if(scene.level.empty()||scene.surfaces.lights.empty())return 3;
    scene.revision=1;
    // Same view as Paydor.SkyTick. Draw the static surfaces with a common
    // diffuse material so this measures RT independently of UE2 batching.
    constexpr Extent size{1280,800};
    constexpr float x=5200,y=-2377,z=70;
    const float h=std::sqrt(x*x+y*y),len=std::sqrt(h*h+z*z);
    auto& view=scene.view.column;
    scene.view={{-y/h,-x/h*z/len,x/len,0, x/h,-y/h*z/len,y/len,0, 0,h/len,z/len,0, 0,0,0,1}};
    for(int i=0;i<3;++i)view[i+12]=3400*view[i]-2787*view[i+4]-110*view[i+8];
    auto& m=scene.worldToClip.column;
    for(int i=0;i<16;i+=4){
        m[i]=view[i];m[i+1]=-1.6f*view[i+1];m[i+3]=view[i+2];m[i+2]=m[i+3]-view[i+3];
    }
    std::vector<Vertex> raster;
    for(size_t i=0;i<scene.level.size();i+=3){
        unsigned outside=31;
        for(unsigned j=0;j<3;++j){
            const auto& p=scene.level[i+j];
            auto axis=[&](int k){return p.x*m[k]+p.y*m[k+4]+p.z*m[k+8]+m[k+12];};
            const float X=axis(0),Y=axis(1),W=axis(3);
            outside&=(X<-W?1:0)|(X>W?2:0)|(Y<-W?4:0)|(Y>W?8:0)|(W<1?16:0);
        }
        if(outside)continue;
        for(unsigned j=0;j<3;++j){
            const auto& p=scene.level[i+j];
            raster.push_back({p.x,p.y,p.z,0,0,0xff808080});
        }
    }
    printf("%zu static triangles, %zu rasterized, %zu lights\n",
           scene.level.size()/3,raster.size()/3,scene.surfaces.lights.size());
    Options opts{};
    opts.rtao=opts.rtgi=true;
    Renderer renderer(size,opts);
    uint32_t paint=0xff909090;
    renderer.atlas({1,1},&paint);
    Draw d{scene.worldToClip,scene.worldToClip,0,uint32_t(raster.size())};
    d.relight=d.opaqueCoverage=true;
    std::vector<double> times;
    using Clock=std::chrono::steady_clock;
    for(int i=-8;i<32;++i){
        auto start=Clock::now();
        renderer.frame(raster.data(),d.count,&d,1,false,nullptr,0,&scene);
        if(i>=0)times.push_back(std::chrono::duration<double,std::milli>(Clock::now()-start).count());
    }
    if(renderer.stats().queryFrames!=40)return 4;
    std::sort(times.begin(),times.end());
    printf("1280x800 RTGI+RTAO, 32 frames, median %.3f ms, p95 %.3f ms\n",
           .5*(times[15]+times[16]),times[30]);
    return 0;
} catch(const std::exception& e) {
    fprintf(stderr,"%s\n",e.what());
    return 1;
}
