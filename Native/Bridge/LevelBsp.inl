// SPDX-License-Identifier: MPL-2.0
// Read-only UT2004 package reader for the static ray scene. This header
// belongs at global scope in the v3374 bridge.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#ifdef UTVK_MAP_PACKAGES
#include "WinUtil.h"
#endif
#include "../../external/UrGLDrv/src/gl/gl_types.h"
namespace urgl {
#include "Decode.inl"
}

namespace utvk::level {

inline void check(bool valid) {
    if (!valid) throw std::runtime_error("Invalid or unsupported UE2 package");
}

class Reader {
    const std::uint8_t* cursor;
    std::size_t left;
    template<class T> T read() {
        T v;
        std::memcpy(&v,take(sizeof(v)),sizeof(v));
        return v;
    }
public:
    Reader(const std::uint8_t* p, std::size_t n) : cursor(p), left(n) {}
    std::size_t remaining() const { return left; }
    const std::uint8_t* take(std::size_t n) {
        check(n<=left);
        const auto* p=cursor;
        cursor+=n;
        left-=n;
        return p;
    }
    void skip(std::size_t n) { take(n); }
    Reader slice(std::size_t n) { return Reader(take(n),n); }
    std::uint8_t u8() { return read<std::uint8_t>(); }
    std::uint16_t u16() { return read<std::uint16_t>(); }
    std::uint32_t u32() { return read<std::uint32_t>(); }
    int i32() { return read<std::int32_t>(); }
    float f32() { return read<float>(); }
    int compact() {
        const auto head=u8();
        unsigned value=head&63u;
        if (head&64u) {
            for (unsigned shift=6;shift<=27;shift+=7) {
                unsigned next=u8();
                if (shift==27) check(next<16);
                value|=(next&127u)<<shift;
                if (!(next&128u)) break;
            }
        }
        return head&128u?-int(value):int(value);
    }
    std::size_t count(std::size_t stride) {
        const int n=compact();
        check(stride && n>=0 && n<=4'000'000 && std::size_t(n)<=remaining()/stride);
        return std::size_t(n);
    }
    std::string nameString() {
        int n=compact();
        check(n>=-1024 && n<=1024);
        std::string text;
        if (n>0) {
            const auto* p=take(n);
            check(!p[n-1]);
            text.assign(reinterpret_cast<const char*>(p),n-1);
        } else if (n<0) {
            for(int i=1;i<-n;++i) {
                unsigned ch=u16();
                if (ch<128) text.push_back(char(ch));
                else {
                    if (ch>=2048) text.push_back(char(224|(ch>>12)));
                    text.push_back(char((ch>=2048?128:192)|((ch>>6)&63)));
                    text.push_back(char(128|(ch&63)));
                }
            }
            check(!u16());
        }
        return text;
    }
};

struct Entry {
    int type=0, outer=0, name=0;
    std::uint32_t flags=0;
    int size=0, offset=0;
};

// The importer reads sparse slices of each package, typically just a few
// mip levels or mesh streams. Keep those slices valid for the reader's
// lifetime, including when a malformed package aborts construction.
class PackageBytes {
    std::vector<std::uint8_t> copy;
    std::size_t length=0;
#ifdef UTVK_MAP_PACKAGES
    platform::PackageView mapping;
#endif
public:
    explicit PackageBytes(const std::filesystem::path& path) {
        if(!std::filesystem::is_regular_file(std::filesystem::symlink_status(path)))
            throw std::runtime_error("Missing or nonregular UE2 package");
        constexpr std::size_t limit=512u<<20;
#ifdef UTVK_MAP_PACKAGES
        mapping=platform::MapPackage(path.c_str(),limit,length);
        if(mapping)return;
#endif
        // Also used by standalone CPU tools without the Win32 bridge.
        std::ifstream in(path,std::ios::binary|std::ios::ate);
        if(!in) throw std::runtime_error("UE2 package not found");
        const std::streamoff n=in.tellg();
        check(n>=36 && n<=std::streamoff(limit));
        length=std::size_t(n);
        copy.resize(length);
        check(bool(in.seekg(0).read(reinterpret_cast<char*>(copy.data()),n)));
    }
    const std::uint8_t* data() const {
#ifdef UTVK_MAP_PACKAGES
        if(mapping)return mapping.get();
#endif
        return copy.data();
    }
    std::size_t size() const { return length; }
};

class LevelPackage {
    PackageBytes bytes;
public:
    std::filesystem::path path;
    int version=0;
    std::vector<std::string> names;
    std::vector<Entry> imports,exports;

