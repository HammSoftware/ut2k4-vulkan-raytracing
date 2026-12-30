// Standalone CPU checks against the actual UrGLDrv bridge declarations.
#include "gl_backend.h"
#include "../../Renderer.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>
#include <cstdio>

namespace urgl {
struct GeoVertex {
    float x=0, y=0, z=0;
    std::uint32_t color=0xffffffffu;
    float uv[8][2]{};
    float normal[3]{};
    float q=1;
};
static std::vector<std::uint8_t> buffers[4];
static std::vector<GeoVertex> captured;
static std::vector<std::uint32_t> remap;
static unsigned submissions;
static bool hasColor, secondary;
static const std::vector<std::uint8_t>* dataFor(UrGLBackend&, GLuint h) {
    return h > 0 && h < 4 ? &buffers[h] : nullptr;
}
static void writeTriangles(UrGLBackend&, const GeoVertex* v, std::size_t n, bool col, bool uv1,
                           const std::uint32_t* indices=nullptr, std::size_t indexCount=0) {
    ++submissions;
    remap.clear();
    assert((indices!=nullptr)==(indexCount!=0));
    if(indices) {
        remap.assign(indices,indices+indexCount);
        for(auto ix:remap)assert(ix<n);
    }
    captured.assign(v, v+n);
    hasColor=col;
    secondary=uv1;
}
#include "../ViewHistory.inl"
#include "../Decode.inl"
#include "../Surface.inl"
#include "../Projector.inl"
template<class F>
void preparedList(UrGLBackend&,const uint8_t*,size_t,int,bool,bool,F decode,size_t=0,size_t=size_t(-1)){decode();}
static bool variableTerrain(UrGLBackend&){return true;}
static bool variableCutouts(UrGLBackend&){return false;}
struct ModelInput { std::vector<GeoVertex> vertices; std::vector<uint32_t> indices; };
#include "../Geometry.inl"
}

using namespace urgl;
template<typename T> static void push(std::vector<std::uint8_t>& dest, T value) {
    const auto* p = reinterpret_cast<const std::uint8_t*>(&value);
    dest.insert(dest.end(), p, p+sizeof(T));
}
static void check(std::initializer_list<int> want) {
    assert(captured.size()==want.size());
    std::size_t i=0;
    for (int x : want) assert(captured[i++].x==x);
    captured.clear();
}

// Two UE2 camera passes share the backbuffer and FOV. A world-space
// translation must move the world only. Turning must still move the sky.
static void checkViewHistory() {
    ViewHistory history;
    RenderState state;
    state.viewport={0,0,3840,2160};
    state.proj.m[5]=16.f/9.f;
    state.proj.m[11]=1;
    state.proj.m[14]=-1;
    state.proj.m[15]=0;
    auto pose=[](float x, float cosine=1, float sine=0) {
        auto m=Mat4::Identity();
        m.m[0]=m.m[10]=cosine;
        m.m[2]=sine;
        m.m[8]=-sine;
        m.m[12]=-x*cosine;
        m.m[14]=-x*sine;
        return m;
    };
    auto sample=[&](Mat4 view, bool foreground=false) {
        state.view=view;
        return history.previous(state,Mat4::Multiply(view,state.proj),foreground);
    };
    auto pixel=[](const Mat4& vp,float x,float z) {
        return 1920.f*(x*vp.m[0]+z*vp.m[8]+vp.m[12])/(x*vp.m[3]+z*vp.m[11]+vp.m[15]);
    };
    const auto sky=pose(24000);
    history.begin();
    assert(!sample(pose(1000)) && !sample(sky) && history.cameraCut());
    history.commit();
    history.begin();
    const auto* oldSky=sample(sky);
    assert(oldSky && !history.cameraCut() && pixel(*oldSky,24000,300)==0);
    const auto* world=sample(pose(1010));
    assert(world && std::abs(pixel(*world,1010,300)-64.f)<.001f);
    assert(sample(sky)==oldSky && sample(pose(1010))==world);
    // The stencil reset and HUD are screen-space quads. They must not
    // replace the last perspective view or consume a history slot.
    state.proj.m[15]=1;
    assert(!sample(Mat4::Identity()));
    state.proj.m[15]=0;
    assert(sample(sky)==oldSky);
    state.renderTargetCacheId=32;
    assert(!sample(sky));
    state.renderTargetCacheId=0;
    state.offscreenTarget=true;
    assert(!sample(sky));
    state.offscreenTarget=false;
    assert(!sample(pose(1010),true));
    state.viewport.w=640;
    assert(!sample(sky));
    state.viewport.w=3840;
    history.commit();
    history.begin();
    const auto turned=pose(24000,.8f,.6f);
    assert(sample(pose(1015,.8f,.6f)));
    const auto* beforeTurn=sample(turned);
    assert(beforeTurn && pixel(*beforeTurn,24000,300)==0);
    assert(std::abs(pixel(Mat4::Multiply(turned,state.proj),24000,300)+1440.f)<.01f);
    history.commit();
    history.begin();
    assert(sample(pose(1020)));
    history.commit(); // Sky not visible in this frame.
    history.begin();
    assert(!sample(sky) && sample(pose(1021)) && !history.cameraCut());
    history.commit();
    history.begin();
    assert(!sample(pose(-5000)) && history.cameraCut());
    history.commit();
    history.begin();
    assert(!sample(pose(-5000,-1)) && history.cameraCut());
    state.proj.m[0]=4.f;
    assert(!sample(pose(-5000)) && history.cameraCut());
    state.proj.m[0]=1.f;
    // A pathological number of nested views must degrade to neutral motion,
    // without replacing the earlier camera or aliasing a stale projection.
    assert(sample(pose(-5000)));
    for (int i=0; i<32; ++i) assert(!sample(pose(1000.f*i)));
    assert(history.index()==-1 && sample(pose(-5000)));
    std::puts("Sky camera translation, rotation, viewport, cuts and re-entry passed");
}

