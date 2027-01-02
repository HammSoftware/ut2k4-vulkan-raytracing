// No UT2004 dependency. Optional window is created on an inactive desktop. Exercise native vertex motion, depth,
// texturing, ray queries and NGX with a moving foreground rectangle.
#include <windows.h>
#include "Renderer.h"
#include <algorithm>
#include <vector>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <stdexcept>
using namespace utvk;
Transform at(float x){
    return {{1,0,0,0,0,1,0,0,0,0,1,0,x,0,0,1}};
}
bool inactiveDesktop(const char* name){
    char desk[256]{},input[256]{};DWORD bytes=0;
    HDESK active=OpenInputDesktop(0,FALSE,DESKTOP_READOBJECTS);
    if(!active)return false;
    bool ok=GetUserObjectInformationA(active,UOI_NAME,input,sizeof(input),&bytes) &&
        GetUserObjectInformationA(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,desk,sizeof(desk),&bytes) &&
        !strncmp(desk,"VkProbe_",8)&&!strcmp(desk,name)&&_stricmp(input,desk);
    CloseDesktop(active);
    return ok;
}
void pump(){
    MSG msg{};
    while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){
        if(msg.message==WM_QUIT)throw std::runtime_error("Probe window closed");
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}
// Colour each mip differently so a forced base level, nearest-mip sampling
// and stale views after changing the chain length fail independently.
int mipProbe(){
    Renderer r({64,64},{});
    constexpr uint32_t white=0xffffffff,red=0xff0000ff,green=0xff00ff00,blue=0xffff0000;
    r.atlas({1,1},&white);
    std::vector<uint32_t> chain(128*64,red),pixels(64*64);
    chain.insert(chain.end(),64*32,green);
    chain.insert(chain.end(),32*16,blue);
    r.texture(4,{128,64},std::move(chain),false,false);
    Draw d{at(0),at(0),0,6};
    d.texture=4;
    auto sample=[&](float footprint){
        Vertex v[6]{};
        int n=0;
        for(int i:{0,1,2,2,1,3}){
            float x=i&1?1.f:-1.f;
            float y=i&2?1.f:-1.f;
            v[n++]={x,y,.5f,.5f+x*.25f*footprint,.5f+y*.5f*footprint,white};
        }
        r.frame(v,6,&d,1);
        r.readback(pixels.data(),uint32_t(pixels.size()));
        return pixels[32*64+32];
    };
    if(sample(.5f)!=red||sample(2)!=green||sample(8)!=blue)return 61;
    // Anisotropic LOD selection is implementation-dependent. Check for
    // a monotonic blend through intermediate colours across the octave.
    unsigned previous=0,blended=0;
    for(unsigned i=1;i<=16;++i){
        const uint32_t mixed=sample(2.f+i*.125f);
        const unsigned g=(mixed>>8)&255,b=(mixed>>16)&255;
        if((mixed&255)||b<previous||g+b<254||g+b>256)return 62;
        if(g>16&&b>16)++blended;
        previous=b;
    }
    if(blended<2||previous<245)return 62;
    {
        // Force rehash and selective upload, then discard a deferred image
        // and reuse that ID as both a target and a changed texture.
        for(uint64_t id=100;id<200;++id)r.texture(id,{1,1},&red,true,true);
        r.texture(201,{1024,512},std::vector<uint32_t>(1024*512,blue),true,true);
        r.texture(202,{1024,512},std::vector<uint32_t>(1024*512,red),true,true);
        d.texture=201;
        if(sample(.5f)!=blue)return 217;
        r.forget(202);r.target(202,{64,64});
        r.texture(202,{1,1},&red,true,true);
        r.texture(202,{1,1},&green,true,true);
        d.texture=202;
        if(sample(.5f)!=green||sample(.5f)!=green)return 218;
        for(uint64_t id=100;id<=202;++id)r.forget(id);
        d.texture=4;
        puts("Selective uploads, replacement, rehash and pending texture removal passed");
    }
    if(r.supportsBC()){
        // Change format while keeping the dimensions and number of mips.
        // The odd-sized RGBA upload also exercises staging alignment.
        for(auto fmt:{BlockFormat::BC1,BlockFormat::BC2,BlockFormat::BC3}){
            std::vector<uint32_t> data;
            auto solid=[&](unsigned blocks,uint32_t colour){
                for(unsigned j=0;j<blocks;++j){
                    if(fmt==BlockFormat::BC2)data.insert(data.end(),{~0u,~0u});
                    if(fmt==BlockFormat::BC3)data.insert(data.end(),{255,0});
                    data.insert(data.end(),{colour,0});
                }
            };
            solid(32*16,0xf800);solid(16*8,0x07e0);solid(8*4,0x001f);
            r.texture(4,{128,64},std::move(data),false,false,fmt);
            r.texture(8,{1,1},&white,true,true);
            if(sample(.5f)!=red||sample(2)!=green||sample(8)!=blue)return 182;
        }
        puts("Native BC1, BC2 and BC3 mip chains and format changes passed");
    }
    d.blend=2;d.zWrite=false;d.ui=true;
    if(sample(4)!=red)return 63;
    d.ui=false;d.layers=Draw::Projector;
    if(sample(4)!=red)return 64;
    d.layers=0;
    r.texture(4,{128,64},std::vector<uint32_t>(128*64,white),false,false);
    if(sample(4)!=white)return 65;
    // Exceed the bulk threshold and alternate which texture is visible.
    // Check an update of an existing descriptor and an unused new image.
    d.texture=4;
    r.texture(4,{128,64},std::vector<uint32_t>(128*64,red),false,false);
    r.texture(5,{2048,2048},std::vector<uint32_t>(2048*2048,green),true,true);
    r.texture(6,{1,1},&blue,true,true);
    if(sample(1)!=red)return 66;
    d.texture=6;
    if(sample(1)!=blue)return 67;
    d.texture=5;
    if(sample(1)!=green)return 68;
    puts("Mips: filtering, Canvas, projectors, replacement and deferred uploads passed");
    return 0;
}

static bool rgbClose(uint32_t c,int r,int g,int b){
    return abs(int(c&255)-r)<=2&&abs(int((c>>8)&255)-g)<=2&&abs(int((c>>16)&255)-b)<=2;
}

// Verify contributions independently of a map, DLSS history or exposure.
int surfaceProbe(){
    Renderer r({96,64},{});
    const uint32_t white=0xffffffff,red=0xff000060,blue=0xff600000,black=0xff000000;
    r.atlas({1,1},&white);
    auto tex=[&](uint64_t id,uint32_t c){r.texture(id,{1,1},&c,true,true);};
    tex(1,red);tex(2,blue);tex(3,0x00000000);tex(4,white);
    r.texture(6,{3,2},std::vector<uint32_t>(6,0xff006000),true,true);
    Draw d{at(0),at(0),0,6};
    d.texture=1;
    std::vector<uint32_t> pixels(96*64);
    std::vector<LayerVertex> layers(6);
    for(auto& layer:layers)layer.reflection[2]=1;
    auto sample=[&](uint32_t color=0xffffffff,float right=1.f,float u=.5f,float t=.5f){
        Vertex v[6]{};int n=0;
        for(int i:{0,1,2,2,1,3})
            v[n++]={i&1?right:-1.f,i&2?1.f:-1.f,.5f,u,t,color};
        r.frame(v,6,&d,1,false,nullptr,0,nullptr,&layers);
        r.readback(pixels.data(),uint32_t(pixels.size()));
        return pixels[32*96+24];
    };
    d.layers=Draw::AddSpecMask;d.opacity=2;d.specular=6;d.lightmap=3;
    if(!rgbClose(sample(),96,0,96))return 71;
    d.lightmap=4;
    if(!rgbClose(sample(),96,96,96))return 72;
    d.surface=Draw::HalfReflection;
    if(!rgbClose(sample(),96,48,96))return 73;
    d.surface|=Draw::QuarterReflection;
    if(!rgbClose(sample(),96,24,96))return 183;
    d.surface|=Draw::Reflection50;
    if(!rgbClose(sample(),96,12,96))return 193;
    d.surface&=~Draw::Reflection50;
    d.surface|=Draw::WeaponMetal|Draw::Reflection67; // Shock and Super Shock.
    if(!rgbClose(sample(),96,16,96))return 184;
    d.surface=Draw::WeaponMetal|Draw::HalfReflection|Draw::Reflection67;
    if(!rgbClose(sample(),96,32,96))return 185;
    d.surface=Draw::WeaponMetal|Draw::HalfReflection|Draw::Reflection20;
    if(!rgbClose(sample(),96,10,96))return 186;
    d.surface=0;
    d.lightmap=d.specular=0;
    d.layers=Draw::Projector|Draw::AdditiveDecal|Draw::ProjectorMask;
    d.opacity=3;
    if(!rgbClose(sample(),0,0,0))return 194;
    d.opacity=4;
    if(!rgbClose(sample(),96,0,0))return 195;
    d.layers=0;d.lightmap=d.opacity=d.specular=0;
    d.surface=Draw::DistanceFog;d.fog={0,.5f,float(255<<8),0};
    d.clearColor=true;d.clearRGBA=0xff0000ff;
    if(!rgbClose(sample(white,0),48,128,0)||pixels[32*96+80]!=d.clearRGBA)return 74;
    d.clearColor=false;d.fog={};
    d.layers=Draw::MaskedDiffuse|Draw::InvertMask;d.lightmap=2;
    d.surface=Draw::VertexMask;
    if(!rgbClose(sample(white),0,0,96)||!rgbClose(sample(0x00ffffff),96,0,0))return 75;
    d.surface|=Draw::HotSurface;
    d.clearColor=true;d.clearRGBA=black;
    const auto heat=sample(0x00ffffff,0);
    if((heat&255)<120||!(pixels[32*96+48]&255)||(pixels[32*96+80]&255))return 76;
    d.surface=Draw::VertexMask;
    if(!rgbClose(sample(0x00ffffff,0),96,0,0)||(pixels[32*96+48]&255))return 77;
    d.surface=Draw::GlowMask;
    if(!rgbClose(sample(),130,0,0))return 78;
    d.texture=3;
    if(!rgbClose(sample(),0,0,96))return 79;
    d.layers=0;d.lightmap=0;d.texture=2;
    d.surface=Draw::GreenLiquid;
    if(!rgbClose(sample(),0,115,42))return 123;
    d.surface|=Draw::BioTank;
    if(!rgbClose(sample(),0,0,96))return 124; // No green on non-slime texels.
    d.texture=6;
    if(!rgbClose(sample(),0,201,0))return 187;
    d.texture=2;
    d.surface|=Draw::BioAmmo;
    d.ammo=AmmoMask::Bio;
    if(!rgbClose(sample(),0,0,96))return 151; // No glow on non-green pixels.
    d.texture=6;
    if(!rgbClose(sample(),0,109,0))return 242;
    d.surface=0;
    // Feed the same red texel into the lid, handle, lock, painted rocket,
    // warning label and underside. The full former lens term was .56.
    d.texture=1;d.ammo=AmmoMask::Rocket;
    auto uv=[&](float x,float y){return sample(white,1.f,x/256.f,y/256.f);};
    if(!rgbClose(uv(170,75),141,5,2)||uv(233,72)!=red||uv(37,205)!=red||
       uv(92,95)!=red||uv(139,76)!=red||uv(184,201)!=red)return 243;
    d.texture=4;
    if(uv(170,75)!=white)return 244;
    d.texture=1;d.ammo=AmmoMask::Flak;
    if(!rgbClose(uv(63,110),141,5,2)||uv(160,20)!=red)return 245;
    d.ammo=AmmoMask::Shock;tex(9,0xff909000);d.texture=9;
    if(!rgbClose(uv(52,106),2,144,153)||!rgbClose(uv(52,90),0,144,144))return 246;
    // Stock bright cell and darker grid samples under zero ambient.
    auto cell=[&](uint32_t color){tex(9,color);return sample(black,1.f,50.f/256,145.f/256);};
    if(!rgbClose(cell(0xfffffad5),110,244,255)||!rgbClose(cell(0xff9c9529),22,146,165)||
       !rgbClose(cell(0xff888888),0,0,0)||!rgbClose(cell(0xff2222ff),0,0,0))return 252;
    d.ammo=AmmoMask::Link;tex(10,0xff009090);d.texture=10;
    if(!rgbClose(uv(228,87),175,167,4)||!rgbClose(uv(113,200),144,144,0))return 247;
    d.ammo=AmmoMask::None;
    puts("Ammunition: half-strength panels, inert casing, handle, rocket paint and labels passed");
    d.layers=Draw::DoubleDamage;
    d.texture=4;d.opacity=7;
    tex(7,0x80600050);
    if(!rgbClose(sample(0xff804080),144,32,160))return 152;
    d.layers=0;d.opacity=0;d.texture=2;
    d.surface=Draw::ElectricArc;
    if(!rgbClose(sample(),0,0,155))return 125;
    puts("Weapon reflection ratios, localized Bio charge, ammo, projectile goo and half arc corona passed");
    puts("Surfaces: additive colour, masked gloss, half reflection, fog, sky clear, lava blend and glow passed");
    // Alternate retained and streamed geometry. Old ranges must survive a
    // frame without streamed vertices and a replacement at a new offset.
    uint32_t ix[]={0,1,2,2,1,3};
    Vertex v[4]{};
    for(unsigned i=0;i<4;i++)v[i]={i&1?.30f:-.30f,i&2?1.f:-1.f,.5f,.5f,.5f,white};
    Draw strips[3]{};
    for(int i=0;i<3;i++){
        auto& b=strips[i];
        b.current=b.previous=at(float(i-1)*.66f);b.count=4;b.indexCount=6;
        b.texture=i==0?1:i==1?4:2;
        if(i!=1)b.mesh=std::make_shared<const RasterMesh>(v,4,ix,6);
    }
    for(int pass=0;pass<9;++pass){
        if(pass==1)strips[1].mesh=strips[2].mesh;
        if(pass==2){
            strips[1].mesh.reset();
            strips[0].mesh=std::make_shared<const RasterMesh>(v,4,ix,6);
        }
        if(pass==3)strips[1].mesh=std::make_shared<const RasterMesh>(v,4,ix,0);
        if(pass==4)strips[2].mesh=strips[1].mesh;
        if(pass==5)strips[1].terrainIndices=std::make_shared<const TerrainIndices>(std::vector<uint16_t>(ix,ix+6));
        if(pass==6)strips[2].terrainIndices=strips[1].terrainIndices;
        if(pass==7){
            strips[0].mesh=strips[2].mesh;
            strips[0].terrainIndices=strips[1].terrainIndices;
        }
        if(pass==8)strips[1].terrainIndices.reset();
        const bool retained=pass==1||pass>=3;
        const bool fixed=pass==1||pass==6||pass==7;
        r.frame(retained?nullptr:v,retained?0:4,strips,3,false,fixed?nullptr:ix,fixed?0:6);
        r.readback(pixels.data(),uint32_t(pixels.size()));
        if(!rgbClose(pixels[32*96+16],96,0,0)||!rgbClose(pixels[32*96+48],255,255,255)||
           !rgbClose(pixels[32*96+80],0,0,96))return 80;
    }
    {
        // Compare ordinary draws to the retained instance pipeline at every
        // pixel. Alternate sides so both style binding transitions are used.
        for(auto& p:v)p.color=0xff405080;
        auto shared=std::make_shared<const RasterMesh>(v,4,ix,6);
        for(int side=0;side<=1;++side){
            Draw tiles[3]{};
            for(int i=0;i<3;++i){
                auto& b=tiles[i];
                b.mesh=shared;b.count=4;b.indexCount=6;
                b.current=at(float(i-1)*.66f);b.previous=at(float(i-1)*.35f);
                b.texture=(i==2-2*side)?2:4;
            }
            r.frame(nullptr,0,tiles,3,false);
            r.readback(pixels.data(),uint32_t(pixels.size()));
            const auto oneByOne=pixels;
            if(!rgbClose(oneByOne[32*96+48],128,80,64))return 214;
            for(auto& b:tiles)b.opaqueCoverage=true;
            if(!tiles[side].joinsRigid(tiles[side+1]))return 215;
            r.frame(nullptr,0,tiles,3,false);
            r.readback(pixels.data(),uint32_t(pixels.size()));
            if(pixels!=oneByOne)return 216;
        }
        puts("Rigid instancing: matching per-vertex colour, transforms and style rebinding passed");
    }
    ix[5]=4;
    strips[0].terrainIndices=std::make_shared<const TerrainIndices>(std::vector<uint16_t>(ix,ix+6));
    try { r.frame(nullptr,0,strips,1,false);return 82; }
    catch(const std::runtime_error& ex){if(!strstr(ex.what(),"Terrain index outside draw"))throw;}
    strips[0].terrainIndices.reset();
    strips[0].mesh=std::make_shared<const RasterMesh>(v,4,ix,6);
    try { r.frame(nullptr,0,strips,1,false);return 81; }
    catch(const std::runtime_error& ex){if(!strstr(ex.what(),"Index outside retained draw"))throw;}
    puts("Surfaces: retained ranges, shared draws, streamed indices, replacement and rejection passed");
    return 0;
}

