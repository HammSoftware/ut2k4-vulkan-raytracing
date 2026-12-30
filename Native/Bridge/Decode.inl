// Included inside namespace urgl. Input is UrGLDrv's tightly packed mips,
// output is native BC blocks or VK_FORMAT_R8G8B8A8_UNORM on little-endian Windows.
// Byte loads also work for unaligned package data and cropped edge blocks.
namespace texdecode {
using Byte = std::uint8_t;
using Pixel = std::uint32_t;
inline Pixel pack(unsigned r, unsigned g, unsigned b, unsigned a=255u) {
    return r | (g<<8) | (b<<16) | (a<<24);
}
inline unsigned word(const Byte* p) {
    return p[0] | (unsigned(p[1]) << 8);
}
inline Pixel rgb565(unsigned v) {
    const unsigned r=v>>11, g=(v>>5)&63, b=v&31;
    return pack((r<<3)|(r>>2), (g<<2)|(g>>4), (b<<3)|(b>>2));
}
inline Pixel mixColor(Pixel a, Pixel b, unsigned wa, unsigned wb) {
    Pixel result=0xff000000u;
    for (unsigned n=0;n<24;n+=8)
        result|=((((a>>n)&255)*wa+((b>>n)&255)*wb)/(wa+wb))<<n;
    return result;
}
struct AlphaBlock {
    unsigned level[8]{};
    std::uint64_t selectors=0;
    void read(const Byte* src) {
        const unsigned a=src[0], b=src[1], steps=a>b?7u:5u;
        level[0]=a;
        level[1]=b;
        level[6]=0;
        level[7]=255;
        for (unsigned n=1;n<steps;++n)
            level[n+1]=((steps-n)*a+n*b)/steps;
        selectors=0;
        for (unsigned n=0;n<6;++n)
            selectors|=std::uint64_t(src[n+2])<<(8*n);
    }
    unsigned get(unsigned i) const {
        return level[(selectors>>(3*i))&7u];
    }
};
inline void decodeBlock(TexFormat fmt, const Byte* src, Pixel* dst, int stride, int cols, int rows) {
    const bool bc=fmt==TexFormat::BC4 || fmt==TexFormat::BC5;
    AlphaBlock a,b;
    if (bc || fmt==TexFormat::DXT5) a.read(src);
    if (fmt==TexFormat::BC5) b.read(src+8);
    Pixel colors[4]{};
    const Byte* rgb=src+(fmt==TexFormat::DXT1 || bc ? 0 : 8);
    if (!bc) {
        const unsigned c0=word(rgb),c1=word(rgb+2);
        colors[0]=rgb565(c0);
        colors[1]=rgb565(c1);
        // BC2 and BC3 always use the four-colour mode.
        if (fmt==TexFormat::DXT1 && c0<=c1) {
            colors[2]=mixColor(colors[0],colors[1],1,1);
            colors[3]=0;
        } else {
            colors[2]=mixColor(colors[0],colors[1],2,1);
            colors[3]=mixColor(colors[0],colors[1],1,2);
        }
    }
    for (int y=0;y<rows;++y) for (int x=0;x<cols;++x) {
        const unsigned i=unsigned(4*y+x);
        Pixel value;
        if (bc) {
            const unsigned r=a.get(i);
            value=fmt==TexFormat::BC4 ? pack(r,r,r) : pack(r,b.get(i),0);
        } else {
            value=colors[(rgb[4+y]>>(2*x))&3];
            if (fmt==TexFormat::DXT3 || fmt==TexFormat::DXT5) {
                unsigned alpha=fmt==TexFormat::DXT3 ?
                    ((src[i/2]>>((i&1)*4))&15u)*17u : a.get(i);
                value=(value&0x00ffffffu)|(alpha<<24);
            }
        }
        dst[y*stride+x]=value;
    }
}
inline bool validExtent(int w,int h) {
    return w>0 && h>0 && w<=16384 && h<=16384 && std::size_t(w)*h<=8192u*8192u;
}
inline bool validMip(const MipData& mip,int w,int h) {
    return mip.data && mip.size && (!mip.width || mip.width==w) && (!mip.height || mip.height==h);
}
inline bool opaqueBlock(TexFormat format,const Pixel* p) {
    if(format==TexFormat::DXT1) {
        // Only selector 3 in three-colour mode can be transparent.
        return (p[0]&65535u)>(p[0]>>16) || !(p[1]&(p[1]>>1)&0x55555555u);
    }
    if(format==TexFormat::DXT3)return (p[0]&p[1])==0xffffffffu;
    const unsigned a=p[0]&255u,b=(p[0]>>8)&255u;
    const auto selectors=(std::uint64_t(p[1])<<16)|(p[0]>>16);
    // DXT5 uses 16 three-bit selectors. In eight-alpha mode only
    // endpoint 0 can reach 255. In six-alpha mode 7 is always white.
    if(a>b)return a==255 && !selectors;
    if(b!=255)return selectors==0xffffffffffffull;
    constexpr std::uint64_t lowBits=0x249249249249ull;
    // Equal white endpoints permit every index except 6 (110).
    if(a==255)return !(~selectors&(selectors>>1)&(selectors>>2)&lowBits);
    // Otherwise indices 1 and 7 have a set low bit and equal upper bits.
    return !((~selectors|((selectors>>1)^(selectors>>2)))&lowBits);
}
inline bool opaqueBC(TexFormat format,const Pixel* blocks,int w,int h) {
    const unsigned stride=format==TexFormat::DXT1?2:4;
    for(int y=0;y<h;y+=4)for(int x=0;x<w;x+=4,blocks+=stride) {
        if(opaqueBlock(format,blocks))continue;
        if(x+4<=w && y+4<=h)return false;
        // Padding selectors outside a cropped edge do not contribute.
        // Only expand the suspect block, never the entire mip.
        const int cols=std::min(w-x,4),rows=std::min(h-y,4);
        Pixel edge[16];
        decodeBlock(format,reinterpret_cast<const Byte*>(blocks),edge,cols,cols,rows);
        for(int i=0;i<cols*rows;++i)if((edge[i]>>24)!=255)return false;
    }
    return true;
}
inline bool packBC(const TextureUploadDesc& desc,std::vector<std::uint32_t>& blocks,
                   bool& opaque,unsigned& levels) {
    blocks.clear();
    opaque=false;
    levels=0;
    if(desc.isCubemap || desc.numMips<2)return false;
    const auto format=desc.format;
    if(format!=TexFormat::DXT1 && format!=TexFormat::DXT3 && format!=TexFormat::DXT5)return false;
    const auto* chain=desc.mips[0];
    const int w=chain->width?chain->width:desc.width,h=chain->height?chain->height:desc.height;
    if(!validExtent(w,h))return false;
    const unsigned words=format==TexFormat::DXT1?2:4;
    std::size_t sizes[kMaxTexMips],total=0;
    unsigned n=0;
    // Validate the contiguous prefix before allocating or reading data.
    while(n<kMaxTexMips && n<unsigned(desc.numMips)) {
        const int mw=std::max(1,w>>n),mh=std::max(1,h>>n);
        const auto count=std::size_t((mw+3)/4)*((mh+3)/4)*words;
        if(!validMip(chain[n],mw,mh) || chain[n].size<count*sizeof(Pixel))break;
        sizes[n++]=count;
        total+=count;
        if(mw==1 && mh==1)break;
    }
    if(n<2)return false;
    blocks.resize(total);
    auto* out=blocks.data();
    opaque=true;
    for(unsigned i=0;i<n;++i) {
        std::memcpy(out,chain[i].data,sizes[i]*sizeof(Pixel));
        if(opaque)opaque=opaqueBC(format,out,std::max(1,w>>i),std::max(1,h>>i));
        out+=sizes[i];
    }
    levels=n;
    return true;
}
inline bool appendMip(TexFormat format, const MipData& mip, int w, int h, std::vector<Pixel>& rgba,
                      std::size_t capacity=0) {
    if (!validMip(mip,w,h)) return false;
    const std::size_t count=std::size_t(w)*h;
    std::size_t pixelBytes=0,blockBytes=0;
    switch (format) {
    case TexFormat::RGBA8: pixelBytes=4;break;
    case TexFormat::RGB8: pixelBytes=3;break;
    case TexFormat::RG8:
    case TexFormat::G16: pixelBytes=2;break;
    case TexFormat::L8: pixelBytes=1;break;
    case TexFormat::DXT1:
    case TexFormat::BC4: blockBytes=8;break;
    case TexFormat::DXT3:
    case TexFormat::DXT5:
    case TexFormat::BC5: blockBytes=16;break;
    default: return false;
    }
    const std::size_t bytes=blockBytes ? std::size_t((w+3)/4)*((h+3)/4)*blockBytes : count*pixelBytes;
    if (mip.size<bytes) return false;
    if (capacity) rgba.reserve(capacity);
    const auto offset=rgba.size();
    rgba.resize(offset+count);
    auto* dst=rgba.data()+offset;
    auto src=static_cast<const Byte*>(mip.data);
    if (blockBytes) {
        for (int y=0;y<h;y+=4) for (int x=0;x<w;x+=4) {
            decodeBlock(format,src,dst+y*w+x,w,w-x<4?w-x:4,h-y<4?h-y:4);
            src+=blockBytes;
        }
    } else {
        for (std::size_t i=0;i<count;++i) {
            auto& pixel=dst[i];
            switch (format) {
            // UE2's TEXF_RGBA8 is BGRA in memory.
            case TexFormat::RGBA8: pixel=pack(src[2],src[1],src[0],src[3]);break;
            case TexFormat::RGB8: pixel=pack(src[0],src[1],src[2]);break;
            case TexFormat::RG8: pixel=pack(src[0],src[1],0);break;
            default: {
                const unsigned v=format==TexFormat::G16 ? (word(src)+128)/257 : src[0];
                pixel=pack(v,v,v);
                break;
            }
            }
            src+=pixelBytes;
        }
    }
    return true;
}
} // namespace texdecode

