// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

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