// Look straight down on a grey floor. The 6 x 6 x 100 UU orange post is
// visible only to ray queries. Fixed hemisphere directions paint long red
// spokes on the floor, distinguishable from ordinary local sampling noise.
int stripProbe(){
    constexpr int size=512,sectors=96;
    Options opt{};opt.rtgi=true;opt.reflections=false;
    Renderer r({size,size},opt);
    const uint32_t grey=0xff808080,hot=0xff0030ff;
    const uint32_t white=0xffffffff;
    r.atlas({1,1},&white);
    r.texture(1,{1,1},&grey,true,true);
    RayScene scene;
    scene.worldToClip={{1,0,0,0, 0,1,0,0, 0,0,-1,-1, 0,0,127,128}};
    Draw d{scene.worldToClip,scene.worldToClip,0,6};
    d.texture=1;
    Vertex floor[6]{};
    int n=0;
    for(int q:{0,1,2,2,1,3}){
        float x=q&1?128.f:-128.f,y=q&2?128.f:-128.f;
        floor[n++]={x,y,0,0,0,0xffffffff};
        scene.level.push_back({x,y,0,grey});
    }
    auto sample=[&](bool cameraCut=false){
        std::vector<uint32_t> pixels(size*size);
        r.frame(floor,6,&d,1,cameraCut,nullptr,0,&scene);
        r.readback(pixels.data(),uint32_t(pixels.size()));
        return pixels;
    };
    // Shift only the projection centre. Keep the eye and the scene fixed
    // and apply the same offsets to raster draw and world reconstruction.
    auto jitter=[&](Transform camera,float x,float y){
        for(int i=0;i<16;i+=4){
            const float scale=camera.column[i+3]*(2.f/size);
            camera.column[i]+=x*scale;
            camera.column[i+1]+=y*scale;
        }
        d.previous=d.current;
        scene.worldToClip=d.current=camera;
        return sample();
    };
    const auto control=sample();
    for(float side:{-3.f,3.f})for(int q:{0,1,2,2,1,3}){
        const float u=q&1?3.f:-3.f,z=q&2?100.f:0.f;
        scene.level.push_back({side,u,z,hot});
    }
    for(float side:{-3.f,3.f})for(int q:{0,1,2,2,1,3}){
        const float u=q&1?3.f:-3.f,z=q&2?100.f:0.f;
        scene.level.push_back({u,side,z,hot});
    }
    ++scene.revision;
    const auto lit=sample();
    const bool stable=lit==sample();
    const auto overhead=scene.worldToClip;
    const auto postA=jitter(overhead,-.25f,.25f),postB=jitter(overhead,.25f,-.25f);
    // Row and sector averages can hide strong pixel noise. Compare each
    // pixel's red gain against its 80 neighbours, excluding the centre.
    // The symmetric stencil cancels a linear falloff in the post's glow.
    struct Grain {
        int samples=0,outliers=0;
        double sum=0,squared=0,temporal=0;
        double mean()const{return sum/samples;}
        double rms()const{return std::sqrt(squared/samples);}
        double jitterRms()const{return std::sqrt(temporal/samples);}
        void report(const char* region)const{
            printf("Strip %s grain: mean gain %.3f, local RMS %.3f, residual >3 at %d/%d pixels (%.2f%%), jitter RMS %.3f\n",
                   region,mean(),rms(),outliers,samples,100.*outliers/samples,jitterRms());
        }
    } nearPost,post,panel;
    auto measure=[&](Grain& region,const auto& bright,const auto& dark,const auto& a,const auto& b,int i){
        auto gain=[&](int j){return int(bright[j]&255)-int(dark[j]&255);};
        const int center=gain(i);
        int others=-center;
        for(int dy=-4;dy<=4;++dy)for(int dx=-4;dx<=4;++dx)
            others+=gain(i+dy*size+dx);
        const double residual=center-others/80.;
        const double change=int(a[i]&255)-int(b[i]&255);
        region.sum+=center;
        region.squared+=residual*residual;
        region.temporal+=change*change;
        region.outliers+=std::abs(residual)>3.;
        ++region.samples;
    };
    double red[sectors]{};
    int count[sectors]{},errors=0;
    constexpr double pi=3.141592653589793;
    for(int y=0;y<size;++y)for(int x=0;x<size;++x){
        // The raster footprint is 256 UU wide, centred between pixels.
        const double dx=(x+.5-size/2)*.5,dy=(y+.5-size/2)*.5;
        const double radius2=dx*dx+dy*dy;
        if(radius2<12*12||radius2>=84*84)continue;
        const int index=y*size+x;
        if(!rgbClose(control[index],128,128,128))++errors;
        if(radius2<36*36){
            measure(nearPost,lit,control,postA,postB,index);
            continue;
        }
        const int bin=int((std::atan2(dy,dx)+pi)*sectors/(2*pi))%sectors;
        measure(post,lit,control,postA,postB,index);
        const auto color=lit[index];
        red[bin]+=double(color&255)-.5*(((color>>8)&255)+((color>>16)&255));
        ++count[bin];
    }
    double mean=0,peak=0;
    for(int i=0;i<sectors;++i){
        red[i]/=count[i];
        mean+=red[i]/sectors;
        if(red[i]>peak)peak=red[i];
    }
    int spikes=0;
    for(double value:red)if(value>2*mean+.5)++spikes;
    printf("Strip: red excess mean %.3f, peak %.3f, outliers %d/%d, control errors %d, stable %d\n",
           mean,peak,spikes,sectors,errors,int(stable));
    nearPost.report("near post");
    post.report("post");
    const bool overheadOK=!errors&&stable&&r.stats().queryFrames==5&&mean>=.7;

    // Follow 8x8 field means through a full subpixel sequence. This
    // resolves changes smaller than one RGBA8 step without counting the
    // spatial falloff of the light as temporal variance.
    constexpr int phases=32,tile=8;
    auto halton=[](int index,int base){
        float shift=-.5f,weight=1;
        for(;index;index/=base){
            weight/=base;
            shift+=weight*(index%base);
        }
        return shift;
    };
    auto restart=[&](){
        d.previous=d.current=scene.worldToClip=overhead;
        return sample(true);
    };
    const auto initial=restart();
    struct Field { double last=0,mean=0; };
    std::vector<Field> fields;
    double deltas=0,variance=0;
    for(int phase=1;phase<=phases;++phase){
        const auto frame=jitter(overhead,halton(phase,2),halton(phase,3));
        int field=0;
        for(int y=0;y<size;y+=tile)for(int x=0;x<size;x+=tile){
            const double dx=(x+tile/2-size/2)*.5,dy=(y+tile/2-size/2)*.5;
            const double radius2=dx*dx+dy*dy;
            if(radius2<12*12||radius2>=84*84)continue;
            if(phase==1)fields.emplace_back();
            auto& history=fields[field++];
            int sum=0;
            for(int j=0;j<tile;++j)for(int i=0;i<tile;++i)
                sum+=frame[(y+j)*size+x+i]&255;
            const double value=double(sum)/(tile*tile);
            const double change=value-history.last,offset=value-history.mean;
            if(phase>1)deltas+=change*change;
            history.last=value;
            history.mean+=offset/phase;
            variance+=offset*(value-history.mean);
        }
    }
    const bool reset=initial==restart();
    const double temporalRms=std::sqrt(variance/(phases*fields.size()));
    const double stepRms=std::sqrt(deltas/((phases-1)*fields.size()));
    printf("Strip temporal: %d phases, %zu 8x8 fields, RMS %.6f, frame delta RMS %.6f, cut reset %d\n",
           phases,fields.size(),temporalRms,stepRms,int(reset));

    // Look almost parallel to a floor rising 1 UU per 32 UU forward.
    // An oversized, parallel orange panel is visible to GI only. Every
    // receiver in the measured band sees the same hemisphere, even where
    // adjacent rows differ in inverse depth by several percent.
    scene.worldToClip={{1,0,0,0, 0,-1,0,0, 0,0,1,1, 0,0,-1,0}};
    d.current=d.previous=scene.worldToClip;
    scene.level.clear();
    n=0;
    for(int q:{0,1,2,2,1,3}){
        const float x=q&1?2048.f:-2048.f,z=q&2?2048.f:1.f,y=z/32.f-32.f;
        floor[n++]={x,y,z,0,0,white};
        scene.level.push_back({x,y,z,grey});
    }
    ++scene.revision;
    const auto bare=sample();
    for(int q:{0,1,2,2,1,3}){
        const float x=q&1?2048.f:-2048.f,z=q&2?2048.f:-2048.f;
        scene.level.push_back({x,z/32.f+64.f,z,hot});
    }
    ++scene.revision;
    const auto slope=sample();
    const bool steady=slope==sample();
    const auto grazing=scene.worldToClip;
    const auto slopeA=jitter(grazing,-.25f,.25f),slopeB=jitter(grazing,.25f,-.25f);
    constexpr int firstRow=size/2+8,rows=48,left=size/8,right=size-left;
    double low=255,high=-255;
    int misses=0;
    for(int y=firstRow;y<firstRow+rows;++y){
        double row=0;
        for(int x=left;x<right;++x){
            const auto i=y*size+x;
            if(!rgbClose(bare[i],128,128,128))++misses;
            measure(panel,slope,bare,slopeA,slopeB,i);
            row+=double(slope[i]&255)-double(bare[i]&255);
        }
        row/=right-left;
        if(row<low)low=row;
        if(row>high)high=row;
    }
    printf("Strip grazing: red gain per row %.3f to %.3f, spread %.3f, control errors %d, stable %d\n",
           low,high,high-low,misses,int(steady));
    panel.report("grazing");
    if(!overheadOK)return 114;
    if(spikes>3||peak>3*mean+1)return 115;
    if(misses||!steady||r.stats().queryFrames!=10+phases+2||low<10.)return 117;
    if(high-low>3.)return 118;
    // A flat or disabled bounce is quiet too. Require a bright panel
    // and a distinct radial gradient from the thin emitter.
    if(post.mean()<1.5||nearPost.mean()<post.mean()+3.||panel.mean()<40.)return 120;
    // Allow sub-code quantisation noise and rare edge cases (0.1%).
    // The true gradient also changes slightly with jitter near the post.
    for(auto region:{nearPost,post,panel})
        if(region.outliers*1000>region.samples)return 121;
    if(nearPost.rms()>.60||post.rms()>.50||panel.rms()>.40)return 122;
    if(nearPost.jitterRms()>.95||post.jitterRms()>.65||panel.jitterRms()>.40)return 123;
    if(!reset)return 126;
    // One third of the original 0.1713 temporal and 0.2800 frame delta
    // on the reference post with only spatial filtering.
    if(temporalRms>.0571||stepRms>.0934)return 127;
    return 0;
}