inline bool decodeRGBA(const TextureUploadDesc& desc, std::vector<std::uint32_t>& rgba, int& width, int& height,
                       bool includeMips=false) {
    width=height=0;
    rgba.clear();
    const auto& mip=desc.mips[0][0];
    const int w=mip.width?mip.width:desc.width;
    const int h=mip.height?mip.height:desc.height;
    if (desc.numMips<=0 || !texdecode::validExtent(w,h)) return false;
    // Reserve the packed chain once, after validating the first level.
    std::size_t capacity=std::size_t(w)*h;
    int levels=1;
    if (includeMips) {
        int mw=w,mh=h;
        while (levels<desc.numMips && levels<int(kMaxTexMips) && (mw>1 || mh>1)) {
            if (mw>1) mw/=2;
            if (mh>1) mh/=2;
            capacity+=std::size_t(mw)*mh;
            ++levels;
        }
    }
    if (!texdecode::appendMip(desc.format,mip,w,h,rgba,capacity)) return false;
    // Keep only the contiguous, valid prefix. Engine textures can start
    // below their authored top level or stop before reaching 1x1.
    for (int i=1;i<levels;++i) {
        const int mw=std::max(1,w>>i),mh=std::max(1,h>>i);
        if (!texdecode::appendMip(desc.format,desc.mips[0][i],mw,mh,rgba)) break;
    }
    width=w;
    height=h;
    return true;
}