    explicit LevelPackage(const std::filesystem::path& file) : bytes(file),path(file) {
        check(bytes.size()>=36);
        Reader header(bytes.data(),bytes.size());
        check(header.u32()==0x9e2a83c1u);
        version=header.u16();
        check(version>=100 && version<200);
        header.skip(6); // licensee version, package flags
        auto table=[&](auto& items, std::size_t stride) {
            const auto n=header.u32(), off=header.u32();
            check(off<=bytes.size() && n<1'000'000 && n<=(bytes.size()-off)/stride);
            items.resize(n);
            return Reader(bytes.data()+off,bytes.size()-off);
        };
        auto strings=table(names,5);
        auto objects=table(exports,12);
        auto links=table(imports,7);
        for (auto& name:names) {
            name=strings.nameString();
            strings.skip(4);
        }
        auto nameIndex=[&](Reader& r) {
            const int id=r.compact();
            check(std::size_t(id)<names.size());
            return id;
        };
        for (auto& e:imports) {
            nameIndex(links); // class package
            e.type=nameIndex(links);
            e.outer=links.i32();
            e.name=nameIndex(links);
        }
        // Bound total work over exported objects, including repeated
        // references to the same serialized data in a damaged package.
        std::size_t budget=bytes.size();
        for (auto& e:exports) {
            e.type=objects.compact();
            objects.compact(); // parent class
            e.outer=objects.i32();
            e.name=nameIndex(objects);
            e.flags=objects.u32();
            e.size=objects.compact();
            e.offset=e.size?objects.compact():0;
            reader(e);
            check(std::size_t(e.size)<=budget);
            budget-=e.size;
        }
    }
    const Entry& object(int ref) const {
        if (ref>0) return exports.at(std::size_t(ref-1));
        check(ref<0);
        return imports.at(std::size_t(-(ref+1)));
    }
    const std::string& objectName(int ref) const {
        static const std::string empty;
        return ref?names.at(object(ref).name):empty;
    }
    const std::string& className(int ref) const {
        const int type=ref?object(ref).type:0;
        return ref<0?names.at(type):objectName(type);
    }
    Reader reader(const Entry& e) const {
        check(std::size_t(e.offset)<=bytes.size() && std::size_t(e.size)<=bytes.size()-e.offset);
        return Reader(bytes.data()+e.offset,e.size);
    }
};

template<class T> inline bool safeComponent(std::basic_string_view<T> name) {
    if (name.empty() || name.size()>255 || name.back()==' ' || name.back()=='.') return false;
    // Prevent Windows device aliases, even before a normal file suffix.
    char prefix[4]{};
    unsigned length=0;
    for (auto c:name) {
        if(c=='.' || c==' ')break;
        if(length==4){length=5;break;}
        prefix[length++]=c>='a' && c<='z'?char(c-32):char(c);
    }
    const std::string_view stem(prefix,3);
    if(length==3 && (stem=="CON" || stem=="AUX" || stem=="PRN" || stem=="NUL")) return false;
    if(length==4 && (stem=="COM" || stem=="LPT") && prefix[3]>='0' && prefix[3]<='9')return false;
    for (auto c:name) {
        if (unsigned(c)<32 || c=='/' || c=='\\' || c==':' || c=='"' ||
            c=='?' || c=='*' || c=='<' || c=='>' || c=='|') return false;
    }
    return true;
}
inline bool safeName(std::string_view name) { return safeComponent(name); }
inline std::filesystem::path mapPath(const std::wstring& name) {
    check(safeComponent<wchar_t>(name));
    return std::filesystem::path("..")/"Maps"/(name+L".ut2");
}

#ifndef UTVK_PACKAGE_TEST
inline const FArray* nameTable() {
#ifdef _WIN32
    return urgl_win64::gImports.names;
#else
    return &FNameNames;
#endif
}
inline void* levelToken(UViewport* vp) {
    auto* actor=vp?ReadOffset<void*>(vp,kViewportActorOffset):nullptr;
    return actor?ReadOffset<void*>(actor,kActorLevelOffset):nullptr;
}
inline std::wstring mapName(UViewport* vp) {
    const auto* object=levelToken(vp);
    const auto* names=nameTable();
    if (!object || !names || !names->Data) return {};
    for(int depth=0;depth<8;++depth) {
        const auto* outer=ReadOffset<void*>(object,kUObjectOuterOffset);
        if (!outer) {
            const auto id=ReadOffset<int>(object,kUObjectNameOffset);
            if(id<0 || id>=names->ArrayNum) return {};
            const auto* entry=static_cast<void**>(names->Data)[id];
            if (!entry) return {};
            const auto* p=reinterpret_cast<const wchar_t*>(static_cast<const std::uint8_t*>(entry)+kFNameEntryNameOffset);
            std::size_t n=0;
            while (n<256 && p[n]) ++n;
            return safeComponent<wchar_t>({p,n})?std::wstring(p,n):std::wstring();
        }
        object=outer;
    }
    return {};
}
#endif

// Property tags precede the native serialization of non-actor exports.
// FName, FCompactIndex and the optional array index have different encodings.
template<typename ReadProperty>
inline void properties(const LevelPackage& p, Reader& r, ReadProperty readProperty,bool allowExactEnd=false) {
    while (!allowExactEnd || r.remaining()) {
        const auto& name=p.names.at(r.compact());
        if (name=="None" || name=="none") return;
        const unsigned info=r.u8(), type=info&15, code=(info>>4)&7;
        if (type==10) r.compact(); // struct name
        constexpr unsigned lengths[]={1,2,4,12,16};
        unsigned n=code<5?lengths[code]:code==5?r.u8():code==6?r.u16():r.u32();
        if (type==3) n=0; // bool lives in the tag
        else if (info&128) {
            unsigned b=r.u8();
            if (b&128) r.skip((b&64)?3:1);
        }
        readProperty(name,type==3?info:type,r.slice(n));
    }
}
inline void skipProperties(const LevelPackage& p, Reader& r) {
    properties(p,r,[](const auto&,unsigned,Reader){});
}

// One small authored alpha mip per masked material. The static scene
// samples UV0 at import time and does not need a GPU texture descriptor.
struct Coverage {
    bool masked=false;
    unsigned width=0,height=0;
    std::vector<std::uint8_t> alpha;
    bool visible(float u,float v) const {
        if(alpha.empty()||!std::isfinite(u)||!std::isfinite(v))return true;
        const auto x=std::min(width-1,unsigned((u-std::floor(u))*width));
        const auto y=std::min(height-1,unsigned((v-std::floor(v))*height));
        return alpha[y*width+x]>=128;
    }
};

// FColor is stored BGRA. Older texture importers wrote a quarter-scaled
// thumbnail (including alpha). Scale those samples back to an opaque albedo.
class MaterialColors {
    static constexpr std::uint32_t neutral=0xff777777u;
    std::filesystem::path textureDir,localDir;
    struct Swatch {
        std::uint32_t color=neutral;
        bool blended=false;
        Coverage coverage;
        RayUV tile{};
        int bitmap=0;
        Swatch* diffuse=nullptr;
    };
    bool worldTextures;
    bool skyTextures=false;
    std::unordered_map<std::string,std::unordered_map<std::string,Swatch>> library;
    // Keep read-only package views only during import. A shader and the
    // raw texture it refers to share one decoded tile, loaded on first use.
    std::unordered_map<std::string,LevelPackage> packages;
    std::unordered_set<std::string> deferred;
    // Key tiles by package and group path. The bathroom's surfaces use
    // more than one texture package and do not belong to the mirror mesh.
    std::unordered_map<std::string,RayUV> tiles;
    std::vector<std::uint32_t> pixels;
    std::size_t remainingBytes=128u<<20;
    std::size_t maskBytes=96u<<20;
    unsigned maskBudget=4096;
    unsigned remainingFiles=48;
    unsigned graphBudget=8192;