// The receiver always has identical raster colour and depth. The only other
// geometry is BEHIND the camera and never submitted to the rasterizer.
int worldProbe(){
    Options opt{};opt.rtao=opt.rtgi=true;
    Renderer r({96,96},opt);
    uint32_t white=0xffffffff;
    r.atlas({1,1},&white);
    Vertex v[6]{};
    RayScene scene;
    scene.worldToClip={{1,0,0,0, 0,1,0,0, 0,0,1,1, 0,0,-1,0}};
    Draw d{scene.worldToClip,scene.worldToClip,0,6};
    int n=0;
    for(int i:{0,1,2,2,1,3})
        v[n++]={i&1?10.f:-10.f,i&2?10.f:-10.f,10,0,0,0xff808080};
    std::vector<uint32_t> pixels(96*96);
    auto sample=[&](){
        r.frame(v,6,&d,1,false,nullptr,0,&scene);
        r.readback(pixels.data(),uint32_t(pixels.size()));
        auto c=pixels[48*96+48];
        printf("World probe RGB %u %u %u\n",c&255,(c>>8)&255,(c>>16)&255);
        return c;
    };
    auto plain=sample();
    for(auto& p:v)scene.level.push_back({p.x*30,p.y*30,-12,0xff0000ff});
    ++scene.revision;
    auto red=sample();
    // Grow the live BLAS, then independently grow the material SSBO.
    // Neither operation changes the built level or the shaded receiver.
    scene.transient.resize(5000*3,{100000,100000,100000,0xffffffff});
    if(sample()!=red)return 81;
    scene.skinTexels.resize(1100000,0xff00ff00);
    ++scene.skinRevision;
    if(sample()!=red)return 82;
    scene.transient.clear();scene.skinTexels.clear();++scene.skinRevision;
    if(sample()!=red)return 83;
    for(auto& p:scene.level)p.color=0xff00ff00;
    ++scene.revision;
    auto green=sample();
    scene.transient.swap(scene.level);++scene.revision;
    auto moving=sample();
    scene.transient.clear();
    auto restored=sample();
    if(!r.stats().rayQueries||plain!=restored||green!=moving||
       (red&255)<=((red>>8)&255)||((green>>8)&255)<=(green&255)||
       (plain&255)<=(green&255))return 31;
    puts("World: hidden static and dynamic geometry, colour bounce, removal and map switch passed");
    // The projected gold layer should see objects behind the camera even
    // with indirect diffuse light and ambient occlusion both disabled.
    if(r.control(u"VULKANMENU APPLY 3 0 0 0 0 1 1")!="VKM3 OK")return 32;
    uint32_t gold=0xff1070b0;
    r.texture(8,{1,1},&gold,true,true);
    d.texture=8;d.layers=Draw::EnvGradient;d.environment=true;
    std::vector<LayerVertex> layer(6);
    for(auto& coord:layer)coord.reflection[2]=1;
    for(auto& p:v)p.color=white;
    auto reflected=[&](uint32_t color){
        scene.level.clear();
        for(auto& p:v)scene.level.push_back({p.x*30,p.y*30,-12,color});
        ++scene.revision;
        r.frame(v,6,&d,1,false,nullptr,0,&scene,&layer);
        r.readback(pixels.data(),uint32_t(pixels.size()));
        auto c=pixels[48*96+48];
        printf("%s RGB %u %u %u\n",d.layers==Draw::Crt?"CRT":(d.surface&Draw::ReflectWater)?"Water":d.surface?"Glass":"Gold",
               c&255,(c>>8)&255,(c>>16)&255);
        return c;
    };
    auto warm=reflected(0xff0000ff),cool=reflected(0xff00ff00);
    if((warm&255)<(cool&255)+15||((cool>>8)&255)<((warm>>8)&255)+15)return 33;
    // A dull duct still reflects the room. Keep a substantial diffuse
    // component, even at the brightest part of its specularity map.
    d.layers=Draw::AlbedoSpecular;
    uint32_t steel=0x01606060;
    r.texture(8,{1,1},&steel,true,true);
    auto ductRed=reflected(0xff0000ff),ductGreen=reflected(0xff00ff00);
    if((ductRed&255)<(ductGreen&255)+20||((ductGreen>>8)&255)<((ductRed>>8)&255)+20)return 184;
    steel|=0xff000000;
    r.texture(8,{1,1},&steel,true,true);
    auto polish=reflected(0xff0000ff);
    if((polish&255)<(ductRed&255)+15||((polish>>8)&255)<42)return 185;
    r.texture(8,{1,1},&gold,true,true);
    d.layers=Draw::EnvGradient;
    puts("Brushed metal reflects off-camera objects and preserves its diffuse layer");
    // Keep the receiver's diffuse spill and reflected wall identical.
    // Only the weapon should glint, and only for a clear ray to a point.
    scene.health={{1,1,1,-1}};
    for(float z:{-8.f,-20.f}){
        scene.fireflies.bounds[0]={0,0,z,128};
        scene.fireflies.sources[0][0]={0,0,z,1.f/15};
        d.surface=0;
        auto wall=reflected(0xff00ff00);
        d.surface=Draw::WeaponMetal;
        auto weapon=reflected(0xff00ff00);
        if(z==-8.f?(weapon&255)<(wall&255)+10:weapon!=wall)return 210;
    }
    scene.fireflies={};scene.health={};d.surface=0;
    puts("A single firefly glints on weapon metal and is blocked by the wall passed");
    // Neither the gold material nor the water below has a panel. A
    // textured moving body behind the eye occludes the red static wall.
    // A nearer additive particle must be visible over that body.
    auto liveReflection=[&](uint32_t expected){
        auto drawLive=[&](){
            r.frame(v,6,&d,1,false,nullptr,0,&scene,&layer);
            r.readback(pixels.data(),uint32_t(pixels.size()));
            return pixels[48*96+48];
        };
        auto before=reflected(0xff0000ff);
        scene.skinTexels={0xff00ff00};
        for(auto& p:v)scene.transient.push_back({p.x*30,p.y*30,-6,white});
        scene.liveUV.assign(6,RayUV{0,0,0,0x10001});
        auto body=drawLive();
        // Exhausted skin pool. The diffuse colour travels in the unused
        // offset and must give the same result as a uniform green tile.
        scene.liveUV.assign(6,RayUV{0,0,0x0800ff00,0});
        if(drawLive()!=body)return false;
        // Static geometry at exactly the same distance has no bitmap.
        // Prefer live UVs over its red vertex tint.
        scene.liveUV.assign(6,RayUV{0,0,0,0x10001});
        for(auto& p:scene.transient)p.z=-12;
        if(drawLive()!=body)return false;
        for(auto& p:scene.transient)p.z=-6;
        scene.skinTexels.push_back(0xff0000ff);
        for(auto& p:v)scene.effects.push_back({p.x*30,p.y*30,-2,white});
        scene.effectUV.assign(6,RayUV{0,0,(9u<<24)|1u,0x10001});
        auto effect=drawLive();
        scene.effects.clear();scene.effectUV.clear();
        auto after=drawLive();
        scene.transient.clear();scene.liveUV.clear();
        scene.skinTexels.clear();++scene.skinRevision;
        return before!=body&&body==expected&&after==expected&&(effect&255)>(body&255)+12&&drawLive()==before;
    };
    if(!liveReflection(cool))return 151;
    d.environment=false;
    if(reflected(0xff00ff00)!=gold)return 34;
    puts("Gold: coloured ray hits and original texture fallback passed");
    d.environment=true;d.layers=0;d.surface=Draw::ReflectGlass;d.blend=2;d.zWrite=false;
    auto glassRed=reflected(0xff0000ff),glassGreen=reflected(0xff00ff00);
    if(!rgbClose(glassRed,182,103,15)||!rgbClose(glassGreen,162,123,15))return 84;
    // At normal incidence the boosted pane should transmit 89.36% and
    // reflect 10.64%. Ordinary glass above retains the original 8%.
    d.surface|=Draw::PaydorWindow;
    if(!rgbClose(reflected(0xff0000ff),184,100,14)||!rgbClose(reflected(0xff00ff00),157,127,14))return 128;
    {
        // Rankin: an opaque mullion, an opening and a translucent pane
        // share one material. Only the pane may reflect the moving wall.
        const auto saved=d;
        d.clearColor=true;d.clearRGBA=0xffff0000;
        d.layers=Draw::RankinPane;d.surface=0;
        auto window=[&](uint32_t rgba,uint32_t wall){
            d.texture=918;r.texture(918,{1,1},&rgba,true,true);
            return reflected(wall);
        };
        if(!rgbClose(window(gold,0xff00ff00),176,112,16)||
           !rgbClose(window(0x001070b0,0xff00ff00),0,0,255))return 195;
        const auto paneR=window(0x5a1070b0,0xff0000ff);
        const auto paneG=window(0x5a1070b0,0xff00ff00);
        if(!rgbClose(paneR,97,32,140)||!rgbClose(paneG,51,78,140))return 196;
        d=saved;
        puts("Rankin glass reflects while the grid and missing shards preserve their colour");
    }
    // Lostfaith's translucent pool must transmit the blue floor. The
    // same gold bitmap and red/green ray hits separate tint from reflection.
    const auto paneState=d;
    d.clearColor=true;d.clearRGBA=0xffff0000;d.blend=4;
    d.surface=Draw::ReflectWater;
    const auto poolRed=reflected(0xff0000ff),poolGreen=reflected(0xff00ff00);
    if(!rgbClose(poolRed,70,5,174)||!rgbClose(poolGreen,4,71,174))return 137;
    if(!liveReflection(poolGreen))return 152;
    // The emitters are behind the camera and have no screen tiles.
    // Only the reflected hit on the green wall can receive their light.
    scene.health.projection[0]=scene.health.projection[1]=scene.health.projection[2]=1;
    scene.health.projection[3]=-1;
    scene.fireflies.bounds[0]={0,0,-8,128};
    for(auto& q:scene.fireflies.sources[0])q={0,0,-8,1.f/15};
    const auto litPool=reflected(0xff00ff00);
    scene.fireflies={};scene.health={};
    if((litPool&255)<(poolGreen&255)+4||reflected(0xff00ff00)!=poolGreen)return 169;
    puts("Firefly spill on an off-camera reflection and removal passed");
    puts("Gold and water: live skin, additive particles, atlas append and removal passed");
    puts("Gold and water: exhausted skin pool and coincident untextured level hit passed");
    d.surface|=Draw::RiverWater;
    const auto riverRed=reflected(0xff0000ff),riverGreen=reflected(0xff00ff00);
    if(!rgbClose(riverRed,60,33,138)||!rgbClose(riverGreen,42,51,138))return 138;
    d.surface|=Draw::SewerWater;
    const auto sewerRed=reflected(0xff0000ff),sewerGreen=reflected(0xff00ff00);
    if(((sewerRed>>16)&255)>=120||((sewerRed>>16)&255)<=50||
       (sewerRed&255)<(sewerGreen&255)+12)return 181;
    {
        const auto texture=d.texture;
        const uint32_t zero=0;
        r.texture(95,{1,1},&zero,true,true);
        d.texture=95;
        for(auto& p:v)p.alphaRef=.1f;
        const auto noMoss=reflected(0xff0000ff);
        d.surface=Draw::ReflectWater|Draw::IceMaterial;
        const auto ice=reflected(0xff0000ff);
        uint32_t maskA=0x88000000,maskB=0x88ffffff;
        r.texture(96,{1,1},&maskA,true,true);
        r.texture(97,{1,1},&maskB,true,true);
        d.layers=Draw::TextureAlpha;d.opacity=96;
        const auto darkMask=reflected(0xff0000ff);
        d.opacity=97;
        if(darkMask!=reflected(0xff0000ff)||darkMask!=ice)return 198;
        const uint32_t aqua[]={0xff0a1400,0xff0a1400,0xff0a1400,0xff0a1400,0xff0a1400,0xff0a1400};
        r.texture(98,{3,2},aqua,true,true);
        d.specular=98;d.layers|=Draw::IcePool;
        if(!rgbClose(reflected(0xff0000ff),41,17,108))return 201;
        d.opacity=d.specular=0;d.layers=0;
        d.surface|=Draw::RiverWater;
        const auto glacier=reflected(0xff00ff00);
        if((noMoss&255)<30||((noMoss>>16)&255)>140||!rgbClose(ice,55,18,117)||
           ((glacier>>16)&255)>75||ice==glacier)return 197;
        for(auto& p:v)p.alphaRef=-1.f;
        d.texture=texture;
        d.surface=Draw::IceMaterial;d.blend=0;
        d.specular=95;
        if(!rgbClose(reflected(0xff0000ff),176,112,16))return 199;
        d.specular=texture;
        const auto redIce=reflected(0xff0000ff);
        const auto greenIce=reflected(0xff00ff00);
        if((redIce&255)<(greenIce&255)+80)return 200;
        d.specular=0;
        puts("Continuous water: transparent moss, ice, deep channel passed");
    }
    d.surface=Draw::PoolCaustics;
    d.layers=Draw::Projector|Draw::ModulateDecal;d.texture=0;d.blend=1;d.clearRGBA=0xff606060;
    for(auto& p:v)p.u=p.v=.5f;
    const auto wet=sample();
    for(auto& p:v)p.z=210.f;
    const auto dry=sample();
    if(!rgbClose(wet,107,117,121)||!rgbClose(dry,96,96,96))return 139;
    for(auto& p:v){p.u=p.v=0;p.z=10.f;}
    d=paneState;
    d.surface=Draw::ReflectGlass;
    // Two transparent faces with opposite triangulation. A green ray hit
    // must keep the blue background visible in either primitive order.
    auto shell=[&](bool reverse){
        Draw pane[]={d,d};
        for(auto& face:pane){
            face.layers=Draw::ConstantAlpha;
            face.surface=Draw::ReflectGlass|Draw::GlassShell;
        }
        pane[0].clearColor=true;
        pane[0].clearRGBA=0xffff0000;
        std::vector<Vertex> faces(v,v+6);
        for(int i:{0,2,5,0,5,1})faces.push_back(v[i]);
        for(auto& p:faces)p.color=0x66ffffff;
        pane[reverse?0:1].first=6;
        r.frame(faces.data(),12,pane,2,false,nullptr,0,&scene);
        r.readback(pixels.data(),uint32_t(pixels.size()));
        return pixels[48*96+36];
    };
    auto front=shell(false),back=shell(true);
    if(r.control(u"VULKANMENU APPLY 3 0 0 0 0 0 1")!="VKM3 OK"||reflected(0xff00ff00)!=gold)return 85;
    auto original=shell(false);
    if(front!=back||!rgbClose(front,20,33,207)||!rgbClose(original,113,72,102))return 86;
    puts("Glass: transmitted colour, single pane reflection and original texture fallback passed");
    d.clearColor=true;d.clearRGBA=0xffff0000;d.blend=4;d.surface=Draw::ReflectWater;
    if(!rgbClose(reflected(0xff00ff00),176,112,255))return 140;
    puts("Water: pool transmission, river reflection, submerged caustics and original blend passed");
    // The vignette and gloss are fixed to the face while the display
    // texture moves. A blue cubemap is distinct from both ray targets.
    const uint32_t artwork[]={0xff404040,0xff808080};
    const uint32_t fade[]={0xff808080,0x00808080,0x80808080,0x00000000};
    const uint32_t cube[]={0xff300000,0xff300000,0xff300000,0xff300000,0xff300000,0xff300000};
    r.texture(9,{2,1},artwork,true,true);
    r.texture(10,{4,1},fade,true,true);
    r.texture(11,{3,2},cube,true,true);
    d=Draw{scene.worldToClip,scene.worldToClip,0,6};
    d.texture=9;d.opacity=10;d.specular=11;d.layers=Draw::Crt;d.environment=true;
    auto screen=[&](uint32_t color,float scroll,float mask){
        for(auto& p:v){p.u=scroll;p.v=.5f;}
        for(auto& p:layer){p.a[0]=mask;p.a[1]=.5f;}
        return reflected(color);
    };
    if(!rgbClose(screen(0xff0000ff,.25f,.125f),32,32,80))return 110;
    if(r.control(u"VULKANMENU APPLY 3 0 0 0 0 1 1")!="VKM3 OK")return 111;
    if(!rgbClose(screen(0xff0000ff,.25f,.125f),175,12,12)||
       !rgbClose(screen(0xff00ff00,.25f,.125f),12,175,12)||
       !rgbClose(screen(0xff00ff00,.75f,.125f),23,186,23))return 112;
    if(!rgbClose(screen(0xff00ff00,.25f,.375f),32,32,32)||
       !rgbClose(screen(0xff00ff00,.25f,.625f),22,104,22)||
       !rgbClose(screen(0xff00ff00,.25f,.875f),0,0,0))return 113;
    puts("CRT: panning artwork, fixed vignette, masked ray reflection and cubemap fallback passed");
    return 0;
}

