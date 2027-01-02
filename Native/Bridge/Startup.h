// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string_view>
#include <vector>
#if defined(_WIN32) && !defined(UTVK_VERSION_WIDE)
#include "VulkanVersion.h"
#endif

// The same startup image renders before the game's UI is available on all
// platforms. No access to game assets, font libraries, timers or other windows.
namespace utvk::splash {
enum class Stage : unsigned { Game, Vulkan, Scene, Frame };

namespace detail {
struct Caption { int width, height; const char* data; };
struct Translation { const char* code; Caption captions[4]; };
#include "StartupArtwork.inl"

template<typename Char> inline const Translation& translation(const Char* code) {
    if (code && code[0] && code[1] && code[2] && !code[3]) {
        for (const auto& entry : translations)
            if ((code[0] | 32) == entry.code[0] && (code[1] | 32) == entry.code[1] &&
                (code[2] | 32) == entry.code[2]) return entry;
    }
    return translations[0];
}

constexpr std::uint32_t rgba(int r, int g, int b) {
    return 0xff000000u | unsigned(r) | (unsigned(g) << 8) | (unsigned(b) << 16);
}
constexpr auto background = rgba(11, 16, 25);
constexpr auto mint = rgba(78, 232, 193);
inline void blend(std::uint32_t& dst, std::uint32_t src, unsigned alpha) {
    constexpr unsigned rb = 0xff00ff, g = 0xff00;
    dst = 0xff000000u |
        (((dst & rb) * (256 - alpha) + (src & rb) * alpha) >> 8 & rb) |
        (((dst & g) * (256 - alpha) + (src & g) * alpha) >> 8 & g);
}

class Canvas {
    int w, h;
    float scale;
    std::uint32_t* pixels;

public:
    Canvas(int width, int height, std::uint32_t* target)
        : w(width), h(height),
          scale(std::min({width / 550.f, height / 450.f, std::clamp(height / 1000.f, .78f, 3.f)})),
          pixels(target) {}

    void emblem() const {
        // A soft pool of light behind the launcher's two mint/blue polygons.
        const int half = std::min(int(scale * 430.f), w / 2);
        const int center = h / 2 - int(100 * scale);
        const float spacing = 1.f / scale;
        for (int y=std::max(0,center-half); y<std::min(h,center+half); ++y) {
            const float dy = (y-center+.5f) * spacing;
            const float v = dy / 2.5f + 21.f;
            const float outer = v * .5f;
            for (int x=w/2-half; x<w/2+half; ++x) {
                auto& pixel=pixels[y*w+x];
                const float dx = (x-w/2+.5f) * spacing;
                const float d = std::max(0.f, 1.f-(dx*dx + dy*dy*1.6f)/(430*430));
                const float light = d*d*d;
                const float dither=float((unsigned(y*w+x)*2654435761u)>>24) / 256.f;
                pixel = rgba(11+int(4*light+dither), 16+int(22*light+dither), 25+int(22*light+dither));
                if (dx < -66 || dx > 66 || v < -.5f || v > 42.5f) continue;
                // Coverage across the sloping edges. Coordinates match Ink.Symbol.
                const float u = dx / 2.5f + 26.f;
                const float border = std::min({v,42-v,u-outer,52-u-outer});
                const float gap = std::max(11+v*(14.f/29)-u,u-40+v*(15.f/29));
                auto coverage = [&](float distance) {
                    return unsigned(std::clamp(distance * scale * 2.5f + .5f, 0.f, 1.f)*256);
                };
                blend(pixel,mint,coverage(std::min(border,gap)));
                blend(pixel,rgba(78,150,178),coverage(std::min({v,u-18-v*(7.f/15),33-u-v*(8.f/15)})));
            }
        }
    }

    void label(const Caption& source, int offset, std::uint32_t color) const {
        std::vector<unsigned char> mask;
        mask.reserve(source.width * source.height);
        for (auto p=source.data; *p; ++p) {
            const int v = *p-'#'-(*p>'?')-(*p>'\\');
            if (v<30) mask.push_back(static_cast<unsigned char>(((v+1)*255+15)/31));
            else mask.insert(mask.end(),v%30+1,v<60 ? 0 : 255);
        }
        if (mask.size()!=std::size_t(source.width*source.height)) return;
        // Area filter the 2x artwork. Weight the fractional source pixels at
        // each edge so thin strokes retain their thickness at noninteger scales.
        const int width=std::max(1,int(source.width*scale*.5f+.5f));
        const int height=std::max(1,int(source.height*scale*.5f+.5f));
        const int left=(w-width)/2, top=(h-height)/2+int(offset*scale);
        for (int y=0;y<height;++y) {
            if (top+y<0 || top+y>=h) continue;
            const int y0=y*source.height, y1=y0+source.height;
            for (int x=0;x<width;++x) {
                if (left+x<0 || left+x>=w) continue;
                const int x0=x*source.width, x1=x0+source.width;
                int sum=0;
                for (int j=y0/height;j*height<y1;++j) {
                    const int dy=std::min(y1,(j+1)*height)-std::max(y0,j*height);
                    for (int i=x0/width;i*width<x1;++i) {
                        const int dx=std::min(x1,(i+1)*width)-std::max(x0,i*width);
                        sum+=mask[j*source.width+i]*dx*dy;
                    }
                }
                blend(pixels[(top+y)*w+left+x],color,unsigned(sum/(source.width*source.height)));
            }
        }
    }