    static std::string key(std::string name) {
        for(auto& c:name) if (c>='A' && c<='Z') c=char(c+32);
        return name;
    }
    static std::uint32_t sample(const LevelPackage& p,const Entry& entry,bool& blended,bool maskMean=false,
                                Coverage* coverage=nullptr) {
        std::uint32_t color=neutral;
        int format=0;
        bool alpha=false,masked=false;
        auto src=p.reader(entry);
        properties(p,src,[&](const std::string& name,unsigned type,Reader r) {
            if (name=="bAlphaTexture") alpha=(type&128u)!=0;
            if (name=="bMasked") masked=(type&128u)!=0;
            if (name=="Format" && r.remaining()==1) format=r.u8();
            if (name!="MipZero" || r.remaining()!=4) return;
            unsigned b=r.u8(),g=r.u8(),red=r.u8(),a=r.u8();
            unsigned scale=(a==63 && (red|g|b)<64)?4:1;
            color=0xff000000u|((b*scale)<<16)|((g*scale)<<8)|(red*scale);
        });
        blended=alpha&&!masked;
        if(coverage)coverage->masked|=masked;
        const bool capture=coverage&&coverage->masked;
        if((!maskMean&&!capture&&color!=neutral)||!(format==3||format==5||format==7||format==8))return color;
        // Stock DXT packages often have no MipZero. Use the smallest
        // stored mip and the same BC decoder as the raster path. Arbitrary
        // package offsets are never followed, including the lazy-array end.
        auto mipCount=src.count(15);
        if(mipCount>20) return neutral;
        for(std::size_t i=0;i<mipCount;++i) {
            src.skip(4);
            const int n=src.compact();
            check(n>=0);
            const auto* data=src.take(n);
            int w=src.i32(),h=src.i32();
            src.skip(2);
            if((!maskMean&&!capture&&i+1!=mipCount)||w<=0||h<=0||w>32||h>32)continue;
            urgl::TextureUploadDesc texture{};
            texture.format=urgl::TexFormat(format);
            texture.numMips=1;
            texture.mips[0][0]={data,std::size_t(n),w,h};
            std::vector<std::uint32_t> rgba;
            if(!urgl::decodeRGBA(texture,rgba,w,h))continue;
            if(capture){
                coverage->width=w;
                coverage->height=h;
                coverage->alpha.reserve(rgba.size());
                for(auto pixel:rgba)coverage->alpha.push_back(std::uint8_t(pixel>>24));
                if(color!=neutral)return color;
            }
            // An animated combiner needs mean opacity, including transparent
            // texels. Prefer a small real mip to the quantized thumbnail.
            unsigned sum[4]{},samples=0;
            for(auto pixel:rgba)if(maskMean || pixel>>24) {
                for(unsigned channel=0;channel<4;++channel)sum[channel]+=(pixel>>(8*channel))&255;
                ++samples;
            }
            if(samples)return ((maskMean?sum[3]/samples:255u)<<24)|(sum[0]/samples)|((sum[1]/samples)<<8)|((sum[2]/samples)<<16);
            if(capture)break;
        }
        return color;
    }
    static bool animatedUV(const std::string& kind){
        return kind=="TexOscillator"||kind=="TexRotator"||kind=="TexPanner";
    }
    // Grass and leaves may wrap a masked shader in several UV modifiers.
    // December's transparent light cones wrap the shader in a TexPanner.
    // Treating the wrapper as opaque casts a polygonal shadow around the bulb.
    // Use the rest pose for wind animation. Follow only local references.
    void opacity(const LevelPackage& p,int ref,Swatch& swatch) {
        auto& mask=swatch.coverage;
        bool finalBlend=false;
        for(unsigned depth=0;depth<6&&ref>0&&maskBudget;depth++){
            --maskBudget;
            const auto& kind=p.className(ref);
            if(kind=="Texture"){
                bool blended=false;
                sample(p,p.object(ref),blended,false,&mask);
                return;
            }
            if(kind!="Shader"&&kind!="FinalBlend"&&!animatedUV(kind))return;
            auto r=p.reader(p.object(ref));
            if(r.remaining()>65536)return;
            int texture=0,alpha=0;
            unsigned mode=0;
            bool zWrite=true;
            properties(p,r,[&](const std::string& field,unsigned type,Reader value){
                if(field=="AlphaTest")mask.masked|=(type&128u)!=0;
                if(field=="ZWrite")zWrite=(type&128u)!=0;
                if((field=="OutputBlending"||field=="FrameBufferBlending")&&value.remaining()==1)mode=value.u8();
                if(type==5){
                    if(field=="Diffuse"||field=="Material")texture=value.compact();
                    if(field=="Opacity")alpha=value.compact();
                }
            });
            // The outer FinalBlend owns the raster blend and depth states.
            // Keep opaque overrides and depth-writing cutouts. A translucent
            // lamp or crystal must not block the light it encloses.
            if(kind=="FinalBlend"&&!finalBlend){
                finalBlend=true;
                swatch.blended=mode==7||(!zWrite&&mode>=1&&mode<=6);
            }else if(kind=="Shader"){
                if(!finalBlend){
                    mask.masked|=mode==1; // OB_Masked
                    swatch.blended=(mode==0&&alpha)||(mode>=2&&mode<=6);
                }
                if(!mask.masked)return;
            }
            if(swatch.blended)return;
            ref=alpha?alpha:texture;
        }
    }
    // UV animation changes individual samples, but a translation preserves
    // the average over a repeat. Approximate off-screen shader hits using
    // those means. Keep recursion local to this package and break cycles.
    using Mean=std::optional<std::uint32_t>;
    using Graph=std::unordered_map<int,Mean>;
    Mean mean(const LevelPackage& p,int ref,Graph& graph,unsigned depth=0) {
        if(ref<=0 || depth>=12)return {};
        if(auto it=graph.find(ref);it!=graph.end())return it->second;
        if(!graphBudget)return {};
        --graphBudget;
        auto& result=graph[ref]; // unresolved while visiting
        const auto& kind=p.className(ref);
        if(kind=="Texture") {
            bool blended=false;
            return result=sample(p,p.object(ref),blended,true);
        }
        auto r=p.reader(p.object(ref));
        if(r.remaining()>65536)return {};
        int first=0,second=0,mask=0;
        unsigned op=0;
        bool invert=false;
        properties(p,r,[&](const std::string& field,unsigned type,Reader value){
            if(type==5){
                if(kind=="Shader"){
                    if(field=="SelfIllumination")first=value.compact();
                    if(field=="Diffuse")second=value.compact();
                }else if(kind=="Combiner"){
                    if(field=="Material1")first=value.compact();
                    if(field=="Material2")second=value.compact();
                    if(field=="Mask")mask=value.compact();
                }else if(field=="Material")first=value.compact();
            }else if(field=="CombineOperation" && value.remaining()==1)op=value.u8();
            else if(field=="InvertMask")invert=(type&128u)!=0;
        });
        auto a=mean(p,first,graph,depth+1);
        if(a && (kind!="Combiner" || op==0))return result=a;
        auto b=mean(p,second,graph,depth+1);
        if(!a || op==1)return result=b;
        if(!b)return result=a;
        auto m=mask?mean(p,mask,graph,depth+1):a;
        unsigned t=m?*m>>24:128;
        if(invert)t=255-t;
        std::uint32_t rgb=0;
        for(unsigned shift=0;shift<24;shift+=8){
            unsigned x=(*a>>shift)&255u,y=(*b>>shift)&255u;
            switch(urgl::CombineOp(op)){
                case urgl::CombineOp::Multiply: x=(x*y+127)/255;break;
                case urgl::CombineOp::Add: x=std::min(255u,x+y);break;
                case urgl::CombineOp::Subtract: x-=std::min(x,y);break;
                case urgl::CombineOp::AlphaBlendWithMask: x=(x*(255-t)+y*t+127)/255;break;
                default:break;
            }
            rgb|=x<<shift;
        }
        return result=rgb|(*a&0xff000000u);
    }
    RayUV image(const LevelPackage& p,const Entry& entry,int maxSide) {
        constexpr std::size_t limit=4u<<20; // 16 MiB RGBA8 per level
        if(pixels.size()>=limit)return {};
        int format=0,uSize=0,vSize=0,palette=0;
        auto src=p.reader(entry);
        properties(p,src,[&](const std::string& name,unsigned,Reader r) {
            if(name=="Format" && r.remaining()==1)format=r.u8();
            if(name=="USize" && r.remaining()==4)uSize=r.i32();
            if(name=="VSize" && r.remaining()==4)vSize=r.i32();
            if(name=="Palette")palette=r.compact();
        });
        const auto mips=src.count(15);
        if(mips>20)return {};
        for(std::size_t i=0;i<mips;++i) {
            src.skip(4);
            int n=src.compact();
            check(n>=0);
            const auto* data=src.take(n);
            int w=src.i32(),h=src.i32();
            src.skip(2);
            if(!i) {
                if(!uSize)uSize=w;
                if(!vSize)vSize=h;
                check(uSize>0 && vSize>0 && uSize<=16384 && vSize<=16384);
            }
            if(w<=0||h<=0||w>4096||h>4096||pixels.size()>=limit)continue;
            if((w>maxSide||h>maxSide)&&i+1<mips)continue;
            if(std::size_t(std::min(w,maxSide))*std::min(h,maxSide)>limit-pixels.size())continue;
            urgl::TextureUploadDesc texture{};
            texture.format=urgl::TexFormat(format);
            texture.numMips=1;
            texture.mips[0][0]={data,std::size_t(n),w,h};
            std::vector<std::uint32_t> rgba;
            if(!format&&palette>0&&p.className(palette)=="Palette"){
                // Older P8 maps use indices into a serialized BGRA palette.
                if(std::size_t(n)<std::size_t(w)*h)continue;
                auto colors=p.reader(p.object(palette));
                skipProperties(p,colors);
                if(colors.count(4)!=256)return {};
                std::uint32_t lut[256];
                for(auto& c:lut){
                    const auto bgra=colors.u32();
                    c=(bgra&0xff00ff00u)|((bgra&255u)<<16)|((bgra>>16)&255u);
                }
                rgba.resize(std::size_t(w)*h);
                for(std::size_t k=0;k<rgba.size();++k)rgba[k]=lut[data[k]];
            }else if(!urgl::decodeRGBA(texture,rgba,w,h))continue;
            // Single-mip packages still need a real albedo in reflections.
            while(w>maxSide||h>maxSide){
                const int nw=std::max(w/2,1),nh=std::max(h/2,1);
                auto avg=[](uint32_t a,uint32_t b){return (a&b)+(((a^b)&0xfefefefeu)>>1);};
                for(int y=0;y<nh;++y)for(int x=0;x<nw;++x){
                    const int i=y*2*w+x*2,j=i+(h>1?w:0),dx=w>1;
                    rgba[y*nw+x]=avg(avg(rgba[i],rgba[i+dx]),avg(rgba[j],rgba[j+dx]));
                }
                w=nw;h=nh;rgba.resize(size_t(w)*h);
            }
            // The BSP basis is in original texels even when a smaller
            // mip was selected. Preserve texture repeat across mip levels.
            RayUV tile{1.f/uSize,1.f/vSize,unsigned(pixels.size()),unsigned(w)|(unsigned(h)<<16)};
            pixels.insert(pixels.end(),rgba.begin(),rgba.end());
            return tile;
        }
        return {};
    }
    // Face3's finished floor materials refer to two bitmaps in other
    // packages. Resolve only the requested tile. Importing both entire
    // palettes would displace later foliage masks from the geometry budget.
    RayUV floorTile(const LevelPackage& p,int ref){
        try {
            const auto& id=p.objectName(ref);
            const int parent=p.object(ref).outer;
            if(parent>=0||p.className(ref)!="Texture")return {};
            const auto& group=p.objectName(parent);
            const auto& package=p.objectName(p.object(parent).outer);
            if(!(id=="sanddune"&&group=="ground"&&package=="BarrensTerrain")&&
               !(id=="bas-lp-floortiles3"&&group=="Base"&&package=="BarrensArchitecture-epic"))return {};
            const auto file=textureDir/(package+".utx");
            if(std::filesystem::file_size(file)>(24u<<20))return {};
            const LevelPackage source(file);
            for(size_t i=0;i<source.exports.size();++i){
                const int n=int(i+1);
                if(source.objectName(n)==id&&source.objectName(source.object(n).outer)==group&&
                   source.className(n)=="Texture")return image(source,source.object(n),128);
            }
        }catch(const std::exception&){} // Missing optional diffuse bitmap.
        return {};
    }
    void collect(const LevelPackage& p,bool capture=false) {
        const auto label=key(p.path.stem().string());
        auto& table=library[label];
        Graph graph;
        std::vector<std::pair<Swatch*,int>> aliases,secondary;
        std::unordered_map<int,Swatch*> local;
        for (std::size_t i=0;i<p.exports.size();++i) {
            const int ref=int(i+1);
            const auto& kind=p.className(ref);
            const bool lockerSkin=worldTextures&&kind=="Combiner"&&label=="ut2004weapons"&&
                (p.objectName(ref)=="WLockerskin1_C"||p.objectName(ref)=="WLockerskin2_C");
            if(!lockerSkin&&kind!="Shader"&&kind!="Texture"&&kind!="FinalBlend"&&!animatedUV(kind)&&
               !(worldTextures&&(kind=="Combiner"||kind=="TexScaler")))continue;
            try {
                std::string path=p.objectName(ref);
                int parent=p.object(ref).outer;
                for(int d=0;d<8 && parent>0;++d) {
                    path=p.objectName(parent)+"."+path;
                    parent=p.object(parent).outer;
                }
                auto& swatch=table[key(path)];
                if(worldTextures)local.emplace(ref,&swatch);
                if(kind!="Texture"){
                    if(kind=="Shader")if(auto rgb=mean(p,ref,graph))swatch.color=*rgb|0xff000000u;
                    if(kind!="Combiner"&&kind!="TexScaler")opacity(p,ref,swatch);
                    if(worldTextures&&!swatch.blended){
                        // A static reflection has one UV channel. Keep the
                        // primary bitmap, never an opacity or specular mask.
                        auto data=p.reader(p.object(ref));
                        properties(p,data,[&](const std::string& field,unsigned type,Reader value){
                            if(type!=5)return;
                            if(field=="Diffuse"||field=="Material"||
                               (field=="Material1"&&!lockerSkin&&label!="cf_tex02")){
                                int other=value.compact();
                                if(other>0)aliases.emplace_back(&swatch,other);
                                else if(other<0&&p.className(other)=="Texture")swatch.bitmap=other;
                            }
                            // Face3's first input is a baked lightmap. The
                            // stock weapon locker's first input is a cubemap.
                            if(kind=="Combiner"&&field=="Material2"){
                                int other=value.compact();
                                const auto& id=p.objectName(other);
                                if((lockerSkin&&(id=="WLockerskin1"||id=="WLockerskin2"))||
                                   id=="FaceTeroidFloor"||id=="CenterFloor"||id=="sanddune"||
                                   id=="bas-lp-floortiles3"||id=="BlueGoldScaler2")
                                    aliases.emplace_back(&swatch,other);
                                else if(!lockerSkin&&label!="cf_tex02"&&other>0)
                                    secondary.emplace_back(&swatch,other);
                            }
                        });
                    }
                    continue;
                }
                swatch.color=sample(p,p.exports[i],swatch.blended,false,&swatch.coverage);
                if(worldTextures){
                    if(!swatch.blended||(label=="cf_tex02"&&path=="cf_gold04ba"))
                        swatch.bitmap=ref;
                    continue;
                }
                if(!capture&&tiles.empty())continue;
                const auto tileKey=label+"."+key(path);
                if(capture)tiles[tileKey]=image(p,p.exports[i],1024);
                else if(auto it=tiles.find(tileKey);it!=tiles.end())
                    it->second=image(p,p.exports[i],label=="paydormaterials"?256:128);
            } catch(const std::exception&) {} // Optional colour only.
        }
        // Resolve local shader leaves after reading all exports.
        std::unordered_map<int,RayUV> external;
        for(int pass=0;pass<8;++pass){
            if(pass==5)aliases.insert(aliases.end(),secondary.begin(),secondary.end());
            for(auto [dst,ref]:aliases){
                if(!ref||dst->tile.shape||dst->diffuse||(ref<0&&label!="cf_tex02"))continue;
                if(ref<0){
                    auto [it,inserted]=external.try_emplace(ref);
                    if(inserted&&external.size()<=2)it->second=floorTile(p,ref);
                    dst->tile=it->second;
                    continue;
                }
                auto it=local.find(ref);
                if(it==local.end())continue;
                auto* src=it->second;
                // Only propagate resolved leaves. Cyclic graphs stay unresolved.
                dst->diffuse=src->bitmap?src:src->diffuse;
                dst->tile=src->tile;
                if((dst->diffuse||dst->tile.shape)&&dst->color==neutral)dst->color=src->color;
            }
        }
    }
public:
    explicit MaterialColors(const LevelPackage& map,bool textured=false,bool sky=false)
        : textureDir(map.path.parent_path().parent_path()/"Textures"),localDir(map.path.parent_path()),
          worldTextures(textured),skyTextures(sky) {
        // Stock architecture packages can exceed 80 MiB. Budget the
        // mapped files separately from the fixed 16 MiB GPU texture pool.
        if(worldTextures)remainingBytes=512u<<20;
        collect(map);
    }

