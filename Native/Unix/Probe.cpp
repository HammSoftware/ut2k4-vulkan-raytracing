// SPDX-License-Identifier: MPL-2.0
// Standalone pixel, presentation and resize tests. No game or engine loaded.
#include "../Renderer.h"
#include <cstdio>
#include <exception>
#include <cstdlib>
#include <cstring>

struct SDL_Window;
extern "C" {
bool SDL_Init(uint32_t);
bool SDL_Vulkan_LoadLibrary(const char*);
SDL_Window* SDL_CreateWindow(const char*,int,int,uint64_t);
bool SDL_SetWindowSize(SDL_Window*,int,int);
bool SDL_SyncWindow(SDL_Window*);
void SDL_DestroyWindow(SDL_Window*);
void SDL_Quit();
const char* SDL_GetError();
}
namespace utvk { const char* gameLanguage(){return "det";} }

static int test(SDL_Window* window){
    using namespace utvk;
    Options settings;
    Renderer r({640,360},settings,window);
    constexpr uint32_t white=0xffffffff,red=0xff0000ff,green=0xff00ff00;
    r.atlas({1,1},&white);
    Transform identity{{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1}};
    // The textured quad writes both depth and stencil. A white quad
    // behind it must fail depth, and a nearer one must fail stencil.
    Draw draws[]={{identity,identity,0,6},{identity,identity,6,6},{identity,identity,12,6}};
    draws[0].texture=4;
    draws[0].passOp=2; // Replace
    draws[0].stencilRef=1;
    draws[2].compare=2; // Equal to the initial stencil value of zero
    Vertex v[18]{};
    unsigned n=0;
    for(int i:{0,1,2,2,1,3}){
        float x=i&1?1.f:-1.f;
        float y=i&2?1.f:-1.f;
        v[n]={x,y,.5f,(x+1)*.5f,(y+1)*.5f,white};
        v[n+6]=v[n+12]=v[n];
        v[n+6].z=.75f;
        v[n+12].z=.25f;
        ++n;
    }
    std::vector<uint32_t> pixels(640*360);
    for(unsigned frame=0;frame<6;++frame){
        if(window&&frame==3){
            if(!SDL_SetWindowSize(window,800,450)||!SDL_SyncWindow(window))return 4;
        }
        auto color=frame%2?red:green;
        r.texture(4,{8,8},std::vector<uint32_t>(64+16+4+1,color),false,false);
        r.frame(v,18,draws,3);
        r.readback(pixels.data(),uint32_t(pixels.size()));
        auto pixel=pixels[640*180+320];
        std::printf("frame %u pixel %08x expected %08x\n",frame,pixel,color);
        if(pixel!=color)return 5;
    }
    const auto stats=r.stats();
    std::printf("native %u frames, %u presents, %u swapchains, %s\n",
        stats.frames,stats.presents,stats.swapchainBuilds,r.control(u"VULKANMENU LOOK").c_str());
    if(window&&(!stats.presents||stats.swapchainBuilds<2))return 6;
    return stats.frames==6&&stats.generated==0&&stats.dlssFrames==0?0:7;
}
int main(int argc,char** argv){
    SDL_Window* window=nullptr;
    if(!std::getenv("UTVK_PROBE_HOME")){std::fputs("Set UTVK_PROBE_HOME to a scratch directory.\n",stderr);return 8;}
    setenv("HOME",std::getenv("UTVK_PROBE_HOME"),1);
    if(argc>1){
#ifdef __APPLE__
        constexpr unsigned graphics=0x20000000u; // SDL_WINDOW_METAL
#else
        constexpr unsigned graphics=0x10000000u; // SDL_WINDOW_VULKAN
#endif
        if(!SDL_Init(0x20)||
#ifndef __APPLE__
           !SDL_Vulkan_LoadLibrary(nullptr)||
#endif
           !(window=SDL_CreateWindow("Vulkan test",640,360,graphics|0x20u|
                (!std::strcmp(argv[1],"hidden")?8u:0u)))){
            std::fprintf(stderr,"SDL3: %s\n",SDL_GetError());return 2;
        }
    }
    int result=1;
    try{result=test(window);}
    catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());}
    if(window){SDL_DestroyWindow(window);SDL_Quit();}
    return result;
}
