// SPDX-License-Identifier: MPL-2.0
// Standalone CPU regression for mixed Canvas batches.
#include "../../Renderer.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>
namespace urgl {
#include "../Hud.inl"
}

static void check(int w,int h,int inset,bool indexed){
    utvk::Draw d{};
    d.ui=true;d.w=w;d.h=h;
    d.current={{2.f/w,0,0,0, 0,2.f/h,0,0, 0,0,1,0, -1,-1,0,1}};
    std::vector<utvk::Vertex> v;
    std::vector<uint32_t> ix;
    std::vector<int> offsets;
    auto tile=[&](int x,int y,int width,int height,int delta){
        const auto first=uint32_t(v.size());
        unsigned order[]={0,1,2,2,1,3};
        if(indexed)for(auto i:order)ix.push_back(first+i);
        for(unsigned j=0;j<(indexed?4:6);++j){
            const auto corner=indexed?j:order[j];
            v.push_back({float(x+(corner&1)*width),float(y+(corner>>1)*height),.5f,
                         float(j)/8,.25f,0x88aa4411u});
            offsets.push_back(delta);
        }
    };
    tile(0,0,196,64,inset);             // clock
    tile(w-160,0,160,64,-inset);        // adrenaline
    tile(0,h-70,198,70,inset);          // health
    tile(0,h-124,198,60,inset);         // shield
    tile(198,h-70,198,70,inset);        // vehicle health
    tile(w-196,h-150,196,150,-inset);   // ammo and grenades
    tile(w*95/100-42,h*3/4-42,84,84,-inset); // UDamage
    tile(w/2-160,0,320,64,0);           // team score
    tile(w/2-510,h-70,1020,70,0);       // weapon bar
    tile(5,h/2,36,22,0);                // mid-screen marker
    tile(0,0,w,h,0);                    // full-screen overlay
    d.count=uint32_t(v.size());d.indexCount=uint32_t(ix.size());
    const auto source=v;
    auto unchanged=[&](const utvk::Draw& draw){
        if(urgl::centerHud(draw,v.data(),ix.data())||
           std::memcmp(source.data(),v.data(),v.size()*sizeof(v[0])))
            throw std::runtime_error("non-HUD draw changed");
    };
    d.ui=false;unchanged(d);
    d.ui=true;d.target=17;unchanged(d);
    d.target=0;d.x=4;unchanged(d);
    d.x=0;d.current.column[11]=1;unchanged(d);
    d.current.column[11]=0;
    if(urgl::centerHud(d,v.data(),ix.data())!=(inset?7u:0u))throw std::runtime_error("anchor count");
    for(size_t i=0;i<v.size();++i){
        auto expected=source[i];
        expected.x+=offsets[i];
        if(std::abs(v[i].x-expected.x)>.001f)throw std::runtime_error("wrong HUD position");
        expected.x=v[i].x;
        if(std::memcmp(&v[i],&expected,sizeof(expected)))throw std::runtime_error("distorted tile");
    }
}
int main(){
    for(bool indexed:{false,true}){
        check(1920,1200,0,indexed);check(1920,1080,0,indexed);
        check(2560,1080,320,indexed);check(3840,1080,960,indexed);
        check(3440,1440,440,indexed);check(5120,1440,1280,indexed);
    }
    puts("HUD: four anchors translated intact, centred bars and non-HUD geometry unchanged");
}