    void version() const {
        // The build supplies the same VERSION string as VULKANVERSION. Draw
        // our own small monoline numerals so a release needs no new artwork.
        constexpr std::wstring_view text = L"v" UTVK_VERSION_WIDE;
        struct Point { int x,y; };
        static const std::initializer_list<Point> strokes[] = {
            {{3,0},{5,0},{7,1},{8,4},{8,8},{7,11},{5,12},{3,12},{1,11},{0,8},{0,4},{1,1},{3,0}},
            {{1,3},{5,0},{5,12}},
            {{0,2},{2,0},{6,0},{8,2},{8,4},{7,6},{1,10},{0,12},{8,12}},
            {{0,1},{2,0},{8,0},{3,5},{6,5},{8,7},{8,10},{6,12},{2,12},{0,11}},
            {{8,9},{0,9},{6,0},{6,12}},
            {{8,0},{1,0},{0,6},{2,5},{6,5},{8,7},{8,10},{6,12},{1,12}},
            {{7,0},{4,0},{2,1},{0,4},{0,10},{2,12},{6,12},{8,10},{8,7},{6,5},{2,5},{0,7}},
            {{0,0},{8,0},{2,12}},
            {{2,0},{6,0},{8,2},{8,4},{6,6},{2,6},{0,8},{0,10},{2,12},{6,12},{8,10},{8,8},{6,6},{2,6},{0,4},{0,2},{2,0}},
            {{1,12},{4,12},{6,11},{8,8},{8,2},{6,0},{2,0},{0,2},{0,5},{2,7},{6,7},{8,5}},
            {{0,3},{4,12},{8,3}}, // v
            {{1,11},{1,12}}       // .
        };
        auto advance = [](wchar_t c) { return c==L'.' ? 5 : 11; };
        int length = -3;
        for (auto c : text) length+=advance(c);
        float left=(w-length*scale)*.5f;
        const float top=h*.5f+74*scale;
        for (auto c : text) {
            const auto& stroke=strokes[c==L'v' ? 10 : c==L'.' ? 11 : c-L'0'];
            const int right=std::min(w,int(left+(advance(c)-2)*scale+1));
            const int bottom=std::min(h,int(top+13*scale+1));
            for (int y=std::max(0,int(top-scale-1));y<bottom;++y)
                for (int x=std::max(0,int(left-scale-1));x<right;++x) {
                    float nearest=100;
                    for (auto p=stroke.begin()+1;p!=stroke.end();++p) {
                        const auto a=p[-1], b=*p;
                        const float dx=(x+.5f-left)/scale-a.x, dy=(y+.5f-top)/scale-a.y;
                        const int u=b.x-a.x, v=b.y-a.y;
                        const float t=std::clamp((dx*u+dy*v)/(u*u+v*v),0.f,1.f);
                        const float rx=dx-u*t, ry=dy-v*t;
                        nearest=std::min(nearest,rx*rx+ry*ry);
                    }
                    const float coverage=std::clamp(.5f+scale*(.78f-std::sqrt(nearest)),0.f,1.f);
                    blend(pixels[y*w+x],rgba(127,183,181),unsigned(coverage*256));
                }
            left+=advance(c)*scale;
        }
    }

    void steps(unsigned stage) const {
        const int unit=std::max(1,int(scale*100+.5f)), gap=std::max(1,int(scale*5+.5f));
        const int left=(w-4*unit+gap)/2, top=h/2+int(scale*114);
        const int thickness=std::max(1,int(3*scale+.5f));
        for (int y=top; y<std::min(h,top+thickness); ++y)
            for (unsigned i=0;i<4;++i) {
                const int x=left+int(i)*unit;
                if (x>=0 && x+unit-gap<=w)
                    std::fill_n(pixels+y*w+x,unit-gap,i<=stage ? mint : rgba(45,64,78));
            }
    }
};
} // namespace detail

// An HDR swapchain takes linear RGBA16F. Match the 160-nit UI white in
// display.comp before the renderer has finished warming up its pipelines.
inline void writeScRGB(const std::vector<std::uint32_t>& pixels, std::uint16_t* out) {
    static const auto channels=[] {
        std::array<std::uint16_t,256> table{};
        for (unsigned i=1;i<table.size();++i) {
            const double s=i/255.;
            const double linear=s<=.04045 ? s/12.92 : std::pow((s+.055)/1.055,2.4);
            // All nonzero channels are normal half floats. frexp returns a
            // significand in [0.5, 1), including the implicit leading bit.
            int e=0;
            const double m=std::frexp(2*linear,&e);
            table[i]=std::uint16_t(((e+14)<<10)+std::lround((2*m-1)*1024));
        }
        return table;
    }();
    for (auto p:pixels) {
        *out++=channels[p&255];
        *out++=channels[(p>>8)&255];
        *out++=channels[(p>>16)&255];
        *out++=0x3c00; // opaque
    }
}

// Top-down RGBA8 bytes. The progress marks denote phases, never estimated time.
inline std::vector<std::uint32_t> render(int width, int height, const char* language,
                                       Stage stage=Stage::Game) noexcept {
    if (width<16 || height<16 || width>16384 || height>16384 ||
        width*height>64*1024*1024 || unsigned(stage)>3) return {};
    try {
        std::vector<std::uint32_t> pixels(std::size_t(width*height),detail::background);
        detail::Canvas frame(width,height,pixels.data());
        frame.emblem();
        frame.label(detail::title,-2,detail::rgba(238,244,251));
        frame.label(detail::credit,46,detail::rgba(169,185,203));
        frame.version();
        frame.steps(unsigned(stage));
        frame.label(detail::translation(language).captions[unsigned(stage)],150,detail::rgba(197,214,228));
        return pixels;
    } catch (...) {
        return {};
    }
}
template<typename Char> inline std::vector<std::uint32_t> render(int width, int height,
        const Char* language, Stage stage=Stage::Game) noexcept {
    return render(width,height,detail::translation(language).code,stage);
}
} // namespace utvk::splash