static void checkMips() {
    // A non-square chain includes partial DXT blocks and a 1-pixel axis.
    TextureUploadDesc d{};
    d.format=TexFormat::DXT1;
    d.numMips=3;
    const uint8_t red[8]={0,248},green[8]={224,7},blue[8]={31,0};
    d.mips[0][0]={red,sizeof(red),4,2};
    d.mips[0][1]={green,sizeof(green),2,1};
    d.mips[0][2]={blue,sizeof(blue),1,1};
    std::vector<uint32_t> pixels;
    int w,h;
    assert(decodeRGBA(d,pixels,w,h) && w==4 && h==2 && pixels.size()==8);
    assert(decodeRGBA(d,pixels,w,h,true) && w==4 && h==2 && pixels.size()==11);
    assert(pixels[7]==0xff0000ff && pixels[8]==0xff00ff00 && pixels[10]==0xffff0000);
    d.mips[0][1].size=7;
    assert(decodeRGBA(d,pixels,w,h,true) && pixels.size()==8);
    d.mips[0][1]={green,sizeof(green),1,1};
    assert(decodeRGBA(d,pixels,w,h,true) && pixels.size()==8);
    d.mips[0][0].size=7;
    assert(!decodeRGBA(d,pixels,w,h,true) && pixels.empty());
    puts("Texture mip decoding, cropped DXT1 blocks and incomplete chains passed");
}

static void checkPackedBC() {
    TextureUploadDesc d{};
    d.format=TexFormat::DXT1;
    d.width=10;d.height=6;d.numMips=4;
    // The engine dropped the authored top mip. The remaining 5x3
    // level has an unaligned base, spare bytes and a cropped right edge.
    uint8_t bytes[19]{},middle[8]={0,248},last[8]={31,0};
    auto* first=bytes+1;
    first[0]=1;first[4]=255; // Four-colour mode, selector 3 is opaque.
    first[12]=12; // Three-colour mode, transparent only beyond x=4.
    d.mips[0][0]={first,18,5,3};
    d.mips[0][1]={middle,8,2,1};
    d.mips[0][2]=d.mips[0][3]={last,8,1,1};
    std::vector<uint32_t> blocks,rgba;
    unsigned levels=0;
    bool opaque=false;
    auto pack=[&](){return texdecode::packBC(d,blocks,opaque,levels);};
    assert(pack()&&opaque&&levels==3&&blocks.size()==8);
    assert(!std::memcmp(blocks.data(),first,16)&&!std::memcmp(blocks.data()+4,middle,8)&&
           !std::memcmp(blocks.data()+6,last,8));
    first[14]=3; // A valid transparent texel in the last row.
    assert(pack()&&!opaque);
    first[14]=0;
    last[0]=0;last[4]=3;
    assert(pack()&&!opaque); // Only the final 1x1 has alpha.
    d.mips[0][2].size=7;
    assert(pack()&&opaque&&levels==2&&blocks.size()==6);
    auto reject=[&](){assert(!pack()&&!opaque&&!levels&&blocks.empty());};
    d.mips[0][1].width=1;reject();
    d.mips[0][1]={nullptr,8,2,1};reject();
    d.mips[0][1]={middle,8,2,1};
    d.mips[0][0].size=15;reject();
    d.mips[0][0].size=16;
    d.numMips=1;reject();
    d.numMips=2;d.isCubemap=true;reject();
    d.isCubemap=false;d.format=TexFormat::BC4;reject();
    d.format=TexFormat::RGBA8;reject();
    // Each alpha selector, including those crossing a 32-bit boundary,
    // must agree with the ordinary RGBA path. Widths here are implicit.
    d.width=d.height=4;
    uint64_t top[2]{},tail[2]={~0ull,0};
    d.mips[0][0]={top,16};
    d.mips[0][1]={tail,16};
    auto compare=[&](){
        int w,h;
        assert(pack()&&levels==2&&blocks.size()==8);
        assert(decodeRGBA(d,rgba,w,h,true)&&rgba.size()==20);
        assert(opaque==std::all_of(rgba.begin(),rgba.end(),[](auto p){return (p>>24)==255;}));
    };
    d.format=TexFormat::DXT3;
    top[0]=~0ull;compare();
    for(unsigned i=0;i<16;++i){top[0]=~(1ull<<(i*4));compare();}
    d.format=TexFormat::DXT5;
    for(unsigned endpoints:{0x00ffu,0xfeffu,0xff00u,0xffffu,0xfefeu,0x0102u,0x0201u}){
        const auto fill=(endpoints&255)>(endpoints>>8)?0ull:0xffffffffffff0000ull;
        for(unsigned i=0;i<16;++i)for(uint64_t selector=0;selector<8;++selector){
            const auto shift=16+i*3;
            top[0]=endpoints|(fill&~(7ull<<shift))|(selector<<shift);
            compare();
        }
    }
    puts("Native BC1/2/3 mip packing, cropped opacity, selector parity and malformed chains passed");
}

