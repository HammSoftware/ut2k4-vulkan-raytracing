// SPDX-License-Identifier: MPL-2.0
// Standalone CPU checks, no renderer, desktop or game needed.
#include "../../../external/UrGLDrv/src/gl/gl_types.h"
#include "../../Renderer.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

namespace urgl {
#include "../VertexHistory.inl"
}
using namespace urgl;
struct Scene {
    VertexHistory history;
    std::vector<utvk::Draw> draws;
    std::vector<utvk::Vertex> verts;
    Mat4 camera=Mat4::Identity(),old=Mat4::Identity();
    void begin(bool enabled=true){
        history.begin(enabled);
        draws.clear();
        verts.clear();
    }
    void add(float x,float step=0,int change=0){
        Mat4 model=Mat4::Identity();
        if(change==11)model.m[5]=model.m[10]=.000001f;
        model.m[12]=x;
        utvk::Draw d{};
        d.first=uint32_t(verts.size());
        d.count=12;
        d.texture=change==1?2:1;
        d.current.column[12]=x+camera.m[12];
        d.previous.column[12]=x+old.m[12];
        d.ui=change==6;
        d.target=change==7?1:0;
        d.layers=change==8?utvk::Draw::Projector:0;
        d.blend=change==9?1:0;
        uint32_t indices[12]{};
        for(int i=0;i<12;++i){
            utvk::Vertex v{};
            v.x=float(i);
            v.u=.25f*i;
            if(i==2){v.y=step;v.z=-step;}
            if(change==2&&i==4)v.u+=.25f;
            verts.push_back(v);
            indices[i]=i;
        }
        if(change==3)std::swap(indices[1],indices[2]);
        d.indexCount=change==10?0:12;
        history.capture(d,draws.size(),verts.data()+d.first,d.indexCount?indices:nullptr,
                        change==4?123:0,model,camera,change==5?nullptr:&old);
        draws.push_back(d);
    }
    void finish(size_t expected){
        const auto paired=history.resolve(verts,draws);
        assert(paired==expected);
        if(!expected)for(const auto& v:verts)assert(!v.motion[3]);
        old=camera;
        history.commit();
    }
    void verify(int i,float y,float x){
        const auto& d=draws[i];
        assert(d.previous.column[12]==x);
        const auto& v=verts[d.first+2];
        assert(v.y+v.motion[1]*(v.motion[3]/1024.f)==y);
        assert(v.z+v.motion[2]*(v.motion[3]/1024.f)==-y);
    }
};
int main(){
    Scene s;
    s.begin();s.add(0,1);s.add(18,-1);s.finish(0);
    // Reordered twins, camera motion, translation and simultaneous limb movement.
    s.camera.m[12]=25;
    s.begin();s.add(19,1);s.add(-1,-1);s.finish(2);
    s.verify(0,-1,18);s.verify(1,1,0);
    s.begin();s.add(-1,1);s.finish(1);s.verify(0,-1,24);
    // Colliding candidates on either side cannot steal each other's history.
    s.begin();s.add(-2);s.add(0);s.finish(0);
    s.begin();s.add(-1,1);s.finish(0);
    s.begin();s.add(50);s.finish(0);
    for(int i=1;i<=9;++i){
        s.begin();s.add(0,1);s.finish(0);
        s.begin();s.add(0,-1,i);s.finish(0);
        s.begin();s.finish(0);
    }
    s.begin();s.add(0,500,10);s.finish(0);
    s.begin();s.add(0,501,10);s.finish(1);s.verify(0,500,25);
    s.begin(false);s.add(0,502,10);s.finish(0);
    s.begin();s.add(0,1);s.finish(0);
    s.old.m[12]+=1; // unrelated camera
    s.begin();s.add(0,-1);s.finish(0);
    s.begin();for(int i=0;i<=256;++i)s.add(float(i*100));s.finish(0);
    s.begin();s.add(0,1);s.finish(0);
    // Both signs fit the quantizer even at the largest admitted displacement.
    s.begin();s.finish(0);
    s.begin();s.add(0,199999,11);s.finish(0);
    s.begin();s.add(0,-199999,11);s.finish(1);
    const auto& v=s.verts[2];
    assert(std::abs(v.y+v.motion[1]*(v.motion[3]/1024.f)-199999)<9.f);
    for(float value:{200000.f,std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()}){
        s.begin();s.add(0,value);s.finish(0);
        s.begin();s.add(0,1);s.finish(0);
    }
    std::puts("Per-instance vertex motion checks passed.");
}