    // Keep material coordinates for late USX imports even when the object
    // leaves the raster view. Reserve live geometry, particles, both world
    // atlases and at least 8 MiB for player skins, as in playerRoom().
    static constexpr std::size_t uvLimit=3'500'000;
    static_assert((uvLimit+2'100'000+32'768*3)*sizeof(RayUV)
                  +(1u<<20)+(40u<<20)<=RayScene::maxMaterialBytes);
    bool textured()const {return worldTextures;}
    void finish(RayMaterials& materials){
        if(worldTextures)materials.texels=std::move(pixels);
    }

    const std::vector<std::uint32_t>& texels() const { return pixels; }
    // The bathroom walls, fixtures and floor are ordinary BSP. Request
    // only their packages' BSP bitmaps before the first palette lookup.
    // Decoding happens during the usual package read, never per frame.
    void requestBathroomTile(const LevelPackage& map,int ref) {
        if(ref>=0||tiles.size()>=64)return;
        try {
            const auto root=map.object(ref).outer;
            if(root>=0||map.object(root).outer||map.className(ref)!="Texture")return;
            const auto& package=map.objectName(root);
            if(package=="PaydorMaterials"||package=="PaydorDetail")
                tiles.try_emplace(key(package+"."+map.objectName(ref)));
        }catch(const std::exception&){} // Missing or malformed optional bitmap.
    }
    std::uint32_t color(const LevelPackage& p,int ref,RayUV* tile=nullptr,bool* blended=nullptr,
                        const Coverage** coverage=nullptr) {
        if(blended)*blended=false;
        if(coverage)*coverage=nullptr;
        if (!ref) return neutral;
        try {
            std::string object=p.objectName(ref);
            int parent=p.object(ref).outer;
            for(int d=0;d<8 && parent && (parent>0 || p.object(parent).outer);++d) {
                object=p.objectName(parent)+"."+object;
                parent=p.object(parent).outer;
            }
            const auto package=ref<0 && parent?p.objectName(parent):p.path.stem().string();
            const auto label=key(package);
            const auto path=key(object);
            // A mesh can be present without its indirect .utx dependency
            // in the optional ray import directory, or after the read budget
            // runs out. Keep known translucent leaf cards and lamp beams
            // out of the solid BLAS even then. Parsed material data wins.
            if(blended&&ref<0){
                if(label=="arboreahardwarebrush"&&p.className(ref)=="Shader"&&
                   (path=="plantlife.plantleafa_alphatwosided"||path=="plantlife.leaftexb_alphatwosided"))
                    *blended=true;
                if(label=="towerterrain"&&path=="general.towerlightconepanner"&&p.className(ref)=="TexPanner")
                    *blended=true;
            }
            const bool capture=tile&&ref<0&&label=="hammlabmaterials";
            if (!library.count(label)||(coverage&&deferred.erase(label))) {
                if (!remainingFiles || !safeName(package)) return neutral;
                --remainingFiles;
                library.try_emplace(label);
                if (ref>0) collect(p);
                else {
                    auto file=textureDir/(package+".utx");
                    if (!std::filesystem::exists(file)) file=localDir/(package+".utx");
                    // Mesh and animation packages may export their own skins.
                    if(worldTextures&&!std::filesystem::exists(file)){
                        for(const auto& candidate:{textureDir.parent_path()/"StaticMeshes"/(package+".usx"),
                                                 localDir/(package+".usx"),
                                                 textureDir.parent_path()/"Animations"/(package+".ukx"),
                                                 localDir/(package+".ut2")}){
                            if(std::filesystem::exists(candidate)){file=candidate;break;}
                        }
                    }
                    const auto n=std::filesystem::file_size(file);
                    if(n>((worldTextures?128u:64u)<<20))return neutral;
                    if(n<=remainingBytes)remainingBytes-=std::size_t(n);
                    else{
                        // The mesh's original bitmap can precede both a masked
                        // crown and a translucent FinalBlend skin override.
                        if(n>maskBytes)return neutral;
                        // A BSP albedo request cannot spend the mesh budget,
                        // but must not prevent a later opacity lookup.
                        if(!coverage){deferred.insert(label);return neutral;}
                        if(p.className(ref)!="Shader"&&p.className(ref)!="FinalBlend"&&std::none_of(p.imports.begin(),p.imports.end(),[&](const Entry& entry){
                            const auto& kind=p.names.at(entry.type);
                            if(!animatedUV(kind)&&kind!="FinalBlend")return false;
                            int root=entry.outer;
                            for(int d=0;d<8&&root<0&&root!=parent;d++)root=p.object(root).outer;
                            return root==parent;
                        }))return neutral;
                        maskBytes-=std::size_t(n);
                    }
                    if(worldTextures)collect(packages.try_emplace(label,file).first->second);
                    else collect(LevelPackage(file),capture);
                }
            }
            auto& palette=library.at(label);
            auto it=palette.find(path);
            if(it==palette.end())return neutral;
            if(tile&&worldTextures){
                auto& swatch=it->second;
                auto& leaf=swatch.diffuse?*swatch.diffuse:swatch;
                if(leaf.bitmap&&!leaf.tile.shape){
                    // UTX and USX can share a package name but assign
                    // different export numbers to the very same bitmap.
                    const auto file=packages.find(label);
                    const auto& src=file!=packages.end()?file->second:p;
                    const bool detail=tiles.count(label+"."+path)||path=="flauschgrau"||path=="sanitaer";
                    const int side=skyTextures?512:capture&&pixels.size()<(2u<<20)?1024:detail?256:
                                   pixels.size()<(2u<<20)?128:pixels.size()<(3u<<20)?64:32;
                    const int bitmap=leaf.bitmap;
                    leaf.bitmap=0;
                    if(bitmap<0){
                        auto rgb=color(src,bitmap,&leaf.tile);
                        if(leaf.color==neutral)leaf.color=rgb;
                    }else leaf.tile=image(src,src.object(bitmap),side);
                }
                *tile=leaf.tile;
            }
            else if(tile) {
                auto entry=tiles.find(label+"."+path);
                if(entry!=tiles.end())*tile=entry->second;
            }
            if(blended)*blended=it->second.blended;
            if(coverage)*coverage=&it->second.coverage;
            return it->second.color;
        } catch(const std::exception&) {}
        return neutral;
    }
};

// ULevel serializes its actor array and FURL immediately before the BSP
// reference. Use that exact export instead of editor brushes or the largest
// model. No reliance on asset names, the render list or zone visibility.
inline const Entry& worldModel(const LevelPackage& map) {
    for (std::size_t i=0;i<map.exports.size();++i) {
        if (map.className(int(i+1))!="Level") continue;
        auto r=map.reader(map.exports[i]);
        skipProperties(map,r);
        const auto count=r.u32(),capacity=r.u32();
        check(count<=capacity && count<=r.remaining() && count<=1'000'000);
        for(unsigned j=0;j<count;++j) r.compact();
        for(unsigned j=0;j<4;++j) r.nameString();
        for(auto options=r.count(1);options;--options) r.nameString();
        r.skip(8);
        const int model=r.compact();
        check(model>0 && map.className(model)=="Model");
        return map.object(model);
    }
    throw std::runtime_error("No level BSP in package");
}

// The dedicated, opaque material selects a mirror. Neither a coincident
// plane on another map nor an unrelated package with a matching leaf name
// should enable the reflection pass.
inline int mirrorTexture(const LevelPackage& map) {
    for(std::size_t i=0;i<map.imports.size();++i) {
        const auto& m=map.imports[i];
        if(map.names[m.name]!="RayMirror" || map.names[m.type]!="Texture" ||
           m.outer>=0 || std::size_t(-(m.outer+1))>=map.imports.size())continue;
        if(map.objectName(m.outer)=="HammLabMaterials" && map.className(m.outer)=="Package" &&
           !map.object(m.outer).outer)return -int(i+1);
    }
    return 0;
}

// The mesh is instanced only after BSP import. Its qualified import
// requests UVs early. Only a matching visible instance with a mirror
// skin may later create the physical reflection plane.
inline int bathroomMesh(const LevelPackage& map) {
    for(std::size_t i=0;i<map.imports.size();++i){
        const auto& m=map.imports[i];
        if(map.names[m.name]!="BadSpiegel"||map.names[m.type]!="StaticMesh"||
           m.outer>=0||std::size_t(-(m.outer+1))>=map.imports.size())continue;
        if(map.objectName(m.outer)=="PaydorHof"&&map.className(m.outer)=="Package"&&
           !map.object(m.outer).outer)return -int(i+1);
    }
    return 0;
}

struct SurfaceMapping {
    struct Vector { float x,y,z; };
    Vector base{},u{},v{};
    RayUV tile{};
    int mirror=-1;
    RayMirror::Finish finish=RayMirror::Silver;
    bool receiver=false,bedroomPlate=false;