// A single sloping wall is both the sole occluder and the receiver.
// The directional light should stay constant as the camera moves. Test
// odd image dimensions as well as coordinates far from the world origin.
int distanceProbe(){
    constexpr unsigned width=383,height=211;
    Options opt{};opt.rtgi=opt.rtao=true;
    Renderer r({width,height},opt);
    uint32_t paint=0xff808080;
    r.atlas({1,1},&paint);
    RayScene scene;
    scene.surfaces.lights.push_back({{.6f,0,-.8f},0,{1,1,1},.25f});
    Vertex v[6]{};
    int n=0;
    for(int q:{0,1,2,2,1,3}){
        float x=q&1?24000.f:-5000.f,y=q&2?10000.f:-12000.f;
        v[n++]={x,y,5433,0,0,0xffffffff};
        scene.level.push_back({x,y,5433,0xff808080});
    }
    std::vector<uint32_t> pixels(width*height);
    unsigned errors=0,total=0;
    for(int frame=0;frame<8;++frame){
        const float eye=4308.125f+frame*.375f;
        const float w=-.6f*eye-.8f*1337;
        scene.worldToClip={{.8f,0,.6f,.6f, 0,1.8f,0,0, -.6f,0,.8f,.8f,
                            -.8f*eye+.6f*1337,1.8f*2147,w-1,w}};
        Draw d{scene.worldToClip,scene.worldToClip,0,6};
        d.relight=true;
        d.opaqueCoverage=(frame%2)==0;
        r.frame(v,6,&d,1,false,nullptr,0,&scene);
        r.readback(pixels.data(),uint32_t(pixels.size()));
        for(unsigned y=2;y<height-2;++y)for(unsigned x=width/8;x<7*width/8;++x){
            // Expected red = 128 * (.31 + .25 * .8 * 3.7).
            unsigned red=pixels[y*width+x]&255;
            errors+=red<131||red>137;
            ++total;
        }
    }
    printf("Distance: %u/%u samples outside directional-light tolerance\n",errors,total);
    if(r.stats().queryFrames!=8||errors)return 67;
    // At 5120 UU an oblique wall seen through a scope can span several
    // pixels per D32 step. Vary both the footprint and the subpixel phase.
    // No other surface exists here, so all contact darkening is spurious.
    const auto unzoomed=scene.worldToClip;
    total=0;
    for(float zoom:{18.f,36.f,64.f})for(int frame=0;frame<4;++frame){
        auto& vp=scene.worldToClip;
        vp=unzoomed;
        for(int i=0;i<16;++i)if(i%4<2)vp.column[i]*=zoom;
        vp.column[12]+=(frame-1.5f)*72.f;
        Draw d{vp,vp,0,6};
        d.relight=true;
        d.opaqueCoverage=(frame%2)==0;
        r.frame(v,6,&d,1,false,nullptr,0,&scene);
        r.readback(pixels.data(),uint32_t(pixels.size()));
        for(unsigned y=2;y<height-2;++y)for(unsigned x=width/8;x<7*width/8;++x){
            const unsigned red=pixels[y*width+x]&255;
            errors+=red<131||red>137;
            ++total;
        }
    }
    scene.worldToClip=unzoomed;
    printf("Distance: %u/%u zoomed samples outside directional-light tolerance\n",errors,total);
    if(errors)return 242;
    // At the last camera, the centre ray hits (7383,-2147,5433). Keep its
    // lamp last, behind enough near lights to overflow the former list.
    Draw wall{scene.worldToClip,scene.worldToClip,0,6};
    wall.relight=true;
    // Two receiver passes with identical albedo. A soft pavement strip
    // 1 UU above the ground must preserve a shadow that crosses it.
    // Only the ray scene sees the blocker, not the raster camera.
    {
        Vertex paving[12];
        unsigned i=0;
        for(int q:{0,1,2,2,1,3}){
            scene.transient.push_back({q&1?18000.f:8000.f,q&2?7000.f:-11000.f,4800.f});
            paving[i]=paving[i+6]=v[i];
            paving[i+6].z-=1.f;
            // Both the diffuse and default lightmap slots sample our
            // half-grey atlas. Undo the latter for the unlit control.
            paving[i+6].lightScale=2.f;
            paving[i+6].color=q&2?0xffffffffu:0x00ffffffu;
            ++i;
        }
        Draw passes[]={wall,wall};
        passes[1].first=6;passes[1].blend=2;passes[1].zWrite=false;
        auto read=[&](unsigned count){
            r.frame(paving,12,passes,count,false,nullptr,0,&scene);
            r.readback(pixels.data(),uint32_t(pixels.size()));
        };
        read(1);
        const auto plain=pixels;
        read(2);
        unsigned lit=0,shadow=0;
        for(unsigned y=height/4;y<3*height/4;++y)for(unsigned x=width/4;x<3*width/4;++x){
            const auto p=y*width+x;
            const int red=plain[p]&255;
            if(red<60)++shadow;
            if(red>115)++lit;
            // A small height offset can move the actual boundary by a pixel.
            if(std::abs(red-int(plain[p-1]&255))>5||std::abs(red-int(plain[p+1]&255))>5)continue;
            if(std::abs(red-int(pixels[p]&255))>3)return 174;
        }
        // Confirm that the alpha ramp really contributed to the shadowed pixels.
        passes[1].relight=false;
        read(2);
        unsigned washedOut=0;
        for(size_t p=0;p<pixels.size();++p)
            washedOut+=(plain[p]&255)<60&&(pixels[p]&255)>(plain[p]&255)+20;
        printf("Distance: blended pavement, %u lit, %u in shadow, %u washed out in unlit control\n",lit,shadow,washedOut);
        if(lit<1000||shadow<1000||washedOut<1000)return 175;
        scene.transient.clear();
    }
    for(unsigned population:{1u,331u,RayMaterials::maxLights}){
        scene.surfaces.lights.assign(population-1,{{0,0,0},16,{1,0,0},1.f});
        scene.surfaces.lights.push_back({{7383,-2147,5233},600,{0,0,1},.45f});
        scene.frameLights.assign(population==1?0:64,{{10,10,10},16,{0,1,0},1.f});
        scene.surfaces.flameLights.assign(population,0);
        scene.surfaces.flameLights.back()=1;
        r.frame(v,6,&wall,1,false,nullptr,0,&scene);
        r.readback(pixels.data(),uint32_t(pixels.size()));
        auto pixel=pixels[pixels.size()/2];
        printf("Distance: last of %u static + %zu runtime lights RGB %u %u %u\n",
               population,scene.frameLights.size(),pixel&255,(pixel>>8)&255,(pixel>>16)&255);
        if(!rgbClose(pixel,40,44,151))return 116;
    }
    // Deliberately move the bin origin only. All three axes clamp to
    // either edge and the last static light must still reach the wall.
    for(float side:{-64000.f,64000.f}){
        scene.view={{1,0,0,0, 0,1,0,0, 0,0,1,0, side,-side,side,1}};
        r.frame(v,6,&wall,1,false,nullptr,0,&scene);
        r.readback(pixels.data(),uint32_t(pixels.size()));
        if(!rgbClose(pixels[pixels.size()/2],40,44,151))return 116;
    }
    scene.view={};
    // UE submits a different colour/scale when a mesh using this lamp
    // becomes visible. The same receiver must still see the level cone.
    scene.surfaces.lights={{{7383,-2147,5233},600,{0,0,1},.45f,{0,0,1,.7071f}}};
    scene.surfaces.flameLights.clear();
    scene.frameLights.clear();
    auto sampleWall=[&](){
        r.frame(v,6,&wall,1,false,nullptr,0,&scene);
        r.readback(pixels.data(),uint32_t(pixels.size()));
        return pixels[pixels.size()/2];
    };
    auto steady=sampleWall();
    scene.frameLights.push_back({{7383,-2147,5233},600,{1,0,0},1.f});
    if(!rgbClose(steady,40,44,151)||sampleWall()!=steady)return 128;
    auto& spot=scene.surfaces.lights.front();
    spot.cone[2]=-1;
    if(!rgbClose(sampleWall(),40,44,52))return 129;
    spot.cone[2]=1;
    scene.surfaces.specialLights.push_back({7384,-2147,5233});
    scene.frameLights.front().position[0]=7384;
    if(sampleWall()!=steady)return 130;
    scene.surfaces.specialLights.clear();
    if((sampleWall()&255)<100)return 131;
    scene.frameLights.clear();
    if(sampleWall()!=steady)return 130;
    puts("Distance: spotlight direction and stable colour with and without a visible mesh passed");
    // The test quad is solid. It must block even an arc immediately
    // behind it, while the same light in front can reach the receiver.
    scene.frameLights.clear();
    scene.surfaces.lights.clear();
    scene.worldToClip={{1,0,0,0, 0,1,0,0, 0,0,1,1, 0,0,-4934,-4933}};
    wall.current=wall.previous=scene.worldToClip;
    wall.relight=false;
    auto spill=[&](float depth,float radius){
        scene.health={{1,1,1,-1},{{0,0,depth,radius}}};
        r.frame(v,6,&wall,1,false,nullptr,0,&scene);
        r.readback(pixels.data(),uint32_t(pixels.size()));
        return pixels[pixels.size()/2];
    };
    auto blue=[&](float depth,float radius){return (spill(depth,radius)>>16)&255;};
    auto base=blue(0,0),nearWall=blue(510,420),blocked=blue(675,420);
    auto keg=blue(524,208),removed=blue(0,0);
    auto arcCore=blue(490,420);
    printf("Spill: base %u near wall %u behind %u in front %u keg %u removed %u\n",base,nearWall,blocked,arcCore,keg,removed);
    if(nearWall!=base||arcCore<144||arcCore>147||blocked!=base||keg<base+50||removed!=base)return 119;
    // At 50 UU both halos reach their cap. The Translocator retains
    // one fifth of the arc, with an additional fade at its red casing.
    const auto trans=blue(450,HealthLights::translocator);
    const auto casing=blue(490,HealthLights::translocator);
    if(std::abs(5*(int(trans)-int(base))-(int(arcCore)-int(base)))>4||
       casing<=base||casing>base+4||blue(675,HealthLights::translocator)!=base)return 240;
    const auto bare=spill(0,0);
    auto sparks=[&](float depth,float separation=0.f){
        auto& swarm=scene.fireflies;
        swarm.tiles[8*16+8]=1;
        swarm.bounds[0]={0,0,depth,128+separation};
        for(unsigned k=0;k<15;++k)swarm.sources[0][k]={k<7?-separation:separation,0,depth,1.f/15};
        return spill(0,0);
    };
    const auto gold=sparks(476),goldCore=sparks(500);
    // The two groups share the same bounding centre, but a receiver
    // between separated sparks must not acquire a bright central blob.
    if(!rgbClose(sparks(500,100),65,65,64)||sparks(560)!=bare)return 168;
    scene.fireflies={};
    auto green=[](uint32_t c){return int((c>>8)&255);};
    scene.fireflies.pickupTiles[8*16+8]=1;
    int full=green(spill(524,-150))-green(bare);
    for(float kind:{101.f,102.f,103.f,104.f,105.f,106.f,150.f}){
        scene.fireflies.pickupSources[0]={0,0,505,kind};
        if(spill(0,0)!=bare)return 248; // Class and centre alone have no colour.
    }
    auto& face=scene.fireflies.ammoFaces[0];
    face={{0,0,547,float(AmmoMask::Rocket)},{0,0,1,0}};
    if(spill(0,0)!=bare)return 249; // Behind the panel.
    face.normal.z=-1;
    if((spill(0,0)&255)<68)return 250;
    face.center.z=505;
    if(spill(0,0)!=bare)return 251; // Within the case.
    // A floor point just below the Shock panel is inside the old 19 UU
    // exclusion radius. It must see blue spill only on the front side.
    scene.fireflies.pickupSources[0]={0,0,505,101};
    scene.fireflies.pickupUp={0,1,0,0};
    face={{0,14,511,float(AmmoMask::Shock)},{0,0,1,10.48f}};
    const auto back=spill(0,0);
    face.normal.z=-1;
    const auto front=spill(0,0);
    if(((front>>16)&255)<((back>>16)&255)+24||green(front)<green(back)+16||
       (front&255)>(back&255)+10)return 253;
    face.center.z=500;
    if(spill(0,0)!=back)return 254;
    scene.fireflies.pickupUp={};
    scene.fireflies.pickupSources[0]={0,0,524,150};
    face={{0,0,524,float(AmmoMask::Bio)},{0,0,1,0}};
    int ammo=green(spill(0,0))-green(bare);
    scene.fireflies.pickupUp={0,0,1,0};
    int litAmmo=green(spill(0,0))-green(bare);
    if(ammo<3||ammo>6||litAmmo<ammo+12||litAmmo>ammo+17)return 241;
    // The live crate's soft overhead cone is independent of its panel
    // colour and class. A second pack outside the footprint adds no wash.
    face={};
    auto ammoSpot=[&](float x,float kind){
        scene.fireflies.pickupSources[0]={x,0,500,kind};
        return green(spill(0,0))-green(bare);
    };
    const int centerLight=ammoSpot(0,104),edgeLight=ammoSpot(24,104);
    printf("Ammo spot: centre +%d green, side +%d, no coloured panel\n",centerLight,edgeLight);
    if(centerLight<12||centerLight>17||edgeLight<5||edgeLight>10||
       ammoSpot(0,106)!=centerLight||ammoSpot(0,150)!=centerLight||
       ammoSpot(48,104)!=0||ammoSpot(48,150)!=0)return 255;
    scene.fireflies={};
    int link=green(spill(524,HealthLights::linkGun))-green(bare);
    if(std::abs(2*link-(green(spill(524,-120))-green(bare)))>2)return 153;
    auto purple=spill(524,HealthLights::damage);
    if((purple&255)<115||green(purple)>82||((purple>>16)&255)<145)return 154;
    // The damage pickup is outside the viewport. Only its last tile
    // reaches the wall. Exercise the highest bit of the last mask.
    for(auto& q:scene.fireflies.pickupSources)q={545,0,500,HealthLights::damage};
    scene.fireflies.pickupTiles[768+8*16+15]=1u<<31;
    const unsigned edge=width*(height/2)+width-3;
    if(spill(0,0)!=bare||(pixels[edge]&255)<95||((pixels[edge]>>16)&255)<115)return 235;
    scene.fireflies={};
    if(spill(0,0)!=bare||pixels[edge]!=bare)return 236;
    puts("Off-screen damage pickup lights the last screen tile and clears immediately");
    // Both endpoints are far outside the centre's lighting radius. Only
    // a continuous shaft can light the wall in the middle.
    auto shaft=[&](float depth,float tint=HealthLights::beam){
        scene.health={{1,1,1,-1},{{-.8f,0,depth,HealthLights::beam},{.8f,0,depth,tint}}};
        return sampleWall();
    };
    if(green(shaft(482))<green(bare)+70||shaft(650)!=bare)return 155;
    const auto bolt=shaft(482,HealthLights::lightning);
    if(green(bolt)<green(bare)+48||int((bolt>>16)&255)<green(bolt)+20||
       shaft(650,HealthLights::lightning)!=bare)return 180;
    printf("Pickup spill: ground ammo +%d green, Link Gun +%d, violet core and continuous beam passed\n",ammo,link);
    printf("Pickup spill: gold %u %u %u, Bio goo +%d green\n",
           gold&255,(gold>>8)&255,(gold>>16)&255,full);
    // At 24 UU the original spiral adds (92,51,8) over grey 64.
    // At the capped centre it adds (138,76,12). Retain 15% at both points.
    if(!rgbClose(gold,78,72,65)||!rgbClose(goldCore,85,75,66)||
       full<70||spill(0,0)!=bare)return 122;
    return 0;
}