static void checkProjector() {
    // A real Float3 texture channel must retain the third value instead
    // of silently falling back to the implicit homogeneous coordinate 1.
    geometry::Bytes data;
    for(float f:{.5f,1.5f,2.f})push(data,f);
    StreamBinding binding{};
    binding.stride=12;
    binding.attribCount=1;
    binding.attribs[0]={4,1,0};
    geometry::Input input;
    assert(input.bind(binding,&data));
    GeoVertex v{};
    input.read(v,0);
    assert(v.uv[0][0]==.5f && v.uv[0][1]==1.5f && v.q==2);
    RenderState state;
    auto& material=state.material;
    material.mode=MaterialMode::Projector;
    material.blendMode=BlendMode::Modulate;
    auto& base=material.stages[0];
    base.projected=true;
    utvk::Draw draw{};
    utvk::Vertex dst{};
    ProjectorLayer fixed(state,draw);
    fixed.map(v,dst);
    assert(draw.layers==(utvk::Draw::Projector|utvk::Draw::ModulateDecal));
    assert(dst.u==.5f && dst.v==1.5f && dst.lightScale==2 && !draw.lightmap);
    assert(draw.depthBias>0);
    base.coordSource=12;
    state.model.m[12]=10;
    state.zBias=5;
    base.texMatrix.m[0]=.5f;
    base.texMatrix.m[13]=-3;
    auto& gradient=material.stages[1];
    gradient.isValid=true;
    gradient.texCacheId=81;
    gradient.texMatrix.m[0]=.0625f;
    v.x=2;v.y=4;v.z=8;
    draw={};
    ProjectorLayer dynamic(state,draw);
    dynamic.map(v,dst);
    assert(draw.depthBias==5 && draw.lightmap==81);
    assert(dst.u==6 && dst.v==1 && dst.lightScale==8 && dst.lu==.75f);
    puts("Projector CPU checks passed");
}

static void checkLightmapBlend(){
    // cf_tex02.BlueRightAsteroidLM = FaceLM00 * FaceTeroidFloor.
    // Dirt and sand use mesh UV, FaceAM and the lightmap are scaled.
    using utvk::Draw;
    RenderState state;
    auto& m=state.material;
    m.mode=MaterialMode::Combiner;
    m.numCombineNodes=2;
    m.combinerExprRef=kExprNodeBase+1;
    auto& blend=m.combineNodes[0];
    blend.op=CombineOp::AlphaBlendWithMask;blend.arg1=2;blend.arg2=1;
    blend.mask=3;blend.invertMask=true;
    auto& product=m.combineNodes[1];
    product.op=CombineOp::Multiply;product.alphaOp=AlphaOp::Multiply;
    product.arg1=0;product.arg2=kExprNodeBase;
    for(unsigned i=0;i<4;i++){
        auto& t=m.stages[i];
        t.isValid=true;t.texCacheId=i+10;t.texCoordCount=2;
        t.texMatrix=Mat4::Identity();
    }
    m.stages[3].texMatrix.m[0]=-.5f;
    m.stages[3].texMatrix.m[9]=.25f;
    Draw d{};d.texture=10;
    auto other=d;
    SurfaceLayers ground;
    ground.bind(m,d);
    assert(d.layers==(Draw::LightmapBlend|Draw::MaskedDiffuse|Draw::InvertMask)&&d.texture==10);
    assert(d.lightmap==12&&d.opacity==11&&d.specular==13&&!ground.emissive);
    GeoVertex v{};v.uv[0][0]=.5f;v.uv[0][1]=.25f;
    auto uv=ground.map(state,v);
    assert(uv.a[0]==.5f&&uv.a[3]==.25f&&uv.b[0]==-.25f&&uv.b[1]==.5f);
    blend.mask=kExprVertexColor;
    SurfaceLayers{}.bind(m,other);
    assert(!other.layers&&!other.lightmap&&!other.specular);
    blend.mask=3;
    product.op=CombineOp::Add;
    SurfaceLayers{}.bind(m,other);
    assert(!other.layers&&!other.lightmap&&!other.specular);
    // The paving uses the simpler FaceLM00 * bas-lp-floortiles3
    // graph. Do not reinterpret unrelated two-texture products.
    m.numCombineNodes=0;
    m.combineOp=CombineOp::Multiply;
    m.stages[2].isValid=m.stages[3].isValid=false;
    SurfaceLayers{}.bind(m,other);
    assert(!other.layers&&!other.lightmap);
    SurfaceLayers{}.bind(m,other,false,true);
    assert(other.layers==Draw::LightmapBlend&&other.lightmap==11&&!other.opacity);
    m.mode=MaterialMode::Shader;
    m.numCombineNodes=1;
    m.diffuseExprRef=kExprNodeBase;
    blend={};blend.op=CombineOp::Multiply;blend.arg1=0;blend.arg2=1;
    other={};other.texture=10;
    SurfaceLayers{}.bind(m,other,false,true);
    assert(other.layers==Draw::LightmapBlend&&other.lightmap==11&&!other.opacity);
    puts("Ground: independent diffuse, alpha and lightmap transforms passed");
}