    RayUV at(const RayVertex& point) const {
        if(!tile.shape)return {0,0,tile.offset,0};
        auto dot=[&](Vector dir) {
            return (point.x-base.x)*dir.x+(point.y-base.y)*dir.y+(point.z-base.z)*dir.z;
        };
        return {dot(u)*tile.u,dot(v)*tile.v,tile.offset,tile.shape};
    }
    void extend(std::vector<RayMirror>& panels,Vector normal,const RayVertex& point) {
        const float q=normal.x*normal.x+normal.y*normal.y+normal.z*normal.z;
        if(!(q>.99f && q<1.01f))return;
        if(mirror<0) {
            if(panels.size()>=64)return;
            mirror=int(panels.size());
            const float length=std::sqrt(q);
            panels.push_back({{normal.x/length,normal.y/length,normal.z/length},
                              -(normal.x*point.x+normal.y*point.y+normal.z*point.z)/length,
                              {point.x,point.y,point.z},{point.x,point.y,point.z}});
        }
        auto& m=panels[mirror];
        m.finish=finish;
        const float pos[]={point.x,point.y,point.z};
        for(unsigned j=0;j<3;++j) {
            m.lo[j]=std::min(m.lo[j],pos[j]);
            m.hi[j]=std::max(m.hi[j],pos[j]);
        }
    }
};

// The point source of a stock volcano torch sits almost inside the cup.
// Only give a light a finite shadow endpoint when its nearby emitter
// actually uses a flame sprite. Smoke, pickups and bare lamps stay point
// sources. Bound work even for a repeated or malformed reference.
inline void markTorch(const LevelPackage& map, Reader actor, RayMaterials& detail) {
    std::optional<Reader> sprites;
    float position[3]{};
    bool located=false;
    properties(map,actor,[&](const std::string& field,unsigned,Reader data){
        if(field=="Location"){
            for(auto& coord:position)coord=data.f32();
            located=true;
        }else if(field=="Emitters")sprites=data;
    });
    if(!located||!sprites)return;
    std::size_t nearest=detail.lights.size();
    float best=32.f*32.f;
    for(std::size_t i=0;i<detail.lights.size();++i){
        const auto& light=detail.lights[i];
        if(!light.radius)continue;
        float distance2=0;
        for(unsigned j=0;j<3;++j){
            float d=position[j]-light.position[j];
            distance2+=d*d;
        }
        if(distance2<best){best=distance2;nearest=i;}
    }
    if(nearest==detail.lights.size())return;
    auto count=std::min<std::size_t>(sprites->count(1),16);
    for(std::size_t i=0;i<count;++i){
        int ref=sprites->compact();
        if(ref<=0||map.className(ref)!="SpriteEmitter")continue;
        auto item=map.reader(map.object(ref));
        if(item.remaining()>4096)continue;
        bool flame=false;
        properties(map,item,[&](const std::string& field,unsigned,Reader data){
            if(field!="Texture")return;
            const auto& name=map.objectName(data.compact());
            flame=name=="SC_Flame1_T"||name=="SC_Flame2_T";
        });
        if(flame){
            detail.flameLights.resize(detail.lights.size());
            detail.flameLights[nearest]=1;
            return;
        }
    }
}

// The stock swinging LampHead in Lostfaith hangs 80 UU below its pivot.
// Light inside the lower cage can otherwise project the metal ribs across
// the whole floor. Reuse the torch's short, soft shadow endpoint only for
// the nearest steady light aligned with a visible, unmodified fixture.
inline void markLampHead(const LevelPackage& map, Reader actor, RayMaterials& detail) {
    float position[3]{};
    int mesh=0;
    bool located=false,modified=false;
    properties(map,actor,[&](const std::string& field,unsigned type,Reader data){
        if(field=="Location"){
            for(auto& coord:position)coord=data.f32();
            located=true;
        }else if(field=="StaticMesh")mesh=data.compact();
        else if(field=="bHidden"||field=="bOnlyOwnerSee")modified|=(type&128u)!=0;
        else if(field=="Rotation"||field=="PrePivot"||field=="DrawScale"||
                field=="DrawScale3D"||field=="Skins")modified=true;
    });
    if(!located||modified||mesh<=0||map.object(mesh).outer||map.objectName(mesh)!="LampHead"||
       map.className(mesh)!="StaticMesh")return;
    std::size_t nearest=detail.lights.size();
    float best=32.f*32.f;
    for(std::size_t i=0;i<detail.lights.size();++i){
        const auto& light=detail.lights[i];
        if(!light.radius)continue;
        const float dx=position[0]-light.position[0],dy=position[1]-light.position[1];
        const float drop=position[2]-light.position[2];
        if(dx*dx+dy*dy>8.f*8.f||drop<40.f||drop>90.f)continue;
        const float distance2=dx*dx+dy*dy+(drop-65.f)*(drop-65.f);
        if(distance2<best){best=distance2;nearest=i;}
    }
    if(nearest==detail.lights.size())return;
    detail.flameLights.resize(detail.lights.size());
    detail.flameLights[nearest]=1;
}

// Steady level lights remain present even when their actors are off screen.
// A zero radius identifies a direction to the sun instead of a position.
inline void reflectionLights(const LevelPackage& map,RayMaterials& detail) {
    auto& out=detail.lights;
    std::vector<Reader> emitters,fixtures;
    for(std::size_t i=0;i<map.exports.size() && out.size()<RayMaterials::maxLights;++i) {
        const auto& kind=map.className(int(i+1));
        const bool sun=kind=="Sunlight";
        if(!sun&&kind!="Light"&&kind!="Spotlight"&&kind!="Emitter"&&kind!="KActor")continue;
        const auto& entry=map.exports[i];
        try {
            auto r=map.reader(entry);
            if(entry.flags&0x02000000u) { // RF_HasStack
                const int node=r.compact();
                r.compact();
                r.skip(12);
                if(node)r.compact();
            }
            if(kind=="Emitter"||kind=="KActor"){
                auto& candidates=kind=="Emitter"?emitters:fixtures;
                if(candidates.size()<2048)candidates.push_back(r);
                continue;
            }
            RayLight light{};
            unsigned hue=0,saturation=255;
            // Gameplay.Spotlight inherits Engine.Light's 128 cone and
            // overrides LightEffect to LE_Spotlight. Many maps omit both.
            unsigned effect=kind=="Spotlight"?12:0,cone=128;
            float brightness=64,radius=64;
            bool steady=true,special=false;
            float pitch=0,yaw=0;
            properties(map,r,[&](const std::string& field,unsigned type,Reader data) {
                if(field=="Location") {
                    for(auto& coord:light.position) {
                        coord=data.f32();
                        check(std::abs(coord)<1.e7f);
                    }
                } else if(field=="Rotation"){
                    constexpr float unit=6.28318530718f/65536.f;
                    pitch=float(data.u32()&65535u)*unit;
                    yaw=float(data.u32()&65535u)*unit;
                } else if(field=="LightHue")hue=data.u8();
                else if(field=="LightSaturation")saturation=data.u8();
                else if(field=="LightRadius")radius=data.f32();
                else if(field=="LightBrightness")brightness=data.f32();
                else if(field=="LightType")steady&=data.u8()==1; // LT_Steady
                else if(field=="LightEffect"&&!sun)effect=data.u8();
                else if(field=="LightCone")cone=data.u8();
                else if(field=="bSpecialLit")special=(type&128u)!=0;
                else if(field=="bDynamicLight"||
                        field=="bDeleteMe"||field=="bPendingDelete")steady&=!(type&128u);
            });
            if(!steady || !(radius>0 && radius<=65535 && brightness>0 && brightness<=65535))continue;
            if(special){
                if(!sun&&detail.specialLights.size()<RayMaterials::maxLights)
                    detail.specialLights.push_back({light.position[0],light.position[1],light.position[2]});
                continue;
            }
            // AActor::WorldLightRadius uses 25 UU per radius increment.
            // Separate linear gain lets the shader adjust exposure once.
            light.radius=(radius+1.f)*25.f;
            if(sun){
                light.radius=0;
                light.position[0]=-std::cos(pitch)*std::cos(yaw);
                light.position[1]=-std::cos(pitch)*std::sin(yaw);
                light.position[2]=-std::sin(pitch);
            }else if(effect==8||effect==12){ // LE_StaticSpot, LE_Spotlight
                if(!cone)continue;
                light.cone[0]=std::cos(pitch)*std::cos(yaw);
                light.cone[1]=std::cos(pitch)*std::sin(yaw);
                light.cone[2]=std::sin(pitch);
                light.cone[3]=std::cos(float(cone)*(1.57079632679f/256.f));
            }else if(effect==13)light.cone[3]=-1.f;
            // LE_Cylinder is a steady map source. Omitting it here lets
            // SetLight add and remove it with individual visible meshes.
            else if(effect==17)light.cone[3]=-2.f;
            else if(effect!=0)continue;
            light.strength=brightness/255.f;
            // UE2 hue interpolates between RGB primaries at 0/85/170/255.
            // LightSaturation is the white component, 255 is pure white.
            const unsigned channel=(hue/85u)%3u;
            const float white=saturation/255.f,t=(hue%85u)/85.f;
            light.color[channel]=1.f-t*(1.f-white);
            light.color[(channel+1)%3]=white+t*(1.f-white);
            light.color[(channel+2)%3]=white;
            out.push_back(light);
        } catch(const std::exception&) {} // One unsupported lamp leaves the geometry usable.
    }
    for(auto emitter:emitters){
        try { markTorch(map,emitter,detail); }
        catch(const std::exception&) {} // Unknown particle data leaves the light unchanged.
    }
    for(auto fixture:fixtures){
        try { markLampHead(map,fixture,detail); }
        catch(const std::exception&) {} // Unknown mesh data leaves the light unchanged.
    }
}

inline void appendBsp(const LevelPackage& map,std::vector<RayVertex>& out,
                      std::size_t maxVertices,MaterialColors& colors,RayMaterials* materials=nullptr) {
    if(materials)*materials={};
    if (out.size()>=maxVertices) return;
    auto r=map.reader(worldModel(map));
    skipProperties(map,r);
    r.skip(41); // FBox + FSphere
    const auto vectorCount=r.count(12);
    auto vectors=r.slice(12*vectorCount);
    const auto pointCount=r.count(12);
    auto points=r.slice(12*pointCount);
    struct Node { float x,y,z; int first,surf,link[3]; unsigned count; bool visited=false; };
    const auto nodeCount=r.count(71);
    if (!nodeCount) return;
    std::vector<Node> nodes(nodeCount);
    for(auto& n:nodes) {
        n.x=r.f32();n.y=r.f32();n.z=r.f32();
        r.skip(13); // plane W, zone mask, node flags
        n.first=r.compact();n.surf=r.compact();
        for(auto& link:n.link)link=r.compact();
        r.compact();r.compact();
        r.skip(18);
        n.count=r.u8();
        r.skip(20);
    }
    struct Surface { int material,origin,u,v; unsigned flags,color=0; };
    std::vector<Surface> surfaces(r.count(31));
    for(auto& s:surfaces) {
        s.material=r.compact();s.flags=r.u32();
        s.origin=r.compact();r.compact(); // base point and normal
        s.u=r.compact();s.v=r.compact();
        r.compact();r.compact();
        r.skip(20);
    }
    const auto poolSize=r.count(2);
    std::size_t used=0;
    for(const auto& n:nodes) if(n.count>=3) {
        check(n.first>=0 && std::size_t(n.first)+n.count<=poolSize);
        used=std::max(used,std::size_t(n.first)+n.count);
    }
    // Old map revisions leave stale references in unused pool slots. Only
    // dereference the contiguous ranges owned by reachable BSP nodes.
    std::vector<int> refs(used);
    for(auto& index:refs) { index=r.compact(); r.compact(); }
    const auto originalSize=out.size();
    const int marker=materials?mirrorTexture(map):0;
    const bool bathroom=materials&&bathroomMesh(map);
    std::vector<SurfaceMapping> mappings;
    std::vector<RayMirror> metalPlates;
    RayMaterials detail;
    if(marker) {
        // Load the receiver package first, before other materials expend
        // the bounded external-file budget during BSP traversal.
        RayUV tile{};
        colors.color(map,marker,&tile);
    }
    if(bathroom)for(const auto& s:surfaces)colors.requestBathroomTile(map,s.material);
    const bool textured=materials&&colors.textured();
    // The laser texture spans more than one node. Accumulate the
    // footprint before creating a single emitter for the entire grid.
    int laser=0;
    RayVertex lo{1.e7f,1.e7f,0},hi{-1.e7f,-1.e7f,0};
    for(size_t i=0;i<map.imports.size();++i){
        const int ref=-int(i+1);
        if(map.objectName(ref)=="cf_FinalGrid"&&map.object(ref).outer<0&&
           map.objectName(map.object(ref).outer)=="cf_tex01"){
            laser=ref;
            break;
        }
    }
    if(marker||bathroom||textured){
        mappings.resize(surfaces.size());
        detail.coords.resize(originalSize);
    }
    try {
        std::vector<int> todo{0};
        while(!todo.empty() && maxVertices-out.size()>=3) {
            const auto idx=todo.back();todo.pop_back();
            auto& n=nodes.at(idx);
            if(n.visited)continue;
            n.visited=true;
            for(int next:n.link)if(next>=0)todo.push_back(next);
            if(n.count<3)continue;
            auto& s=surfaces.at(n.surf);
            // PF_Invisible, PF_FakeBackdrop and PF_Portal do not represent
            // physical occluders. All solid and semi-solid faces stay.
            if(s.flags & (1u|0x80u|0x04000000u))continue;
            if(!s.color) {
                if(!marker&&!bathroom&&!textured)s.color=colors.color(map,s.material);
                else {
                    auto& mapping=mappings[n.surf];
                    s.color=colors.color(map,s.material,&mapping.tile);
                    // Only opt the lab's water top and two inward safety glass faces
                    // into the mirror pass. Do not treat every shader in a map as glass.
                    mapping.receiver=marker&&s.material==marker;
                    const auto& name=map.objectName(s.material);
                    if(marker&&name=="SC_WaterShader1" && n.z>.999f){
                        mapping.receiver=true;
                        mapping.finish=RayMirror::Water;
                    }else if(marker&&name=="SafetyGlassShader" && std::abs(n.x)>.999f){
                        mapping.receiver=true;
                        mapping.finish=RayMirror::Glass;
                    }else if(bathroom&&n.x>.999f&&(s.flags&0x20u)&&name=="Metal"&&
                             s.material<0&&map.className(s.material)=="Texture"){
                        const auto package=map.object(s.material).outer;
                        mapping.bedroomPlate=package<0&&map.objectName(package)=="PaydorMaterials"&&
                            map.className(package)=="Package"&&!map.object(package).outer;
                        mapping.receiver=mapping.bedroomPlate;
                    }
                    auto axis=[&](Reader data,int index,SurfaceMapping::Vector& vec) {
                        if(std::size_t(index)>=data.remaining()/12)return false;
                        data.skip(std::size_t(index)*12);
                        vec={data.f32(),data.f32(),data.f32()};
                        return std::abs(vec.x)<1.e7f && std::abs(vec.y)<1.e7f && std::abs(vec.z)<1.e7f;
                    };
                    if(!axis(points,s.origin,mapping.base) || !axis(vectors,s.u,mapping.u) ||
                       !axis(vectors,s.v,mapping.v))mapping.tile={};
                    if(s.flags&0x00400000u)mapping.tile.offset|=0x80000000u; // PF_Unlit
                    else if(textured&&!mapping.tile.shape)mapping.tile.offset|=0x10000000u;
                }
            }
            auto vertex=[&](unsigned i) {
                const auto point=std::size_t(refs[n.first+i]);
                check(point<pointCount);
                auto src=points;
                src.skip(point*12);
                RayVertex v{src.f32(),src.f32(),src.f32(),s.color};
                check(std::abs(v.x)<1.e7f && std::abs(v.y)<1.e7f && std::abs(v.z)<1.e7f);
                return v;
            };
            const auto anchor=vertex(0);
            if(laser&&s.material==laser&&std::abs(n.z)>.999f){
                for(unsigned j=0;j<n.count;++j){
                    const auto p=vertex(j);
                    lo.x=std::min(lo.x,p.x);hi.x=std::max(hi.x,p.x);
                    lo.y=std::min(lo.y,p.y);hi.y=std::max(hi.y,p.y);
                    lo.z=p.z;
                }
                // cf_FinalGrid is a translucent, non-Z-writing overlay.
                // A solid BLAS triangle here closes the entire shaft and
                // prevents the same lines from illuminating the lower wall.
                continue;
            }
            auto prev=vertex(1);
            for(unsigned k=2;k<n.count && maxVertices-out.size()>=3;++k) {
                const auto next=vertex(k);
                const float ax=prev.x-anchor.x,ay=prev.y-anchor.y,az=prev.z-anchor.z;
                const float bx=next.x-anchor.x,by=next.y-anchor.y,bz=next.z-anchor.z;
                const float x=ay*bz-az*by,y=az*bx-ax*bz,z=ax*by-ay*bx;
                if(x*x+y*y+z*z>1.e-10f) {
                    const bool reversed=x*n.x+y*n.y+z*n.z<0;
                    out.push_back(anchor);
                    out.push_back(reversed?next:prev);
                    out.push_back(reversed?prev:next);
                    if(marker||bathroom||(textured&&out.size()<=MaterialColors::uvLimit)) {
                        auto& mapping=mappings[n.surf];
                        for(auto j=out.size()-3;j<out.size();++j) {
                            detail.coords.push_back(mapping.at(out[j]));
                            if(mapping.receiver && (mapping.finish!=RayMirror::Glass || n.x*anchor.x<0))
                                mapping.extend(mapping.bedroomPlate?metalPlates:detail.mirrors,
                                               {n.x,n.y,n.z},out[j]);
                        }
                    }
                }
                prev=next;
            }
        }
        // The bedroom mirror is the narrow semi-solid metal face between
        // two wooden rails. UE2 splits it into several BSP nodes. Match the
        // complete insert, leaving trim, other metal and default UVs intact.
        for(const auto& plate:metalPlates){
            if(plate.hi[0]-plate.lo[0]<.01f&&std::abs(plate.hi[1]-plate.lo[1]-34.16f)<.01f&&
               std::abs(plate.hi[2]-plate.lo[2]-100.04f)<.01f)detail.mirrors.push_back(plate);
        }
        if(!detail.mirrors.empty()) {
            std::stable_sort(detail.mirrors.begin(),detail.mirrors.end(),
                [](const auto& a,const auto& b){return a.finish<b.finish;});
        }
        if(bathroom||!detail.mirrors.empty())detail.texels=colors.texels();
        if(materials){
            reflectionLights(map,detail);
            if(hi.x-lo.x>=64&&hi.y-lo.y>=64&&detail.lights.size()<RayMaterials::maxLights){
                detail.lights.push_back({{.5f*(hi.x+lo.x),.5f*(hi.y+lo.y),lo.z},
                    260.f,{1.f,.044f,.017f},.98f,{.5f*(hi.x-lo.x),.5f*(hi.y-lo.y),64.f,-3.f}});
            }
            *materials=std::move(detail);
        }
    } catch(...) {
        out.resize(originalSize);
        throw;
    }
}

} // namespace utvk::level