// Clip sixteen consecutive rifle hits into one indexed projector batch.
// The one-texel dark core falls exactly between the former five samples
// at 8:1 horizontal compression. Check every hit on its first submission.
bool impactSeries(Renderer& r,RayScene* scene,std::vector<uint32_t>& image){
    constexpr unsigned shots=16;
    uint32_t mask[32];
    for(auto& c:mask)c=0xff808080;
    mask[16]=0xff000000;
    r.texture(117,{32,1},mask,true,true);
    Vertex v[6+shots*4]{};
    uint32_t ix[shots*6]{};
    unsigned n=0;
    for(int k:{0,1,2,2,1,3})
        v[n++]={k&1?1.f:-1.f,k&2?1.f:-1.f,.7f,0,0,0xff909090u};
    unsigned count=0;
    for(unsigned i=0;i<shots;++i){
        for(unsigned k=0;k<4;++k){
            float x=float(500+i*48+(k&1)*4);
            v[n++]={x/960.f-1.f,k&2?.05f:-.05f,.7f,float((k&1)*2),float(k&2),0xffffffffu,0,0,2};
        }
        for(unsigned k:{0,1,2,2,1,3})ix[count++]=i*4+k;
    }
    Draw strips[]={{at(0),at(0),0,6},{at(0),at(0),6,shots*4}};
    auto& stamps=strips[1];
    stamps.texture=117;stamps.zWrite=false;stamps.staticProjector=true;
    stamps.layers=Draw::Projector|Draw::ModulateDecal;stamps.blend=1;stamps.depthBias=1;
    for(unsigned i=0;i<4;++i)r.frame(v,n,strips,1,i==0,nullptr,0,scene);
    for(unsigned i=0;i<shots;++i){
        stamps.indexCount=(i+1)*6;
        r.frame(v,n,strips,2,false,ix,stamps.indexCount,scene);
        for(bool generated:{false,true}){
            if(generated&&!scene)continue;
            if(generated)r.readGenerated(image.data(),uint32_t(image.size()));
            else r.readback(image.data(),uint32_t(image.size()));
            for(unsigned k=0;k<shots;++k){
                const auto* p=image.data()+540*1920+500+k*48;
                unsigned base=p[0]&255,core=p[2]&255;
                if(base<60||((core*100<base*93)!=(k<=i))){
                    fprintf(stderr,"Impact burst %u generated=%d mark %u baseline %u core %u\n",i,generated,k,base,core);
                    return false;
                }
            }
        }
    }
    puts("Impacts: 16 indexed first-frame hits at 8:1 compression passed");
    return true;
}

int generationProbe(unsigned multiplier,bool object=false){
    // NGX discovery looks in the working directory. Allow invoking this
    // standalone probe from the source root using its bundled DLL pair.
    auto runtime=[](){
        return GetFileAttributesW(L"nvngx_dlss.dll")!=INVALID_FILE_ATTRIBUTES&&
               GetFileAttributesW(L"nvngx_dlssg.dll")!=INVALID_FILE_ATTRIBUTES;
    };
    if(!runtime()){
        wchar_t exe[4096];
        DWORD length=GetModuleFileNameW(nullptr,exe,_countof(exe));
        if(length&&length<_countof(exe)){
            while(length&&exe[length-1]!=L'\\')--length;
            exe[length]=0;
            if(length)SetCurrentDirectoryW(exe);
        }

    }
    Options opt{};opt.resolution=Quality::Quality;opt.generation=multiplier;
    Renderer r({1920,1080},opt);
    uint32_t white=0xffffffff;
    r.atlas({1,1},&white);
    RayScene scene;
    scene.view=at(0);
    scene.projection={{1,0,0,0, 0,1.77778f,0,0, 0,0,1,1, 0,0,-1,0}};
    scene.worldToClip=scene.projection;
    scene.worldToClip.column[5]*=-1;
    Vertex v[54]{};
    int n=0;
    for(int q=0;q<2;q++)for(int i:{0,1,2,2,1,3})
        v[n++]={i&1?1.f:-1.f,i&2?1.f:-1.f,.7f,0,0,q?0xff0055ffu:0xff443322u};
    // Narrow stamps move 16 pixels per tick. The second is behind a
    // four-pixel blocker, narrower than the movement between samples.
    // The third is covered by the HUD on the last tick.
    auto strip=[&](int left,int right,float depth,uint32_t color){
        for(int i:{0,1,2,2,1,3})
            v[n++]={(i&1?right:left)/960.f-1.f,(i&2?216:200)/540.f-1.f,depth,.5f,.5f,color};
    };
    strip(254,258,.3f,0xff443322u);
    for(int x:{192,256,320})strip(x,x+1,.7f,0xff000000u);
    strip(540,570,.9f,0xff00ff00u);
    // Two alpha-blended stamps share the same batch and UVQ stream.
    // Only the first passes the material's alpha test.
    strip(384,385,.7f,0xff000000u);
    strip(400,401,.7f,0x40000000u);
    for(int i=42;i<n;i++){
        v[i].u=v[i].v=1.f;v[i].lightScale=2.f;v[i].alphaRef=.5f;
    }
    std::vector<uint32_t> pixels(1920*1080);
    auto marks=[&](int x,bool hud){
        auto atX=[&](int offset){return pixels[208*1920+x+offset];};
        if((atX(0)&255)==0&&(atX(-1)&255)>8&&(atX(1)&255)>8&&(atX(64)&255)>8&&
           (atX(192)&255)==0&&(atX(208)&255)>8&&
           (hud?atX(128)==0xff00ff00u:(atX(128)&255)==0))return true;
        fprintf(stderr,"FG impact x=%d: %08x %08x %08x, occluded %08x, HUD %d %08x\n",
                x,atX(-1),atX(0),atX(1),atX(64),hud,atX(128));
        fprintf(stderr,"FG alpha impact %08x, masked %08x\n",atX(192),atX(208));
        return false;
    };
    for(unsigned i=0;i<16;++i){
        float x=.035f*i;
        const auto now=at(i/60.f),last=at((float(i)-1.f)/60.f);
        Draw b[]={{at(0),at(0),0,6},{at(x),at(x-.035f),6,6},
                  {now,last,12,6},{now,last,18,18},{now,last,42,12},{at(0),at(0),36,6}};
        b[1].current.column[0]=b[1].previous.column[0]=.2f;
        // A screen-height bar crossing a uniform background can trigger
        // FSR scene-change detection. Also measure a finite moving object.
        if(object)b[1].current.column[5]=b[1].previous.column[5]=.22f;
        b[3].layers=Draw::Projector|Draw::ModulateDecal;
        b[3].blend=1;b[3].staticProjector=true;b[3].zWrite=false;b[3].depthBias=1;
        b[4].layers=Draw::Projector;
        b[4].blend=2;b[4].staticProjector=true;b[4].zWrite=false;b[4].depthBias=1;
        b[5].ui=true;
        const bool hud=i==15;
        r.frame(v,n,b,hud?6:5,i==0,nullptr,0,&scene);
        if(i>=14){
            int current=192+16*i;
            r.readback(pixels.data(),uint32_t(pixels.size()));
            if(!marks(current,hud))return 55;
            r.readGenerated(pixels.data(),uint32_t(pixels.size()));
            if(!marks(current-16/multiplier,hud))return 56;
        }
    }
    auto st=r.stats();
    printf("Frame generation %ux: %u resolved, %u generated\n",st.generation,st.dlssFrames,st.generated);
    auto centre=[&](){
        uint32_t n=0,total=0;
        for(unsigned x=0;x<1920;x++)if((pixels[540*1920+x]&255)>160){total+=x;n++;}
        return n>260&&n<520?float(total)/n:-1.f;
    };
    r.readback(pixels.data(),uint32_t(pixels.size()));
    const float real=centre();
    r.readGenerated(pixels.data(),uint32_t(pixels.size()));
    const float between=centre();
    printf("Generated moving rectangle centre: interpolated %.2f real %.2f\n",between,real);
    if(!(real>1400&&between<real-2&&between>real-33.6f))return 33;
    // No synthetic persistence once UE2 stops submitting the projectors.
    Draw empty{at(0),at(0),0,6};
    r.frame(v,n,&empty,1,false,nullptr,0,&scene);
    for(bool generated:{false,true}){
        if(generated)r.readGenerated(pixels.data(),uint32_t(pixels.size()));
        else r.readback(pixels.data(),uint32_t(pixels.size()));
        for(unsigned x=415;x<650;++x)if((pixels[208*1920+x]&255)<8)return 58;
    }
    if(!impactSeries(r,&scene,pixels))return 68;
    puts("FG: moving one-pixel and masked impacts, occlusion, HUD order and removal passed");
    // Applying only FG must preserve the real SHOT and the SR evaluation
    // counter. The first re-enabled frame seeds FG without interpolating
    // across the gap. A rejected request must leave the active mode intact.
    auto toggle=[&](unsigned mode){
        r.readback(pixels.data(),uint32_t(pixels.size()));
        auto realImage=pixels;
        const auto previous=r.stats();
        std::u16string request=u"VULKANMENU APPLY 3 1 ";
        request+=char16_t(u'0'+mode);
        request+=previous.reflections?u" 0 0 1 2":u" 0 0 0 2";
        if(r.control(request)!="VKM3 OK")return false;
        const auto active=r.stats();
        r.readback(pixels.data(),uint32_t(pixels.size()));
        return realImage==pixels&&active.generation==mode&&!active.generated&&
               active.dlssFrames==previous.dlssFrames&&active.reflections==previous.reflections;
    };
    if(!toggle(0))return 201;
    r.frame(v,n,&empty,1,false,nullptr,0,&scene);
    if(!toggle(multiplier))return 202;
    r.frame(v,n,&empty,1,false,nullptr,0,&scene);
    if(r.stats().generated)return 203;
    r.frame(v,n,&empty,1,false,nullptr,0,&scene);
    if(r.stats().generated!=multiplier-1||
       r.control(u"VULKANMENU APPLY 3 0 2 0 0 0 2")!="VKM3 UNAVAILABLE"||
       r.stats().generation!=multiplier)return 204;
    puts("FG: toggles preserve SR and real SHOT, reset interpolation and reject invalid settings");
    return st.dlssFrames==16&&st.generation==multiplier&&st.generated>=10*(multiplier-1)?0:32;
}