static void checkCrt() {
    using utvk::Draw;
    RenderState state;
    auto& m=state.material;
    m.mode=MaterialMode::Shader;
    m.numCombineNodes=1;
    m.diffuseExprRef=kExprNodeBase;
    auto& product=m.combineNodes[0];
    product.op=CombineOp::Multiply;product.arg1=0;product.arg2=3;
    for(unsigned i:{0u,2u,3u}){
        m.legacySlotMask|=1u<<i;
        m.stages[i].isValid=true;m.stages[i].texCacheId=i+10;
    }
    m.stages[2].isCubemap=true;m.stages[2].coordSource=10;
    m.stages[0].texMatrix.m[8]=.5f;
    Draw d{};
    d.texture=10;d.lightmap=91;
    auto unrelated=d;
    SurfaceLayers{}.bind(m,unrelated);
    assert(!unrelated.layers&&!unrelated.opacity&&!unrelated.specular);
    auto ui=d;ui.ui=true;
    SurfaceLayers{}.bind(m,ui,true);
    assert(!ui.layers&&!ui.environment);
    auto otherMask=d;product.arg2=0;
    SurfaceLayers{}.bind(m,otherMask,true);
    assert(!otherMask.layers&&!otherMask.environment);
    product.arg2=3;
    SurfaceLayers screen;
    screen.bind(m,d,true);
    assert(d.layers==Draw::Crt&&d.environment&&!screen.emissive&&!d.blend&&d.zWrite);
    assert(d.texture==10&&d.opacity==13&&d.specular==12&&d.lightmap==91);
    GeoVertex v{};
    v.z=v.normal[2]=1;
    v.uv[0][0]=.25f;v.uv[0][1]=.5f;
    auto uv=screen.map(state,v);
    float panned[2]{};
    SurfaceLayers::mapUV(m.stages[0],v,panned);
    assert(panned[0]==.75f&&uv.a[0]==.25f&&uv.a[1]==.5f&&uv.reflection[2]==-1);
    m.stages[0].texMatrix.m[8]+=.25f;
    SurfaceLayers::mapUV(m.stages[0],v,panned);
    assert(panned[0]==1.f&&screen.map(state,v).a[0]==.25f);
    // The expression compiler fills free slots after assigning the legacy
    // slots. A separate MonitorFade leaf must not replace its fixed UVs.
    m.stages[1]=m.stages[3];
    m.stages[1].texMatrix.m[8]=.125f;
    product.arg2=1;
    auto alias=otherMask;
    SurfaceLayers duplicate;
    duplicate.bind(m,alias,true);
    assert(alias.layers==Draw::Crt&&alias.environment&&alias.opacity==13&&alias.specular==12);
    assert(alias.lightmap==91&&duplicate.map(state,v).a[0]==.25f);
    m.stages[4]=m.stages[0];product.arg1=4;
    auto both=otherMask;
    SurfaceLayers{}.bind(m,both,true);
    assert(both.layers==Draw::Crt&&both.texture==10&&both.opacity==13);
    product.arg1=0;
    m.stages[1].texCacheId=14;
    SurfaceLayers{}.bind(m,otherMask,true);
    assert(!otherMask.layers&&!otherMask.environment);
    m.stages[1]=m.stages[3];m.stages[1].isCubemap=true;
    SurfaceLayers{}.bind(m,otherMask,true);
    assert(!otherMask.layers&&!otherMask.environment);
    puts("CRT: qualified opaque screen, fixed fade, moving artwork and independent lightmap passed");
}

static void checkSurfaceLayers() {
    using utvk::Draw;
    RenderState state;
    auto& m=state.material;
    m.mode=MaterialMode::Shader;
    m.numCombineNodes=2;
    m.selfIllumExprRef=m.diffuseExprRef=kExprNodeBase+1;
    auto& blend=m.combineNodes[1];
    blend.op=CombineOp::AlphaBlendWithMask;blend.arg1=0;blend.arg2=kExprNodeBase;blend.mask=1;
    auto& product=m.combineNodes[0];
    product.op=CombineOp::Multiply;product.arg1=1;product.arg2=2;
    for(unsigned i=0;i<4;i++){
        m.stages[i].isValid=true;m.stages[i].texCacheId=i+10;
        m.stages[i].texMatrix.m[9]=i*.25f;
    }
    Draw d{};
    d.texture=10;
    GeoVertex v{};
    v.uv[0][1]=.5f;
    SurfaceLayers molten;
    molten.bind(m,d);
    auto uv=molten.map(state,v);
    assert(molten.emissive && d.layers==Draw::MaskedProduct && d.lightmap==11 && d.opacity==12);
    assert(uv.a[1]==.75f && uv.a[3]==1);
    m.stages[2].texMatrix.m[9]+=.25f;
    assert(molten.map(state,v).a[3]==1.25f);

    m.stages[2].texCacheId=m.stages[3].texCacheId=10;
    m.stages[3].texMatrix.m[9]=-.25f;
    blend.arg2=2;blend.mask=3;
    SurfaceLayers water;
    d.layers=Draw::TextureAlpha;d.lightmap=99;d.opacity=11;
    water.bind(m,d);
    uv=water.map(state,v);
    assert(!water.emissive && d.layers==(Draw::SharedMask|Draw::TextureAlpha) && d.lightmap==99);
    assert(uv.a[1]==1.25f && uv.a[3]==.25f && uv.b[1]==.75f);

    SurfaceLayers reflectiveWater;
    m.legacySlotMask=7;
    m.stages[4]=m.stages[2];
    m.stages[2].isCubemap=true;m.stages[2].texCacheId=25;
    blend.arg2=4;
    d.layers=Draw::TextureAlpha;
    reflectiveWater.bind(m,d);
    v.z=v.normal[2]=1;
    uv=reflectiveWater.map(state,v);
    assert(d.layers==(Draw::SharedMaskSpec|Draw::TextureAlpha) && d.specular==25);
    assert(uv.a[1]==1.25f && uv.a[3]==.25f && uv.b[1]==.75f && uv.reflection[2]==-1);
    auto transparent=d;
    transparent.layers=Draw::TextureAlpha;
    transparent.blend=unsigned(BlendMode::AlphaBlend);
    reflectiveWater.bind(m,transparent);
    assert(transparent.layers==(Draw::SharedMaskSpecAlpha|Draw::TextureAlpha));
    assert(transparent.blend==unsigned(BlendMode::Premultiplied));

    blend.op=CombineOp::Add;blend.arg1=kExprNodeBase;blend.arg2=0;
    product.op=CombineOp::Add;product.arg1=kExprConstBase;product.arg2=1;
    m.stages[1].isCubemap=true;m.stages[1].coordSource=10;
    m.extraConstColors[0]={0,0,.5f,1};
    SurfaceLayers core;
    d.layers=0;d.opacity=0;
    core.bind(m,d);
    v.z=v.normal[2]=1;
    auto ray=core.map(state,v);
    assert(core.emissive && d.layers==Draw::EnvAdd && d.lightmap==11);
    assert(ray.reflection[2]==-1 && ray.b[2]==.5f);
    m.legacySlotMask=13;
    m.stages[2].isCubemap=false;m.stages[2].coordSource=11;
    m.stages[2].texMatrix=Mat4::Identity();
    blend.mask=0;d.layers=0;
    SurfaceLayers maskedLight;
    maskedLight.bind(m,d);
    ray=maskedLight.map(state,v);
    assert(d.layers==Draw::EnvAddSpec && d.specular==25);
    assert(ray.a[0]==.5f && ray.a[1]==.5f && ray.reflection[2]==-1);
    puts("Compound material UVs, scrolling mask, emissive core and reflected ray passed");
}

