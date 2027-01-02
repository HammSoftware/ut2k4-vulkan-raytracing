// SPDX-License-Identifier: MPL-2.0
// Standalone CPU checks. No engine, NGX, Vulkan device or desktop required.
#include "../Native/Renderer.h"
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include "../Lighting/finishes.inl"

namespace utvk::rt {
#include "receivers.inl"
#include "poses.inl"

void masks(){
    // Clip XY = world XY. W = Z. A positive view-space Z is in front.
    Transform clip{};
    clip.column[0]=clip.column[5]=clip.column[11]=1;
    ReceiverTiles tiles{};
    RayMirror pane{{0,0,-1},10,{-2,-2,10},{2,2,10}};
    tiles.panel(4,clip,pane);
    for(int y=0;y<18;++y)for(int x=0;x<32;++x){
        const auto mask=tiles.mirrors[x+y*32];
        if(x>=13&&x<=18&&y>=7&&y<=10)assert(mask==16);
        if(x<10||x>21||y<5||y>12)assert(!mask);
    }
    pane.lo[2]=-1;
    tiles.panel(0,clip,pane);
    for(auto cell:tiles.mirrors)assert(cell&1);
    pane.hi[2]=-.1f;
    tiles.panel(2,clip,pane);
    for(auto cell:tiles.mirrors)assert(!(cell&4));
    pane.lo[0]=900;
    pane.hi[0]=902;
    pane.lo[2]=pane.hi[2]=1;
    tiles.panel(5,clip,pane);
    for(auto cell:tiles.mirrors)assert(!(cell&32));
    std::vector<RayLight> lights={{{0,0,500},85,{1,1,1},.9f}};
    assert(!tiles.shafts(clip,lights));
    lights.push_back({{0,0,500},85,{1,1,1},.9f,{0,0,-1,2.85f}});
    assert(tiles.shafts(clip,lights)&&tiles.lights[0]==1);
    assert(tiles.beams[16+9*32]==1&&!tiles.beams[0]);
}
void poseMotion(){
    RayScene scene;
    scene.transient={{0,0,0},{1,0,0},{0,1,0}};
    scene.liveUV={{0,0,5,45},{1,0,5,45},{0,1,5,45}};
    scene.poses={{77,123,0,3}};
    ReflectionPoses poses;
    auto uv=scene.liveUV;
    auto write=[&](){uv=scene.liveUV;return poses.write(scene,reinterpret_cast<char*>(uv.data()));};
    assert(!write());
    scene.transient[0].x+=2;
    scene.transient[1].y-=3;
    scene.transient[2].z-=1;
    assert(write());
    assert(uv[0].offset==5&&uv[0].shape==45&&uv[1].u==1&&uv[2].v==1);
    assert((uv[1].offset&1023u)==1008&&uv[1].shape==(24u<<10));
    assert(uv[2].offset==(8u<<20)&&uv[2].shape==0x4d565254u);
    scene.poses.front().actor++;
    assert(!write());
    scene.liveUV[2].u=1;
    assert(!write());
    scene.transient[1].x+=300;
    assert(!write());
    scene.poses.push_back(scene.poses[0]);
    assert(!write()); // a previous part cannot claim two current ones
    scene.poses.pop_back();
    assert(!write()); // two previous parts cannot claim the same part
    assert(write());
    poses.clear();
    assert(!write());
    scene.poses.front().first=0xffffffff;
    assert(!write());
}
}
int main(){
    using namespace utvk;
    rt::masks();
    rt::poseMotion();
    assert(architecturalFinish(L"Eichenlaminat")==Finish::Wood);
    assert(architecturalFinish(L"Basaltfeinstein")==Finish::Tile);
    assert(architecturalFinish(L"Schrankglas")==Finish::Glass);
    assert(architecturalFinish(L"Buerstaluminium")==Finish::Metal);
    assert(architecturalFinish(L"Metal_Decal")==Finish::None);
    assert(architecturalFinish(L"Fadenlauf")==Finish::None);
    std::puts("Primary mirror bounds, shaft tiles, pose matches, cuts and finishes passed.");
}