// The rasterizer sees only a grey panel. The chart and the moving blocker
// exist exclusively in the ray scene behind the eye, at different depths.
int skyProbe(){
    constexpr unsigned width=64,face=RayMaterials::skyEdge*RayMaterials::skyEdge;
    Renderer r({width,width},{});
    if(!r.stats().supportsQueries)return 33;
    constexpr uint32_t white=0xffffffff,grey=0xff606060;
    r.atlas({1,1},&white);
    // Look along +X at a mirror. The only solid geometry is behind it.
    RayScene scene;
    scene.worldToClip={{0,0,1,1, 1,0,0,0, 0,1,0,0, 0,0,-1,0}};
    scene.level={{20,-4,-4,white},{20,4,-4,white},{20,0,4,white}};
    auto& m=scene.surfaces;
    m.mirrors.push_back({{-1,0,0},10,{10,-8,-8},{10,8,8}});
    Draw d{scene.worldToClip,scene.worldToClip,0,6};
    Vertex v[6]{};
    unsigned n=0;
    for(int q:{0,1,2,2,1,3})v[n++]={10,q&1?10.f:-10.f,q&2?10.f:-10.f,0,0,grey};
    std::vector<uint32_t> pixels(width*width);
    auto sample=[&](){
        r.frame(v,6,&d,1,false,nullptr,0,&scene);
        r.readback(pixels.data(),uint32_t(pixels.size()));
        auto c=pixels[(width+1)*(width/2)];
        printf("Sky centre %08x\n",c);
        return c;
    };
    m.sky.assign(6*face,white);
    std::fill_n(m.sky.begin()+face,face,0xff0000ffu); // -X
    std::fill_n(m.sky.begin()+3*face,face,0xffff0000u); // -Y
    if(!rgbClose(sample(),241,0,0))return 241;
    std::fill_n(m.sky.begin()+face,face,0xff00ff00u);
    ++m.skyRevision;
    if(!rgbClose(sample(),0,246,0))return 242;
    m.skyRotation={{0,1,0,0, -1,0,0,0, 0,0,1,0, 0,0,0,1}}; // +90 yaw takes -X to -Y.
    ++m.skyRevision;
    if(!rgbClose(sample(),0,0,251))return 243;
    m.sky.clear();
    ++scene.revision;
    if(!rgbClose(sample(),96,96,96))return 244;
    puts("Sky: live texels, yaw and map fallback passed");
    return 0;
}

int mirrorProbe(){
    constexpr int width=128;
    Renderer r({width,width},{});
    if(!r.stats().supportsQueries)return 33;
    constexpr uint32_t white=0xffffffff, grey=0xff606060, red=0xff0000ff, green=0xff00ff00, blue=0xffff0000;
    r.atlas({1,1},&white);
    RayScene scene;
    scene.worldToClip={{1,0,0,0, 0,1,0,0, 0,0,1,1, 0,0,-1,0}};
    Vertex v[12]{};
    Draw d[]={{scene.worldToClip,scene.worldToClip,0,6},{scene.worldToClip,scene.worldToClip,6,6}};
    scene.surfaces.mirrors.push_back({{0,0,-1},10,{-8,-8,10},{8,8,10}});
    scene.surfaces.texels={red,green};
    int n=0;
    for(int q:{0,1,2,2,1,3}){
        const float u=float(q&1),x=2*u-1,y=q&2?1.f:-1.f;
        v[n]={x*10,y*10,10,0,0,grey};
        v[n+6]={x,y,5,0,0,white};
        scene.level.push_back({x*32,y*32,-12,grey});
        scene.surfaces.coords.push_back({u,.5f,0x80000000u,0x10002u});
        ++n;
    }
    std::vector<uint32_t> pixels(width*width);
    auto sample=[&](unsigned batches){
        r.frame(v,12,d,batches,false,nullptr,0,&scene);
        r.readback(pixels.data(),uint32_t(pixels.size()));
    };
    auto center=[&](int x){return pixels[64*width+x];};
    auto channel=[&](int x,int c){return (center(x)>>(8*c))&255;};
    sample(1);
    if(channel(32,0)<225||channel(96,1)<225||center(5)!=grey)return 34;
    // Keep the only visible panel behind nine off-screen mirrors in the
    // upload order. Its full image must still match the single-panel case.
    const RayMirror outside{{0,0,-1},10,{90,-8,10},{106,8,10}};
    const auto single=pixels;
    scene.surfaces.mirrors.insert(scene.surfaces.mirrors.begin(),9,outside);
    ++scene.revision;
    sample(1);
    if(pixels!=single)return 176;
    puts("Mirror: panel 10 matches the single-panel image");
    for(auto request:{u"VULKANMENU APPLY 2 0 0 0 0 0",u"VULKANMENU APPLY 2 0 0 1 1 0"}){
        if(r.control(request)!="VKM2 OK"||r.stats().reflections)return 42;
        sample(1);
        printf("Disabled panel: %08x %08x\n",center(32),center(96));
        // The AO and GI hemisphere samples vary by pixel. A disabled
        // reflection must match an absent panel at every pixel exactly.
        auto disabled=pixels;
        auto panels=scene.surfaces.mirrors;
        scene.surfaces.mirrors.clear();
        sample(1);
        if(pixels!=disabled||channel(32,0)>120||channel(96,1)>120)return 43;
        scene.surfaces.mirrors=panels;
    }
    if(r.control(u"VULKANMENU APPLY 2 0 0 0 0 1")!="VKM2 OK"||!r.stats().reflections)return 44;
    sample(1);
    if(channel(32,0)<225||channel(96,1)<225)return 45;
    for(const auto& p:scene.level)scene.transient.push_back({p.x*.22f,p.y*.22f,-4,blue});
    sample(1);
    if(channel(64,2)<235||channel(32,0)<225)return 35;
    sample(2);
    if(center(64)!=white)return 36;
    // Skin sampling on a moving triangle must not borrow the BSP texture.
    for(auto& p:scene.transient)p.color=0xff808080;
    scene.skinTexels={blue,red};
    scene.liveUV.assign(scene.transient.size(),RayUV{.25f,.5f,0,0x10002u});
    ++scene.skinRevision;
    sample(1);
    if(channel(64,2)<115||channel(64,2)>132||channel(64,0)>5)return 39;
    for(auto& uv:scene.liveUV)uv.u=.75f;
    sample(1);
    if(channel(64,0)<115||channel(64,2)>5)return 40;
    scene.skinTexels[1]=green;
    ++scene.skinRevision;
    sample(1);
    if(channel(64,1)<115||channel(64,0)>5)return 41;
    // Keep an identical textured card resident. A changing foreground
    // must keep its own skin and appear/disappear without stale BLAS hits.
    const auto reference=pixels;
    // Bind the live card to identical static geometry. Its skin is a
    // temporary overlay. Removing it must restore the level tint, even
    // when the CPU cache no longer holds the old UV array.
    {
        const auto first=uint32_t(scene.level.size());
        scene.level.insert(scene.level.end(),scene.transient.begin(),scene.transient.end());
        scene.transient.clear();
        auto skin=std::make_shared<std::vector<RayUV>>(scene.liveUV);
        scene.liveUV.clear();
        for(unsigned j=0;j<skin->size();j+=3){
            (*skin)[j].shape|=0x20000000u;
            (*skin)[j+1].offset=(*skin)[j+1].shape=(*skin)[j+2].offset=0xff808080;
        }
        scene.surfaces.sections.push_back({first,6,std::move(skin)});
        scene.surfaces.sectionEnd=first+6;
        ++scene.revision;
        sample(1);
        if(pixels!=reference)return 90;
        scene.surfaces.sections[0].skin.reset();
        sample(1);
        if(channel(64,0)<120||channel(64,1)<120||channel(64,2)<120)return 91;
        scene.surfaces.sections.clear();
        scene.surfaces.sectionEnd=0;
        scene.transient.assign(scene.level.begin()+first,scene.level.end());
        scene.liveUV.assign(6,RayUV{.75f,.5f,0,0x10002u});
        scene.level.resize(first);
        ++scene.revision;
        puts("Mirror: shared static geometry, live skin and fallback passed");
    }
    scene.resident.swap(scene.transient);
    scene.residentUV.swap(scene.liveUV);
    ++scene.residentRevision;
    sample(1);
    if(pixels!=reference)return 81;
    sample(1);
    if(pixels!=reference)return 82;
    for(auto p:scene.resident)scene.transient.push_back({p.x*.5f,p.y*.5f,-2,white});
    scene.liveUV.assign(scene.transient.size(),RayUV{.25f,.5f,0,0x10002u});
    sample(1);
    if(channel(64,2)<235||channel(78,1)<115||channel(78,2)>5)return 83;
    auto occluded=pixels;
    for(auto p:scene.transient)scene.effects.push_back({p.x,p.y,-1,red});
    scene.effectUV.assign(scene.effects.size(),RayUV{0,0,2u<<24,0});
    sample(1);
    if(channel(64,0)<230||channel(64,2)>5)return 86;
    scene.effects.clear();
    scene.effectUV.clear();
    sample(1);
    if(pixels!=occluded)return 87;
    // Promote the small card without re-uploading the existing card.
    // Then trim the suffix, leaving no stale occluder in the ray scene.
    scene.residentBase=scene.residentRevision++;
    scene.residentPrefix=scene.resident.size();
    scene.resident.insert(scene.resident.end(),scene.transient.begin(),scene.transient.end());
    scene.residentUV.insert(scene.residentUV.end(),scene.liveUV.begin(),scene.liveUV.end());
    scene.transient.clear();
    scene.liveUV.clear();
    sample(1);
    if(pixels!=occluded)return 88;
    scene.residentBase=scene.residentRevision++;
    scene.resident.resize(scene.residentPrefix);
    scene.residentUV.resize(scene.residentPrefix);
    sample(1);
    if(pixels!=reference)return 89;
    scene.residentPrefix=0;
    // Sample a player tile beyond the end of a full regular atlas. The
    // resident card must also pick up its revised UVs after the SSBO grows.
    scene.skinTexels.resize(RayScene::baseSkinLimit,red);
    scene.skinTexels.resize(RayScene::baseSkinLimit+512*512,green);
    scene.residentUV.assign(scene.resident.size(),RayUV{.5f,.5f,RayScene::baseSkinLimit,512u|(512u<<16)});
    ++scene.residentRevision;
    ++scene.skinRevision;
    scene.transient.clear();
    scene.liveUV.clear();
    sample(1);
    if(pixels!=reference)return 84;
    for(auto& p:scene.resident)p.x+=64;
    ++scene.residentRevision;
    sample(1);
    if(pixels==reference)return 85;
    scene.resident.clear();
    scene.residentUV.clear();
    ++scene.residentRevision;
    puts("Mirror: resident, moving, effects, removed and rebound live triangles passed");
    std::swap(scene.surfaces.texels[0],scene.surfaces.texels[1]);
    ++scene.revision;
    sample(1);
    if(channel(32,1)<225||channel(96,0)<225||channel(64,2)>5)return 37;
    // At pixel 86 the ray hits the front mirror at x=3.52, the rear
    // mirror at x=8.77 and the blue card at x=12.27. The card lies
    // outside the camera frustum and cannot be hit on the first leg.
    // The second bounce must reach the last slot of the GPU panel array.
    scene.surfaces.mirrors.resize(15,outside);
    scene.surfaces.mirrors.push_back({{0,0,1},5,{-16,-16,-5},{16,16,-5}});
    for(int q:{0,1,2,2,1,3})
        scene.level.push_back({q&1?24.f:8.f,q&2?8.f:-8.f,5,blue});
    ++scene.revision;
    for(int limit:{1,2,1}){
        const auto request=limit==1?u"VULKANMENU APPLY 3 0 0 0 0 1 1":u"VULKANMENU APPLY 3 0 0 0 0 1 2";
        if(r.control(request)!="VKM3 OK"||!r.stats().reflections)return 55;
        sample(1);
        printf("Mirror bounce limit %d: card %08x, control %08x, outside %08x\n",
               limit,center(86),center(64),center(5));
        // Two mirror reflections each retain 98.5% of the blue channel.
        const auto intensity=channel(86,2);
        const bool correct=limit==1?intensity==0:(intensity>=246&&intensity<=248);
        if(!correct||channel(86,0)>1||channel(86,1)>1||channel(64,2)>1||center(5)!=grey)return 56;
    }
    scene.surfaces={};
    ++scene.revision;
    sample(1);
    if(center(32)!=grey||center(96)!=grey)return 38;
    puts("Mirror: off-camera textured chart, moving occluder, foreground depth and map changes passed");
    // Classic Sniper: only the local pawn is transparent to the sight.
    // The red card is beyond the old 18-unit near offset. A second, narrow
    // green actor and the blue backstop exist only in the ray scene.
    scene.level.clear();
    scene.skinTexels={white};
    ++scene.skinRevision;
    ++scene.revision;
    r.texture(91,{1,1},&red,true,true);
    d[1].ui=true;
    d[1].environment=true;
    d[1].surface=Draw::SniperLens|Draw::HalfReflection|Draw::Reflection67;
    d[1].texture=91;
    for(int k=0;k<6;++k){
        const float x=v[k+6].x,y=v[k+6].y;
        v[k+6]={x*5,y*5,5,(120.5f+96*x)/256,(129.5f+96*y)/256,white};
        scene.level.push_back({x*16,y*16,100,blue});
        scene.transient.push_back({x*4,y*4,24,red});
    }
    for(const auto& p:scene.level)scene.transient.push_back({p.x*.05f,p.y*.25f,40,green});
    scene.liveUV.assign(12,RayUV{.5f,.5f,0,0x10001u});
    auto sight=[&](bool local){
        for(int k=0;k<6;++k)scene.liveUV[k].shape=0x10001u|(local?0x800u:0u);
        sample(2);
        printf("Sniper local=%d: centre %08x, side %08x\n",int(local),center(64),center(96));
    };
    sight(true);
    // At x=96 the new field reaches world X=1.016 at Z=40, outside
    // the green card (+/-0.8). The previous zoom reached only X=0.508.
    if(channel(64,1)<100||channel(64,0)>70||channel(96,2)<100||channel(96,1)>40)return 205;
    sight(false);
    if(channel(64,0)<170||channel(64,1)>40||channel(64,2)>40)return 206;
    for(unsigned k=6;k<12;++k)scene.transient[k].x+=8;
    sight(true);
    if(channel(64,2)<100||channel(64,1)>40)return 207;
    puts("Sniper: local pose, other actor, reduced zoom and moving target passed");
    // Lighting on the blue electronic sight must not wash out the HUD.
    // Use the display's BC1 background colour and a simulated white mark.
    constexpr uint32_t backlight=0xffbd7e3b;
    r.texture(92,{1,1},&backlight,true,true);
    r.texture(93,{1,1},&white,true,true);
    d[1].surface=Draw::LightningDisplay|Draw::HalfReflection;
    d[1].texture=92;
    d[1].emissive=true;
    for(int k=0;k<6;++k){
        auto& p=v[k+6];
        p.u=(257.f+136.f*p.x/5.f)/512.f;
        p.v=(350.5f+136.f*p.y/5.f)/512.f;
    }
    sample(2);
    const auto skyBlue=center(64);
    for(unsigned k=6;k<12;++k)scene.transient[k].x-=8;
    sample(2);
    printf("Lightning: backstop %08x, actor %08x, side %08x\n",skyBlue,center(64),center(96));
    if(channel(64,1)<135||channel(64,2)<120||channel(64,0)>110||
       channel(96,2)<120||channel(96,1)>75||skyBlue!=center(96))return 239;
    d[1].texture=93;
    sample(2);
    if(center(64)!=white||center(96)!=white)return 240;
    d[1].texture=92;
    d[1].environment=false;
    d[1].surface=Draw::LightningDisplay;
    sample(2);
    if(center(64)!=center(96)||channel(64,2)<238||channel(64,1)<180)return 241;
    puts("Lightning Gun: sight tracking, tint, overlay and untraced readout passed");
    return 0;
}