static void checkPanelAndGravel(){
    using utvk::Draw;
    RenderState state;
    auto& m=state.material;
    m.mode=MaterialMode::Combiner;m.alphaTest=true;
    m.combineOp=CombineOp::Multiply;
    m.stages[0].isValid=true;m.stages[0].texCacheId=100;m.stages[0].coordSource=1;
    m.stages[1]=m.stages[0];m.stages[1].texCacheId=101;m.stages[1].coordSource=0;
    Draw fade{};
    fade.texture=100;fade.blend=unsigned(BlendMode::AlphaBlend);fade.zWrite=false;
    GeoVertex v{};v.uv[0][0]=.8f;v.uv[1][0]=.4f;
    auto opaque=fade;
    SurfaceLayers road;
    road.bind(m,fade);
    assert(fade.layers==Draw::LightmapBlend&&fade.texture==100&&fade.lightmap==101);
    assert(!fade.zWrite&&road.map(state,v).a[0]==.8f);
    opaque.zWrite=true;
    SurfaceLayers{}.bind(m,opaque);
    assert(!opaque.layers);

    m.mode=MaterialMode::Shader;m.alphaTest=false;
    m.numCombineNodes=1;m.legacySlotMask=1;
    m.diffuseExprRef=m.selfIllumExprRef=m.selfIllumMaskExpr=kExprNodeBase;
    auto& pulse=m.combineNodes[0];
    pulse.op=CombineOp::AddWithMaskMod;pulse.arg1=0;pulse.arg2=pulse.mask=1;
    m.stages[1].coordSource=1;
    m.stages[0].texMatrix.m[8]=.125f;
    Draw panel{};panel.texture=100;
    auto other=panel;
    SurfaceLayers wall;
    wall.bind(m,panel);
    assert(panel.layers==Draw::PulsePanel&&panel.opacity==101);
    assert(wall.map(state,v).a[0]==.4f);
    m.selfIllumMaskExpr=kExprUnused;
    SurfaceLayers{}.bind(m,other);
    assert(!other.layers);

    Draw pool{};pool.texture=100;pool.opacity=101;pool.layers=Draw::TextureAlpha;
    m.numCombineNodes=0;
    m.stages[1].texMatrix.m[0]=.5f;
    SurfaceLayers shore;
    shore.oasis(m,pool);
    assert(pool.layers==(Draw::TextureAlpha|Draw::SharedMask));
    assert(shore.map(state,v).b[0]==.2f);
    m.stages[0].texMatrix.m[8]+=.25f;
    assert(shore.map(state,v).b[0]==.2f);
    puts("Lostfaith gravel, Orbital2 pulse panel and Face3 fixed pool boundary passed");
}

static void checkHyperblast(){
    using utvk::Draw;
    RenderState state;
    auto& m=state.material;
    m.mode=MaterialMode::Shader;
    m.numCombineNodes=1;m.legacySlotMask=13;m.diffuseExprRef=kExprNodeBase;
    auto& mix=m.combineNodes[0];
    mix.op=CombineOp::AlphaBlendWithMask;mix.arg1=0;mix.arg2=1;mix.mask=4;
    for(unsigned i=0;i<5;++i){
        m.stages[i].isValid=true;m.stages[i].texCacheId=100+i;
    }
    m.stages[0].texMatrix.m[0]=8; // Shiptech.Bases.bas43CS
    m.stages[1].texMatrix.m[0]=4; // DespTech.cp_rustwalltech2D
    m.stages[2].isCubemap=true;
    m.stages[3].texMatrix.m[9]=.25f; // Prove specularity has its own UV.
    Draw untagged{};untagged.texture=100;
    SurfaceLayers{}.bind(m,untagged);
    assert(!untagged.layers&&!untagged.environment);
    for(bool invert:{false,true}){
        mix.invertMask=invert;
        auto d=untagged;
        SurfaceLayers hull;
        hull.bind(m,d,false,false,true);
        assert((d.layers&Draw::LayerMode)==Draw::Hyperblast&&bool(d.layers&Draw::InvertMask)==invert);
        assert(d.environment&&d.lightmap==101&&d.opacity==104&&d.specular==103&&!hull.emissive);
        GeoVertex v{};v.uv[0][0]=.125f;v.uv[0][1]=.5f;
        const auto uv=hull.map(state,v);
        assert(uv.a[0]==.5f&&uv.a[2]==.125f&&uv.a[3]==.5f&&uv.b[0]==.125f&&uv.b[1]==.75f);
    }
    m.stages[3].isValid=false;
    SurfaceLayers{}.bind(m,untagged,false,false,true);
    assert(!untagged.layers&&!untagged.environment);
    puts("HyperBlast hull: separate tile, paint and specular UVs, inverted and missing masks passed");
}

