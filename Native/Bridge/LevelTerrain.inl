// SPDX-License-Identifier: MPL-2.0
// UE2 serializes the final terrain vertices in world space. Read those,
// including edited heights, regardless of which height-map package was used.
#pragma once
namespace utvk::level::terrain {

struct Bits {
    const std::uint8_t* data=nullptr;
    std::size_t count=0;
    void read(Reader r) {
        const auto words=r.count(4);
        data=r.take(words*4);
        count=words*32;
    }
    bool at(std::size_t i,bool fallback=false) const {
        return i<count?(data[i/8]&(1u<<(i%8)))!=0:fallback;
    }
};
// TerrainInfo stores the same world-space matrix used by the raster
// material. Recover it even for rotated layers and vertical cliffs.
struct Layer {
    int material=0,mask=0;
    float u[4]{},v[4]{};
    RayUV diffuse{},opacity{};
    void matrix(const LevelPackage& map,Reader data){
        properties(map,data,[&](const std::string& field,unsigned,Reader row){
            int i=field=="XPlane"?0:field=="YPlane"?1:field=="ZPlane"?2:field=="WPlane"?3:-1;
            if(i<0)return;
            properties(map,row,[&](const std::string& col,unsigned,Reader value){
                if(col=="X")u[i]=value.f32();
                if(col=="Y")v[i]=value.f32();
                check(std::abs(u[i])<1.e7f&&std::abs(v[i])<1.e7f);
            },true);
        },true);
    }
    RayUV at(const RayVertex& p)const {
        auto dot=[&](const float* a){return p.x*a[0]+p.y*a[1]+p.z*a[2]+a[3];};
        return {dot(u),dot(v),diffuse.offset,diffuse.shape};
    }
};
struct Info {
    Bits visible,turned;
    int material=0;
    bool inverted=false;
    std::vector<Layer> layers;
};

inline Info tags(const LevelPackage& map, Reader& r,bool textured=false) {
    Info info;
    auto read=[&](const std::string& name,unsigned type,Reader value) {
        if (name=="QuadVisibilityBitmap") info.visible.read(value);
        else if (name=="EdgeTurnBitmap") info.turned.read(value);
        else if (name=="bInverted") info.inverted=(type&128)!=0;
        else if (name=="Layers" && (!info.material||(textured&&info.layers.size()<32))) {
            Layer layer;
            properties(map,value,[&](const std::string& prop,unsigned,Reader item){
                if (prop=="Texture")layer.material=item.compact();
                if (textured&&prop=="AlphaMap")layer.mask=item.compact();
                if (textured&&prop=="TerrainMatrix")layer.matrix(map,item);
            },true);
            if(!info.material)info.material=layer.material;
            if(textured&&layer.material)info.layers.push_back(layer);
        }
    };
    properties(map,r,read);
    // Some serialized arrays of nested layer/decoration structs leave an
    // extra None tag before the remaining actor properties. Only advance
    // when the next field positively identifies another terrain property.
    for(int extra=0;extra<64 && !info.visible.count;++extra) {
        auto peek=r;
        const auto index=std::size_t(peek.compact());
        if (index>=map.names.size())break;
        const auto& id=map.names[index];
        if(id=="None"){ r=peek;continue; }
        if(id!="DecoLayers" && id!="Layers" && id!="QuadVisibilityBitmap" && id!="EdgeTurnBitmap")break;
        properties(map,r,read);
    }
    return info;
}

inline void append(const LevelPackage& map,const Entry& entry,std::vector<RayVertex>& out,
                   std::size_t maxVertices,MaterialColors& colors,RayMaterials* materials=nullptr) {
    auto r=map.reader(entry);
    if(entry.flags&0x02000000u) { // RF_HasStack
        const int node=r.compact();
        r.compact();
        r.skip(12);
        if(node) r.compact();
    }
    const bool textured=materials&&colors.textured()&&out.size()<MaterialColors::uvLimit;
    const auto startTags=r;
    Info info;
    try { info=tags(map,r,textured); }
    catch(const std::exception&){
        // A custom version of an optional UV matrix must not remove the
        // terrain from shadows. Fall back to the original geometry parse.
        if(!textured)throw;
        r=startTags;
        info=tags(map,r);
    }
    const auto sectors=r.count(1);
    for(std::size_t i=0;i<sectors;++i) r.compact();
    const auto stored=r.count(12);
    if(!stored)return;
    auto xyz=r.slice(stored*12);
    r.skip(8); // sector columns and rows
    r.skip(24*r.count(24)); // two face normals per grid point
    r.skip(96); // terrain-to-world and world-to-terrain frames
    const auto width=r.u32(),height=r.u32();
    const std::size_t count=std::size_t(width)*height;
    // The pool can contain stale vertices beyond the active heightmap.
    check(width>=2 && height>=2 && count<=stored);
    check(!info.visible.count || info.visible.count>=count);
    const auto lit=r.count(4);
    check(!lit || lit>=count);
    const auto albedo=colors.color(map,info.material);
    for(auto& layer:info.layers){
        if(!(layer.u[0]||layer.u[1]||layer.u[2])||!(layer.v[0]||layer.v[1]||layer.v[2]))continue;
        colors.color(map,layer.material,&layer.diffuse);
        if(layer.mask)colors.color(map,layer.mask,&layer.opacity);
    }
    std::vector<RayVertex> vertices(count);
    for(auto& v:vertices) {
        v={xyz.f32(),xyz.f32(),xyz.f32(),albedo};
        check(std::abs(v.x)<1.e7f && std::abs(v.y)<1.e7f && std::abs(v.z)<1.e7f);
        if (lit) {
            auto b=r.u8(),g=r.u8(),red=r.u8();r.u8();
            // The original terrain shader doubles the baked light sample.
            auto illuminate=[](std::uint32_t c,unsigned light) {
                return std::min(255u, (c&255u)*light*2/255u);
            };
            v.color=0xff000000u|illuminate(albedo,red)|(illuminate(albedo>>8,g)<<8)|
                (illuminate(albedo>>16,b)<<16);
        }
    }
    const auto emit=[&](unsigned a,unsigned b,unsigned c) {
        out.push_back(vertices[a]);
        out.push_back(vertices[info.inverted?c:b]);
        out.push_back(vertices[info.inverted?b:c]);
    };
    for(unsigned y=0;y<height-1;++y)for(unsigned x=0;x<width-1;++x) {
        if(maxVertices-out.size()<6)return;
        const auto a=x+width*y,b=a+1,c=a+width,d=c+1;
        if(!info.visible.at(a,true))continue;
        const auto start=out.size();
        if(info.turned.at(a)){emit(a,b,c);emit(b,d,c);}
        else {emit(a,b,d);emit(a,d,c);}
        if(info.layers.empty()||out.size()>MaterialColors::uvLimit)continue;
        // A ray hit has one texture slot. Select the largest contribution
        // after UE2's successive alpha blends, shared by both triangles.
        const Layer* best=nullptr;
        float weight=0;
        for(const auto& layer:info.layers){
            if(!layer.diffuse.shape)continue;
            float alpha=1;
            if(best){
                const auto& m=layer.opacity;
                const unsigned w=m.shape&65535,h=m.shape>>16;
                if(!w||!h)continue;
                auto sx=std::size_t(x)*w/(width-1),sy=std::size_t(y)*h/(height-1);
                alpha=float(colors.texels()[m.offset+sy*w+sx]>>24)/255.f;
            }
            weight*=1-alpha;
            if(alpha>weight){weight=alpha;best=&layer;}
        }
        if(best){
            materials->coords.resize(start);
            for(auto i=start;i<out.size();++i)materials->coords.push_back(best->at(out[i]));
        }
    }
}
} // namespace utvk::level::terrain

namespace utvk::level {
inline bool appendTerrain(const LevelPackage& map,std::vector<RayVertex>& out,
                          std::size_t maxVertices,MaterialColors& colors,RayMaterials* materials=nullptr) {
    const auto initial=out.size();
    bool complete=true;
    for(std::size_t i=0;i<map.exports.size() && out.size()<maxVertices;++i) {
        if(map.className(int(i+1))!="TerrainInfo")continue;
        const auto start=out.size();
        const auto coords=materials?materials->coords.size():0;
        try { terrain::append(map,map.exports[i],out,maxVertices,colors,materials); }
        catch(const std::runtime_error&) { out.resize(start); complete=false; }
        catch(const std::out_of_range&) { out.resize(start); complete=false; }
        if(materials&&out.size()==start)materials->coords.resize(coords);
    }
    // A partial import must leave the raster-draw fallback enabled.
    return complete && out.size()>initial && maxVertices-out.size()>=6;
}
} // namespace utvk::level
