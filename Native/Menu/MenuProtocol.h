#pragma once
// UTF-8/ASCII wire protocol shared with VulkanMenu.VulkanPanel (versions 1-3).
// Pure C++17. No UE, Vulkan, NVIDIA headers or fallback feature provider.
#include <cstdint>
#include <string>
#include <string_view>

namespace utvk::menu {

enum Feature : std::uint32_t {
    Quality = 1u, Balanced = 2u, Performance = 4u, UltraPerformance = 8u,
    DLAA = 16u, Frame2x = 32u, Frame4x = 64u, RTGI = 128u, RTAO = 256u,
    Reflections = 512u
};
inline constexpr std::uint32_t nvidiaVendor = 0x10de, amdVendor=0x1002, intelVendor=0x8086;
inline constexpr std::uint32_t nvidiaFeatures = Quality | Balanced | Performance |
                                                UltraPerformance | DLAA | Frame2x | Frame4x;
inline constexpr std::uint32_t portableFeatures=Quality|Balanced|Performance|DLAA|Frame2x;
constexpr std::uint32_t scalingMask(std::uint32_t vendor) noexcept {
    return vendor==nvidiaVendor ? nvidiaFeatures :
        (vendor==amdVendor || vendor==intelVendor) ? portableFeatures : 0;
}
inline constexpr std::uint32_t legacyFeatures = nvidiaFeatures | RTGI | RTAO;
inline constexpr std::uint32_t knownFeatures = legacyFeatures | Reflections;

// Supply only modes confirmed for this adapter AND current render configuration.
// A vendor ID never grants a feature, including Frame Generation.
struct Capabilities {
    std::uint32_t vendor = 0;
    std::uint32_t features = 0;
    constexpr bool valid() const noexcept {
        return vendor != 0 && vendor <= 65535 && !(features & ~knownFeatures)
            && !(features & nvidiaFeatures & ~scalingMask(vendor));
    }
};

enum class SR : std::uint8_t { off=0, quality=1, balanced=2, performance=3, ultraPerformance=4, dlaa=5 };
enum class FG : std::uint8_t { off=0, x2=2, x4=4 };

struct Settings {
    SR sr = SR::off;
    FG fg = FG::off;
    bool rtgi = false, rtao = false, reflections = false;
    unsigned bounces = 2;
};
constexpr bool operator==(Settings a, Settings b) noexcept {
    return a.sr==b.sr && a.fg==b.fg && a.rtgi==b.rtgi && a.rtao==b.rtao
        && a.reflections==b.reflections && a.bounces==b.bounces;
}
constexpr bool supported(Capabilities caps, Settings s) noexcept {
    if (!caps.valid() || s.bounces<1 || s.bounces>4) return false;
    const auto sr = static_cast<unsigned>(s.sr);
    if (sr > 5 || (sr && !(caps.features & (1u << (sr-1))))) return false;
    if (!sr && s.fg != FG::off) return false;
    if (s.fg != FG::off && !(s.fg==FG::x2 && (caps.features & Frame2x))
                         && !(s.fg==FG::x4 && (caps.features & Frame4x))) return false;
    return (!s.rtgi || (caps.features & RTGI)) && (!s.rtao || (caps.features & RTAO))
        && (!s.reflections || (caps.features & Reflections));
}

enum class Action { unrelated, invalid, unavailable, status, apply };
struct Request {
    Action action = Action::unrelated;
    Settings settings{};
    unsigned version = 1;
};

namespace detail {
template<class Char>
constexpr bool prefix(std::basic_string_view<Char> text, std::string_view expected) noexcept {
    if (text.size() < expected.size()) return false;
    for (std::size_t n=0; n<expected.size(); ++n)
        if (text[n] != Char(expected[n])) return false;
    return true;
}
template<class Char>
constexpr Request parse(std::basic_string_view<Char> line, Capabilities caps) noexcept {
    constexpr std::string_view command="VULKANMENU";
    constexpr std::string_view status="VULKANMENU STATUS ";
    constexpr std::string_view apply="VULKANMENU APPLY ";
    if (!prefix(line,command) || (line.size()>command.size() && line[command.size()] != ' '))
        return {};
    const bool query=prefix(line,status);
    if (!query && !prefix(line,apply)) return {Action::invalid,{}};
    line.remove_prefix(query ? status.size() : apply.size());
    if (line.empty() || line[0]<'1' || line[0]>'3') return {Action::invalid,{}};
    const unsigned version=unsigned(line[0]-'0');
    const Request invalid{Action::invalid,{},version};
    if (query) {
        if (line.size()!=1) return invalid;
        return {caps.valid() ? Action::status : Action::unavailable,{},version};
    }
    // Four single-digit modes in v1. V2 adds reflections, v3 adds bounces.
    if (line.size()!=9u+2u*(version-1) || line[1]!=' ') return invalid;
    line.remove_prefix(2);
    if (line[1]!=' ' || line[3]!=' ' || line[5]!=' ' || line[0]<'0' || line[0]>'5'
        || (line[2]!='0' && line[2]!='2' && line[2]!='4')
        || (line[4]!='0' && line[4]!='1') || (line[6]!='0' && line[6]!='1')
        || (version>=2 && (line[7]!=' ' || (line[8]!='0' && line[8]!='1')))
        || (version==3 && (line[9]!=' ' || line[10]<'1' || line[10]>'4')))
        return invalid;
    // Version 1 predates the switch and always rendered supported mirrors.
    Settings s{static_cast<SR>(line[0]-'0'), static_cast<FG>(line[2]-'0'), line[4]=='1', line[6]=='1',
               version>=2 ? line[8]=='1' : (caps.features & Reflections)!=0};
    if (version==3) s.bounces=unsigned(line[10]-'0');
    if (!supported(caps,s)) return {Action::unavailable,{},version};
    return {Action::apply,s,version};
}
} // namespace detail

// Pass the original command, before consuming any token in the UE adapter.
// Unrelated commands must continue through its standard Exec path.
constexpr Request parse(std::string_view line, Capabilities caps) noexcept {
    return detail::parse(line,caps);
}
constexpr Request parse(std::wstring_view line, Capabilities caps) noexcept {
    return detail::parse(line,caps);
}
constexpr Request parse(std::u16string_view line, Capabilities caps) noexcept {
    return detail::parse(line,caps);
}

// Decode a saved request using the union of all known modes. This is
// independent of the current adapter and cannot authorize a live request.
constexpr Request preference(std::u16string_view command,Capabilities actual) noexcept {
    auto request=parse(command,{nvidiaVendor,knownFeatures});
    if(request.version==1)request.settings.reflections=(actual.features & Reflections)!=0;
    return request;
}

// Call only after querying current adapter capabilities and active settings.
// For apply the adapter must recheck the complete combination, activate it,
// save it, and pass in the read-back state. This header never applies settings.
inline std::string reply(Request request, Capabilities caps, Settings active, bool committed=false) {
    if (request.action==Action::unrelated) return {};
    const std::string tag="VKM"+std::to_string(request.version)+" ";
    if (request.action==Action::invalid) return tag+"INVALID";
    if (request.action==Action::unavailable || !supported(caps,active)) return tag+"UNAVAILABLE";
    if (request.action==Action::status) {
        const auto mask=request.version>=2 ? caps.features : caps.features & legacyFeatures;
        return tag + std::to_string(caps.vendor) + " " + std::to_string(mask)
             + " " + std::to_string(static_cast<unsigned>(active.sr))
             + " " + std::to_string(static_cast<unsigned>(active.fg))
             + (active.rtgi ? " 1" : " 0") + (active.rtao ? " 1" : " 0")
             + (request.version>=2 ? (active.reflections ? " 1" : " 0") : "")
             + (request.version==3 ? " "+std::to_string(active.bounces) : "");
    }
    if (request.action==Action::apply && committed && request.settings==active) return tag+"OK";
    return tag+"ERROR";
}
} // namespace utvk::menu