static void checkArenaSurfaces(){
    using utvk::Draw;
    RenderState state;
    auto& m=state.material;
    GeoVertex v{};
    v.uv[0][1]=.5f;
    for(unsigned i=0;i<4;i++){
        auto& t=m.stages[i];
        t.isValid=true;t.texCacheId=100+i;t.texMatrix.m[9]=i*.125f;
    }
    // Orbital2 xMonitor: symbols can differ even on the same display.
    m.mode=MaterialMode::Shader;
    m.numCombineNodes=1;m.legacySlotMask=1;
    m.diffuseExprRef=m.selfIllumExprRef=kExprNodeBase;
    auto& sum=m.combineNodes[0];
    sum.op=CombineOp::Add;sum.arg1=0;sum.arg2=1;
    Draw base{};base.texture=100;
    auto other=base;
    SurfaceLayers{}.bind(m,other);
    assert(!other.layers);
    m.emissiveOverride=true;
    for(auto id:{101u,151u}){
        m.stages[1].texCacheId=id;
        auto d=base;
        SurfaceLayers panel;
        panel.bind(m,d);
        assert(d.layers==Draw::TeamScreen&&d.opacity==id&&panel.emissive&&!d.environment);
    }
    m.emissiveOverride=false;
    m.stages[1].texCacheId=101;
    m.selfIllumExprRef=kExprUnused;
    // Smote 01G: fixed UV on the base, moving rock, wet lava, crust,
    // and a changing colour. The first two share one bitmap.
    m.stages[1].texCacheId=100;
    m.numCombineNodes=4;m.diffuseExprRef=kExprNodeBase+3;
    auto& pulse=m.combineNodes[0];
    auto& hot=m.combineNodes[1];
    for(auto* p:{&pulse,&hot}){
        p->op=CombineOp::Multiply;p->alphaOp=AlphaOp::Add;p->modulate4X=true;
    }
    pulse.arg1=2;pulse.arg2=kExprConstBase;
    hot.arg1=1;hot.arg2=kExprNodeBase;
    auto& crust=m.combineNodes[2];
    crust.op=CombineOp::AlphaBlendWithMask;
    crust.arg1=kExprNodeBase+1;crust.arg2=1;crust.mask=3;
    auto& land=m.combineNodes[3];
    land.op=CombineOp::AlphaBlendWithMask;
    land.arg1=kExprNodeBase+2;land.arg2=0;land.mask=kExprVertexColor;
    m.extraConstColors[0]={.5f,.1f,.1f,0.f};
    auto rock=base;
    SurfaceLayers terrain;
    terrain.bind(m,rock);
    auto uv=terrain.map(state,v);
    assert(rock.layers==Draw::LavaRock&&rock.opacity==102&&rock.specular==103&&!terrain.emissive);
    assert((rock.surface&Draw::VertexMask)&&uv.a[1]==.75f&&uv.a[3]==.625f&&uv.b[1]==.875f);
    assert(uv.reflection[0]==.5f);
    m.extraConstColors[0].r=.875f;
    assert(terrain.map(state,v).reflection[0]==.875f);
    pulse.modulate4X=false;
    other=base;SurfaceLayers{}.bind(m,other);assert(!other.layers);
    pulse.modulate4X=true;
    // The alpha mesh reuses the hot product and takes opacity from vertices.
    m.numCombineNodes=3;m.diffuseExprRef=kExprNodeBase+2;
    crust={};crust.arg1=kExprNodeBase+1;crust.arg2=kExprVertexColor;crust.alphaOp=AlphaOp::UseAlphaMat2;
    hot.arg1=0;
    auto crest=base;crest.blend=unsigned(BlendMode::AlphaBlend);crest.zWrite=false;
    SurfaceLayers flow;
    flow.bind(m,crest);
    assert(crest.layers==Draw::LavaFlow&&crest.opacity==102&&flow.emissive&&(crest.surface&Draw::VertexMask));
    // Gael: keep the translucent grid cutout and the independent panner.
    m.mode=MaterialMode::Combiner;m.numCombineNodes=0;
    m.combineOp=CombineOp::AlphaBlendWithMask;m.alphaOp=AlphaOp::Multiply;
    m.alphaTest=m.twoSided=true;m.alphaRef=67;
    m.stages[1].texCacheId=101;m.stages[2]=m.stages[0];
    base.blend=unsigned(BlendMode::Translucent);base.zWrite=false;base.lightmap=77;
    auto grid=base;
    SurfaceLayers line;
    line.bind(m,grid);
    assert(grid.layers==Draw::LaserGrid&&line.emissive&&grid.opacity==101&&!grid.lightmap&&!grid.zWrite);
    assert(line.map(state,v).a[1]==.625f);
    m.stages[1].texMatrix.m[9]+=.25f;
    assert(line.map(state,v).a[1]==.875f);
    m.alphaRef=90;
    SurfaceLayers{}.bind(m,base);
    assert(!base.layers&&base.lightmap==77);
    puts("Smote lava layers, Gael laser grid and Orbital2 team symbols passed");
}