// Replay UE2's masked sky and depth reset without opening a viewport.
int portalProbe(){
    constexpr Extent size{768,432};
    Renderer renderer(size,Options{});
    constexpr uint32_t white=0xffffffffu, red=0xff0000ffu, blue=0xffff0000u, green=0xff00ff00u;
    renderer.atlas({1,1},&white);
    Vertex vertices[24]{};
    auto quad=[&](uint32_t first,float left,float right,float height,float z,uint32_t color){
        const int corners[]={0,1,2,2,1,3};
        for(int i:corners)
            vertices[first++]={i&1?right:left,i&2?height:-height,z,.5f,.5f,color};
        return Draw{at(0),at(0),first-6,6};
    };
    auto wall=quad(0,-1,-1.f/3,1,.8f,red);
    wall.clearStencil=wall.clearDepth=true;
    wall.stencilClear=255;wall.depth=1;
    auto mask=quad(6,-1,1,1,1,white);
    mask.blend=7;mask.compare=7;mask.stencilRef=254;mask.stencilWrite=1;
    mask.passOp=2;mask.zTest=true;mask.zWrite=false;
    auto skyTest=[](Draw& draw){
        draw.compare=5;draw.stencilMask=1;draw.stencilRef=1;
        draw.passOp=6;draw.stencilWrite=0;
    };
    auto reset=mask;
    skyTest(reset);reset.zTest=false;reset.zWrite=true;
    auto sky=quad(12,-1,1,1,.2f,blue);
    skyTest(sky);
    auto object=quad(18,-.25f,.25f,.5f,.75f,green);
    // Exercise local indices with nonzero base vertex and index offset.
    constexpr uint32_t ix[]={0,0,0,0,1,2,2,1,3};
    vertices[21]=vertices[23];
    object.count=4;object.firstIndex=3;object.indexCount=6;
    const Draw batches[]={wall,mask,reset,sky,reset,object};
    std::vector<uint32_t> pixels(size.width*size.height);
    for(unsigned pass=0;pass<2;++pass){
        renderer.frame(vertices,22,batches,pass?6:4,true,pass?ix:nullptr,pass?9:0);
        renderer.readback(pixels.data(),uint32_t(pixels.size()));
        for(unsigned y=0;y<size.height;++y)for(unsigned x=0;x<size.width;++x){
            const bool center=x>=size.width*3/8 && x<size.width*5/8 &&
                              y>=size.height/4 && y<size.height*3/4;
            const auto expected=x<size.width/3?red:pass&&center?green:blue;
            const auto actual=pixels[y*size.width+x];
            if((actual^expected)&0xffffffu){
                fprintf(stderr,"Portal pass %u at %u,%u: expected %08x, got %08x\n",pass+1,x,y,expected,actual);
                return 20;
            }
        }
    }
    puts("Portal: sky stencil and masked depth reset passed");
    return 0;
}

// A decal just behind a planar receiver must pass with the UE2 depth
// bias. Vary Q across the quad so division before interpolation fails.
int projectorProbe(){
    constexpr Extent size{320,180};
    Renderer renderer(size,Options{});
    const uint32_t white=0xffffffffu;
    renderer.atlas({1,1},&white);
    const uint32_t gradient[]={0xffffffffu,0x00ffffffu};
    renderer.texture(5,{2,1},gradient,true,true);
    Vertex v[12]{};
    const int corners[]={0,1,2,2,1,3};
    for(int i=0;i<6;++i){
        const float u=float(corners[i]&1),t=float(corners[i]>>1);
        v[i]={2*u-1,2*t-1,.5f,u,t,white};
        const float q=1+2*u;
        // Projected UV hits the right clip boundary at u=.5.
        v[6+i]={2*u-1,2*t-1,.5000001f,4*u,t*q,0xff404040u,t,.5f,q};
    }
    Draw draws[]={{at(0),at(0),0,6},{at(0),at(0),6,6}};
    auto& decal=draws[1];
    decal.zWrite=false;decal.blend=1;
    decal.layers=Draw::Projector|Draw::ModulateDecal;
    decal.lightmap=5;
    std::vector<uint32_t> pixels(size.width*size.height);
    for(int pass=0;pass<3;++pass){
        if(pass==1)decal.depthBias=8.f;
        if(pass==2)for(int i=6;i<12;++i)v[i].lightScale=-1;
        renderer.frame(v,12,draws,2,true);
        renderer.readback(pixels.data(),uint32_t(pixels.size()));
        for(int y:{20,160})for(int x:{110,200}){
            int red=pixels[y*size.width+x]&255;
            bool marked=pass==1 && y==20 && x==110;
            if(marked?(red<126||red>130):red<253){
                fprintf(stderr,"Decal pass %d at %d,%d: red=%d\n",pass,x,y,red);
                return 21;
            }
        }
    }
    // ShadowBitmapMaterial ping-pongs a silhouette through a second
    // target. A missing clear turns the entire projector footprint black.
    // A reordered copy reads an old or empty silhouette.
    renderer.target(6,{128,128});
    renderer.target(7,{128,128});
    Draw clear{};
    clear.target=6;clear.clearColor=true;clear.clearRGBA=0xff808080;
    clear.clearDepth=true;
    Draw silhouette{at(0),at(0),6,6};silhouette.target=6;
    Draw copy=draws[0];copy.texture=6;copy.target=7;
    Draw reset=clear;reset.clearRGBA=0xff000000;
    Draw resolve=draws[0];resolve.texture=7;resolve.target=6;
    Draw shadow=draws[0];shadow.texture=6;shadow.zWrite=false;
    shadow.blend=1;shadow.layers=Draw::Projector|Draw::ModulateDecal;
    for(int pass=0;pass<2;++pass){
        for(int i=0;i<6;++i)
            v[6+i]={v[i].x*.24f+(pass?.5f:-.5f),v[i].y*.5f,.5f,0,0,0xff303030};
        const Draw batches[]={clear,silhouette,copy,reset,resolve,draws[0],shadow};
        renderer.frame(v,12,batches,7,true);
        renderer.readback(pixels.data(),uint32_t(pixels.size()));
        for(int x:{20,80,160,240,300}){
            int red=pixels[90*size.width+x]&255;
            if(x==(pass?240:80)?(red<94||red>98):red<253){
                fprintf(stderr,"Shadow pass %d at %d: red=%d\n",pass,x,red);
                return 22;
            }
        }
    }
    puts("Projector: homogeneous UVs, clipping, fade, depth bias and ordered shadow targets passed");
    return 0;
}