static void checkAnimatedSurfaces(){
    using utvk::Draw;
    RenderState state;
    auto& m=state.material;
    m.mode=MaterialMode::Shader;
    m.stages[0].isValid=true;m.stages[0].texCacheId=100;
    m.stages[1]=m.stages[0];m.stages[1].texCacheId=101;
    m.stages[2]=m.stages[0];
    m.stages[0].texMatrix.m[9]=.25f;
    m.stages[2].texMatrix.m[9]=.125f;
    m.numCombineNodes=1;m.legacySlotMask=3;m.diffuseExprRef=kExprNodeBase;
    auto& mix=m.combineNodes[0];
    mix.op=CombineOp::AlphaBlendWithMask;mix.arg1=0;mix.arg2=2;mix.mask=kExprUnused;
    Draw d{};
    d.texture=100;d.opacity=101;d.layers=Draw::TextureAlpha;d.blend=unsigned(BlendMode::AlphaBlend);
    GeoVertex v{};v.z=v.normal[2]=1.f;v.uv[0][1]=.5f;
    SurfaceLayers ring;
    ring.bind(m,d);
    auto uv=ring.map(state,v);
    assert(d.layers==(Draw::TextureAlpha|Draw::SharedMask)&&uv.a[1]==.625f&&uv.a[3]==.75f&&uv.b[1]==.5f);
    m.stages[0].texMatrix.m[9]+=.25f;
    m.stages[2].texMatrix.m[9]+=.125f;
    uv=ring.map(state,v);
    assert(uv.a[1]==.75f&&uv.a[3]==1.f&&uv.b[1]==.5f);

    m.numCombineNodes=0;m.diffuseExprRef=kExprUnused;m.legacySlotMask=61;
    m.stages[1]={};m.twoSided=true;
    m.stages[3]=m.stages[5]=m.stages[0];
    m.stages[2].texCacheId=102;m.stages[2].texMatrix=Mat4::Identity();
    m.stages[4]=m.stages[2];m.stages[4].texMatrix.m[9]=.125f;
    m.stages[2].coordSource=10;
    for(auto blend:{BlendMode::Overwrite,BlendMode::Modulate}){
        Draw floor{};floor.texture=100;floor.blend=unsigned(blend);
        floor.lightmap=blend==BlendMode::Overwrite?999:0;
        auto other=floor;
        SurfaceLayers liquid;
        liquid.bind(m,floor);
        uv=liquid.map(state,v);
        assert(floor.layers==Draw::Slime&&floor.opacity==102&&floor.lightmap==other.lightmap);
        assert(uv.a[1]==.625f&&uv.reflection[1]==.5f&&floor.blend==unsigned(blend));
        m.stages[5].texCacheId=777;
        SurfaceLayers{}.bind(m,other);
        assert(!other.layers&&!other.opacity);
        m.stages[5].texCacheId=100;
    }
    puts("Inferno fixed sky opacity and Compressed animated emission and highlight passed");
}

int main() {
    checkMips();
    checkPackedBC();
    checkSurfaceLayers();
    checkAnimatedSurfaces();
    checkArenaSurfaces();
    checkHyperblast();
    checkPanelAndGravel();
    checkLightmapBlend();
    checkCrt();
    checkViewHistory();
    checkProjector();
    static UrGLBackend backend;
    auto& state=backend.State();
    auto& streams=state.streams;
    streams.streamCount=1;
    auto& pos=streams.streams[0];
    pos.stride=12;
    pos.baseOffset=1;
    pos.vbo=1;
    pos.attribs[0]={0,1,0};
    pos.attribCount=1;
    buffers[1].push_back(0);
    for (int i=0;i<8;++i) {
        push(buffers[1],float(i));
        push(buffers[1],float(2*i));
        push(buffers[1],float(i+10));
    }
    const auto draw=[&](PrimitiveType p,int first,int count) {
        backend.DrawPrimitive(p,first,count,0,0);
    };
    const auto list=PrimitiveType::TriangleList;
    draw(list,1,2);
    assert(!hasColor && !secondary && captured[0].color==0xffffffffu);
    check({1,2,3,4,5,6});
    // The same unaligned stream may also supply partial float channels.
    // Unspecified components stay zero and UV0 keeps its projection Q.
    pos.attribs[0]={0,2,0};
    pos.attribs[1]={1,3,8};
    pos.attribs[2]={4,1,0};
    pos.attribs[3]={5,3,4};
    pos.attribCount=4;
    draw(list,1,1);
    assert(captured.size()==3 && secondary);
    assert(captured[2].x==3 && captured[2].y==6 && captured[2].z==0);
    assert(captured[2].normal[0]==13 && captured[2].normal[1]==0);
    assert(captured[2].uv[0][1]==6 && captured[2].q==13);
    assert(captured[2].uv[1][0]==6 && captured[2].uv[1][1]==0);
    pos.attribs[0]={0,1,0};
    pos.attribCount=1;
    draw(PrimitiveType::TriangleStrip,1,5);
    check({1,2,3,3,2,4,3,4,5,5,4,6,5,6,7});
    draw(PrimitiveType::TriangleFan,2,3);
    check({2,3,4,2,4,5,2,5,6});
    backend.DrawQuads(0,2);
    check({0,1,2,0,2,3,4,5,6,4,6,7});
    streams.streamCount=2;
    auto& aux=streams.streams[1];
    aux.stride=80;
    aux.vbo=2;
    aux.attribs[0]={1,1,0};
    aux.attribs[1]={2,4,12};
    for (std::uint8_t i=0;i<8;++i)
        aux.attribs[2+i]={std::uint8_t(i+4),2,std::uint16_t(16+8*i)};
    aux.attribCount=10;
    for (int i=0;i<8;++i) {
        push(buffers[2],0.f);
        push(buffers[2],1.f);
        push(buffers[2],0.f);
        push(buffers[2],0x12345678u);
        for (int j=0;j<8;++j) {
            push(buffers[2],float(i));
            push(buffers[2],float(j));
        }
    }
    auto& ib=buffers[3];
    state.indexBufferHandle=3;
    state.indexBufferByteOffset=1;
    state.baseIndex=-1;
    for (int bytes : {2,4}) {
        state.indexSize=bytes;
        ib.assign(1,0);
        for (int i : {0,3,2,4,10,5,6}) {
            if (bytes==2) push(ib,std::uint16_t(i));
            else push(ib,std::uint32_t(i));
        }
        draw(list,1,1);
        assert(hasColor && secondary && captured.size()==3);
        const auto& v=captured[0];
        assert(v.color==0x12785634u && v.y==4.f && v.z==12.f && v.normal[1]==1.f);
        for(int j=0;j<8;++j)
            assert(v.uv[j][0]==2.f && v.uv[j][1]==float(j));
        check({2,1,3});
        draw(list,1,2); // Invalid final triangle must reject the entire draw.
        draw(list,0,1); // Negative vertex index.
        draw(list,5,1); // Overrun.
        check({});
    }
    // Unaligned index stream with an invalid prefix skipped by firstIndex.
    state.indexSize=2;
    ib.assign(1,0);
    push(ib,std::uint16_t(0xffff));
    const unsigned pattern[]={5,2,4,4,2,3};
    const unsigned compact[]={0,1,2,2,1,3};
    for(unsigned j=0;j<96;++j)push(ib,std::uint16_t(pattern[j%6]));
    state.baseIndex=2;
    draw(list,1,32);
    assert(hasColor && secondary && remap.size()==96);
    for(unsigned j=0;j<96;++j) {
        assert(remap[j]==compact[j%6]);
        const auto& value=captured[remap[j]];
        assert(value.x==pattern[j%6]+2 && value.uv[1][0]==value.x && value.color==0x12785634u);
    }
    check({7,4,6,5});
    state.baseIndex=-2;
    draw(list,1,32);
    check({3,0,2,1});
    const auto before=submissions;
    state.baseIndex=-3;
    draw(list,1,32); // A negative entry after the first valid vertex.
    state.baseIndex=0;
    draw(list,0,32); // 65535 is out of this stream's range.
    draw(list,2,32); // Truncated index buffer.
    ib[ib.size()-2]=8;
    draw(list,1,32); // Invalid final vertex. Do not emit partial geometry.
    assert(submissions==before);
    ib[ib.size()-2]=3;
    streams.streamCount=1;
    draw(list,1,32);
    assert(!hasColor && !secondary && captured[0].color==0xffffffffu);
    check({5,2,4,3}); // Same raw indices, new base and attributes after rejection.
    draw(list,1,31);
    assert(remap.empty() && captured.size()==93);
    for(unsigned j=0;j<93;++j)assert(captured[j].x==pattern[j%6]);
    captured.clear();
    state.indexSize=4;
    ib.assign(1,0);
    for(unsigned j=0;j<96;++j)push(ib,std::uint32_t(pattern[j%6]));
    draw(list,0,32);
    assert(remap.empty() && captured.size()==96);
    for(unsigned j=0;j<96;++j)assert(captured[j].x==pattern[j%6]);
    captured.clear();
    streams.streamCount=2;
    backend.DrawQuads(2,1); // Ignores index buffer.
    check({2,3,4,2,4,5});
    std::uint8_t* scratch=nullptr;
    assert(backend.LockScratch(&scratch,4,24)==4 && scratch);
    std::uint8_t* denied=scratch;
    assert(!backend.LockScratch(&denied,4,24) && !denied);
    for (int i=0;i<4;++i) {
        const float xyz[]={float(i),2.f,3.f};
        const std::uint32_t c=0xff112233u;
        const float uv[]={0.75f,1.f};
        std::memcpy(scratch+24*i,xyz,12);
        std::memcpy(scratch+24*i+12,&c,4);
        std::memcpy(scratch+24*i+16,uv,8);
    }
    backend.UnlockScratch();
    backend.DrawDynQuads(1,24,0x15,true);
    assert(hasColor && !secondary && captured[0].uv[0][0]==0.75f && captured[0].color==0xff112233u);
    check({0,1,2,0,2,3});
    // LinkGun PT_Beam does not call UnlockDynBuffer between lock and draw.
    for (int frame=0;frame<3;++frame) {
        assert(backend.LockScratch(&scratch,4,24)==4 && scratch);
        for (int i=0;i<4;++i) {
            const float x=float(i+frame);
            std::memcpy(scratch+24*i,&x,4);
        }
        backend.DrawDynQuads(1,24,0x15,false);
        assert(captured[0].color==0xff332211u);
        check({frame,frame+1,frame+2,frame,frame+2,frame+3});
    }
    assert(backend.LockScratch(&scratch,4,24)==4);
    backend.DrawDynQuads(0,24,0x15,false);
    assert(backend.LockScratch(&scratch,4,24)==4);
    backend.DrawDynQuads(1,23,0x15,false);
    assert(backend.LockScratch(&scratch,4,24)==4);
    backend.UnlockScratch();
    state.indexBufferHandle=0;
    draw(list,7,1);
    draw(list,-1,1);
    draw(list,0,0x7fffffff);
    aux.attribs[0].offset=79;
    draw(list,0,1);
    check({});
    // Exercise every possible raw index, including compact index 65535.
    streams.streamCount=1;
    state.indexSize=2;
    state.indexBufferHandle=3;
    ib.assign(1,0);
    buffers[1].assign(1,0);
    for(unsigned i=0;i<65536;++i) {
        push(ib,std::uint16_t(i));
        push(buffers[1],float(i));push(buffers[1],0.f);push(buffers[1],0.f);
    }
    push(ib,std::uint16_t(65535));push(ib,std::uint16_t(0));
    draw(list,0,21846);
    assert(captured.size()==65536 && remap.size()==65538);
    assert(remap[65535]==65535 && remap[65536]==65535 && remap.back()==0);
    assert(captured.back().x==65535.f);
    // Revisit remapped entries after a full generation cycle. A stale hit
    // would skip the reads for this draw and leave an empty vertex list.
    state.baseIndex=1;
    for(unsigned i=0;i<65534;++i)draw(list,128,32);
    draw(list,0,32);
    assert(captured.size()==96 && captured.front().x==1 && captured.back().x==96);
    std::puts("Geometry CPU checks passed");
}