// Exercise the exact pass boundaries that a static screenshot can hide.
// The one-pixel lines must stay put through every DLSS jitter phase.
int overlayProbe(){
    constexpr Extent size{1920,1080};
    Options opts{};opts.resolution=Quality::Balanced;
    Renderer r(size,opts);
    constexpr uint32_t white=0xffffffff,grey=0xff909090,blue=0xffff0000,green=0xff00ff00;
    r.atlas({1,1},&white);
    std::vector<uint32_t> pixels(size.width*size.height);
    Vertex v[24]{};
    auto quad=[&](unsigned first,int left,int right,float depth,uint32_t color,float slope=0.f){
        for(int i:{0,1,2,2,1,3}){
            float x=2.f*(i&1?right:left)/size.width-1.f;
            v[first++]={x,i&2?1.f:-1.f,depth+slope*x,.5f,.5f,color};
        }
    };
    auto sample=[&](Draw* b,unsigned n){
        r.frame(v,24,b,n);
        r.readback(pixels.data(),uint32_t(pixels.size()));
    };
    auto atX=[&](int x){return pixels[540*size.width+x];};
    auto menuQuads=[&](){
        quad(0,0,size.width,.8f,grey);
        quad(6,0,size.width,.6f,blue);
        quad(12,945,946,.4f,green);
    };
    menuQuads();
    Draw menu[]={{at(0),at(0),0,6},{at(0),at(0),6,6},{at(0),at(0),12,6}};
    menu[0].ui=menu[2].ui=true;
    menu[1].x=800;menu[1].y=460;menu[1].w=320;menu[1].h=160;
    for(unsigned i=0;i<4;++i){
        sample(menu,3);
        if(atX(799)!=grey||atX(800)!=blue||atX(944)!=blue||atX(945)!=green||atX(946)!=blue||
           atX(1119)!=blue||atX(1120)!=grey||r.stats().dlssFrames)return 51;
    }
    quad(0,0,size.width,.65f,grey,.1f);
    quad(6,960,size.width,.4f,grey);
    quad(12,822,823,.65f,0xff000000,.1f);
    quad(18,1223,1224,.65f,0xff000000,.1f);
    Draw scene[]={{at(0),at(0),0,6},{at(0),at(0),6,6},{at(0),at(0),12,12}};
    auto& decal=scene[2];
    decal.layers=Draw::Projector|Draw::ModulateDecal;
    decal.blend=1;decal.staticProjector=true;decal.zWrite=false;decal.depthBias=1;
    for(unsigned i=0;i<24;++i){
        sample(scene,3);
        if((atX(822)&255)!=0||(atX(821)&255)<90||(atX(823)&255)<90||(atX(1223)&255)<90){
            fprintf(stderr,"Impact mask frame %u: %08x %08x %08x, occluded %08x\n",
                    i,atX(821),atX(822),atX(823),atX(1223));
            return 52;
        }
    }
    menuQuads();
    sample(menu,3);
    if(atX(945)!=green||atX(799)!=grey||r.stats().dlssFrames!=24)return 53;
    quad(18,0,size.width,.8f,white);
    Draw inGame[]={{at(0),at(0),18,6},menu[0],menu[1],menu[2]};
    sample(inGame,4);
    if(atX(945)!=green||atX(944)!=blue||atX(799)!=grey||r.stats().dlssFrames!=25)return 54;
    // A shadow may use exactly the same stream layout as an impact. Its
    // black render target must modulate the wall before translucent glass.
    r.target(77,{8,8});
    quad(0,0,size.width,.65f,grey);
    quad(6,0,size.width,.65f,white);
    quad(12,0,size.width,.4f,0xcc00ff00u);
    Draw cast[]={{},scene[0],decal,{at(0),at(0),12,6}};
    cast[0].target=77;cast[0].clearColor=true;cast[0].clearRGBA=0xff000000u;
    cast[2].first=6;cast[2].count=6;cast[2].texture=77;
    cast[3].blend=2;cast[3].zWrite=false;
    r.frame(v,24,cast,4,true);
    r.readback(pixels.data(),uint32_t(pixels.size()));
    if(((atX(960)>>8)&255)<128||(atX(960)&255)>14)return 57;
    // At reduced resolution a single stray depth sample can cut an
    // intermittent hole in a mark. A wider occluder equally close to the
    // receiver must remain effective throughout the jitter sequence.
    quad(0,0,size.width,.65f,grey,.004f);
    quad(6,822,823,.64996f,grey,.004f);
    for(int i=6;i<12;i++)v[i].y=(1.f+v[i].y)/1080.f;
    quad(12,1215,1232,.64996f,grey,.004f);
    quad(18,815,1232,.65f,0xff000000,.004f);
    Draw nearPlane[]={scene[0],scene[1],decal};
    nearPlane[1].count=12;
    nearPlane[2].first=18;nearPlane[2].count=6;
    for(int i=0;i<24;i++){
        sample(nearPlane,3);
        if((atX(822)&255)!=0||(atX(1223)&255)<90){
            fprintf(stderr,"Near-plane mask frame %d: isolated %08x, occluded %08x\n",
                    i,atX(822),atX(1223));
            return 59;
        }
    }
    // A one-texel dark core falls between adjacent pixel centres under
    // 4:1 minification. A single bilinear sample misses it entirely.
    uint32_t pattern[16];
    for(auto& c:pattern)c=0xff808080;
    pattern[4]=0xff000000;
    r.texture(99,{16,1},pattern,true,true);
    quad(18,800,804,.65f,white,.004f);
    for(int i=18;i<24;i++){
        v[i].u=v[i].x<(-158.f/960.f)?0.f:2.f;
        v[i].v=1.f;v[i].lightScale=2.f;
    }
    Draw fine[]={scene[0],nearPlane[2]};
    fine[1].texture=99;
    sample(fine,2);
    if((atX(803)&255)<90||(atX(801)&255)*10>=(atX(803)&255)*9)return 60;
    if(!impactSeries(r,nullptr,pixels))return 68;
    puts("Balanced: native menu, single-pixel projectors, slope, occlusion and shadow order passed");
    return 0;
}

int main(int argc,char** argv){
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    SetPriorityClass(GetCurrentProcess(),BELOW_NORMAL_PRIORITY_CLASS);
    try{
        Options opts{};
        const char* name=argc>1?argv[1]:"Off";
        if(!strcmp(name,"Projector"))return argc==2?projectorProbe():2;
        if(!strcmp(name,"Overlay"))return argc==2?overlayProbe():2;
        if(!strcmp(name,"Portal"))return argc==2?portalProbe():2;
        if(!strcmp(name,"Mips"))return argc==2?mipProbe():2;
        if(!strcmp(name,"Surfaces"))return argc==2?surfaceProbe():2;
        if(!strcmp(name,"World"))return argc==2?worldProbe():2;
        if(!strcmp(name,"Sky"))return argc==2?skyProbe():2;
        if(!strcmp(name,"Strip"))return argc==2?stripProbe():2;
        if(!strcmp(name,"Distance"))return argc==2?distanceProbe():2;
        if(!strcmp(name,"Mirror"))return argc==2?mirrorProbe():2;
        if(!strcmp(name,"FGObject"))return argc==2?generationProbe(2,true):2;
        if(!strcmp(name,"FG2"))return argc==2?generationProbe(2):2;
        if(!strcmp(name,"FG4"))return argc==2?generationProbe(4):2;
        if(!strcmp(name,"Quality"))opts.resolution=Quality::Quality;
        else if(!strcmp(name,"Balanced"))opts.resolution=Quality::Balanced;
        else if(!strcmp(name,"Performance"))opts.resolution=Quality::Performance;
        else if(!strcmp(name,"DLAA"))opts.resolution=Quality::DLAA;
        else if(strcmp(name,"Off"))return 2;
        const bool recovery=argc==5&&!strcmp(argv[4],"Restore");
        if(argc>4&&!recovery)return 2;
        if(argc>2&&strcmp(argv[2],"Plain"))opts.rtgi=opts.rtao=true;
        const Extent dims{1280,720};
        HWND hwnd=nullptr;
        if(argc>3){
            if(!inactiveDesktop(argv[3]))return 11;
            hwnd=CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,L"STATIC",L"vk",WS_POPUP,
                0,0,dims.width,dims.height,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
            if(!hwnd)return 12;
            if(recovery){ShowWindow(hwnd,SW_SHOWNOACTIVATE);pump();}
        }
        Renderer renderer(dims,opts,hwnd);
        std::vector<uint32_t> tex(32*32);
        for(int i=0;i<32*32;++i)tex[i]=((i/4)^(i/128))&1?0xffaeaeae:0xfffefefe;
        renderer.atlas({32,32},tex.data());
        Vertex v[12]{};
        auto rect=[&](int offset,float w,float h,float z,uint32_t color){
            int corners[]={0,1,2,2,1,3};
            for(auto n:corners){
                float x=n&1,y=(n>>1);
                v[offset++]={w*(2*x-1),h*(2*y-1),z,4*x,3*y,color};
            }
        };
        rect(0,1,1,.96f,0xffdb8151);
        rect(6,.12f,.33f,.88f,0xff3163f8);
        // A missing texture would fall back to the grey atlas, losing all blue pixels.
        // Upload exactly once, before the first frame and all HWND transitions.
        if(recovery){
            const uint32_t blue[]={0xffff3000u,0xfffa3100u,0xffee2100u,0xffde3100u};
            renderer.texture(9,{2,2},blue,false,false);
            for(int i=0;i<6;++i)v[i].color=0xffffffffu;
        }
        std::vector<uint32_t> pixels(dims.width*dims.height);
        auto draw=[&](float x,float previous,bool cut){
            Draw batches[]={{at(x),at(previous),6,6},{at(0),at(0),0,6}};
            if(recovery)batches[1].texture=9;
            renderer.frame(v,12,batches,2,cut);
        };
        auto checkImage=[&](float x){
            renderer.readback(pixels.data(),uint32_t(pixels.size()));
            int red=0;double sum=0;int blue=0;
            for(size_t p=0;p<pixels.size();++p){
                auto c=pixels[p];int r=c&255,b=(c>>16)&255;
                if(r>b+60){++red;sum+=p%dims.width;}
                if(b>r+40)++blue;
            }
            double expected=(1+x)*dims.width/2;
            if(red<20000||blue<600000||sum/red<expected-8||sum/red>expected+8)
                throw std::runtime_error("Wrong motion, color coverage or occlusion");
        };
        for(int i=0;i<40;++i){
            auto pos=[](int f){return -.5f+float(f)/39.f;};
            draw(pos(i),pos(i-1),i==0);
            if(i==0||i==39)checkImage(pos(i));
        }
        auto s=renderer.stats();
        printf("%s %ux%u -> %ux%u: %u frames, %u temporal evaluations, %u lighting, ray queries %d\n",
            name,s.render.width,s.render.height,s.output.width,s.output.height,s.frames,s.dlssFrames,s.lightFrames,s.rayQueries);
        if(opts.resolution!=Quality::Off && s.dlssFrames!=40)return 3;
        if(opts.rt()&&(!s.rayQueries||s.lightFrames!=40))return 4;
        if(hwnd&&s.presents!=40)return 17;
        if(hwnd)puts("40 native Vulkan presents complete");
        if(recovery){
            const auto settings=renderer.control(u"VULKANMENU STATUS 1");
            auto stage=[&](int w,int h,float x,bool resized){
                if(!inactiveDesktop(argv[3]))throw std::runtime_error("Lost desktop isolation");
                const auto before=renderer.stats();
                if(resized&&!SetWindowPos(hwnd,nullptr,0,0,w,h,
                       SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOZORDER|SWP_NOOWNERZORDER))
                    throw std::runtime_error("SetWindowPos failed");
                pump();
                RECT client{};
                if(IsIconic(hwnd)||!GetClientRect(hwnd,&client)||client.right!=w||client.bottom!=h)
                    throw std::runtime_error("Unexpected client extent");
                // Allow a transient skip on the first frame. Require sustained
                // successful presents and fresh scene content after recovery.
                for(int i=0;i<8;++i){pump();draw(x,x,i==0);}
                const auto now=renderer.stats();
                if(now.presents<before.presents+6 || now.frames<before.frames+6)
                    throw std::runtime_error("Presentation stalled after window transition");
                if(resized&&now.swapchainBuilds<=before.swapchainBuilds)
                    throw std::runtime_error("No new swapchain at new client size");
                if(now.output.width!=dims.width||now.output.height!=dims.height||
                   now.render.width!=s.render.width||now.render.height!=s.render.height||
                   renderer.control(u"VULKANMENU STATUS 1")!=settings)
                    throw std::runtime_error("Logical resolution or settings changed");
                if((opts.resolution!=Quality::Off && now.dlssFrames<before.dlssFrames+6)||
                   (opts.rt() && (!now.rayQueries||now.lightFrames<before.lightFrames+6)))
                    throw std::runtime_error("Effects did not resume");
                checkImage(x);
            };
            stage(960,540,-.43f,true);
            if(!inactiveDesktop(argv[3]))return 11;
            ShowWindow(hwnd,SW_SHOWMINNOACTIVE);
            pump();
            if(!IsIconic(hwnd))return 18;
            // While minimized the backend may either skip or render offscreen.
            for(int i=0;i<3;++i){pump();draw(.32f,.32f,i==0);}
            if(!inactiveDesktop(argv[3]))return 11;
            ShowWindow(hwnd,SW_SHOWNOACTIVATE);
            stage(960,540,.18f,false);
            stage(1024,640,-.25f,true);
            stage(1280,720,.44f,true);
            ShowWindow(hwnd,SW_HIDE);
            pump();
            if(renderer.stats().swapchainBuilds<4)return 19;
            return 0;
        }
        if(opts.resolution==Quality::Quality){
            auto status=renderer.control(u"VULKANMENU STATUS 1");
            printf("Active device: %s\n",status.c_str());
            unsigned features=0;
            if(sscanf(status.c_str(),"VKM1 %*u %u",&features)!=1||
               renderer.control(u"VULKANMENU APPLY 1 0 2 1 1")!="VKM1 UNAVAILABLE"||
               renderer.control(u"VULKANMENU APPLY 1 0 4 1 1")!="VKM1 UNAVAILABLE")return 13;
            if(!(features&64u)&&renderer.control(u"VULKANMENU APPLY 1 1 4 1 1")!="VKM1 UNAVAILABLE")return 13;
            const Draw batch[]={{at(0),at(0),0,6}};
            for(auto request:{u"VULKANMENU APPLY 1 0 0 0 0",u"VULKANMENU APPLY 1 2 0 1 1",
                              u"VULKANMENU APPLY 1 5 0 1 0",u"VULKANMENU APPLY 1 1 0 0 1"}){
                if(renderer.control(request)!="VKM1 OK")return 14;
                renderer.frame(v,12,batch,1,true);
                auto current=renderer.control(u"VULKANMENU STATUS 1");
                std::u16string wanted(request);
                std::string suffix;
                for(size_t j=wanted.size()-7;j<wanted.size();++j)suffix.push_back(static_cast<char>(wanted[j]));
                if(current.size()<7||current.substr(current.size()-7)!=suffix)return 15;
                printf("Switched: %s\n",current.c_str());
            }
        }
        if(GetModuleHandleW(L"d3d11.dll")||GetModuleHandleW(L"d3d9.dll"))return 16;
        return 0;
    } catch(const std::exception& e){fprintf(stderr,"Probe: %s\n",e.what());return 1;}
}
