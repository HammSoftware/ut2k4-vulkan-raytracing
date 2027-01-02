#include "MenuProtocol.h"
#include <iostream>

using namespace utvk::menu;

constexpr Capabilities full{0x10de,1023};
constexpr auto statusRequest=parse("VULKANMENU STATUS 1",full);
constexpr auto status2=parse(u"VULKANMENU STATUS 2",full);
constexpr auto status3=parse(u"VULKANMENU STATUS 3",full);
constexpr auto reflect4=parse(L"VULKANMENU APPLY 3 0 0 0 0 1 4",{4098,512});
constexpr auto applyRequest=parse(L"VULKANMENU APPLY 1 5 4 1 1",full);
constexpr auto reflectOnly=parse(u"VULKANMENU APPLY 2 0 0 0 0 1",{4098,512});
constexpr auto lightsOnly=parse(L"VULKANMENU APPLY 2 0 0 1 1 0",{4098,896});
static_assert(statusRequest.action==Action::status);
static_assert(status2.action==Action::status && status2.version==2);
static_assert(status3.action==Action::status && status3.version==3);
static_assert(reflect4.action==Action::apply && reflect4.settings==Settings{SR::off,FG::off,false,false,true,4});
static_assert(reflectOnly.settings.bounces==2 && applyRequest.settings.bounces==2);
static_assert(!supported(full,{SR::off,FG::off,false,false,true,0}));
static_assert(!supported(full,{SR::off,FG::off,false,false,true,5}));
static_assert(applyRequest.action==Action::apply);
static_assert(applyRequest.settings==Settings{SR::dlaa,FG::x4,true,true,true});
static_assert(reflectOnly.action==Action::apply && reflectOnly.settings==Settings{SR::off,FG::off,false,false,true});
static_assert(lightsOnly.action==Action::apply && lightsOnly.settings==Settings{SR::off,FG::off,true,true,false});
static_assert(parse("VULKANMENU APPLY 2 0 0 0 0 1",{4318,511}).action==Action::unavailable);
static_assert(parse(u"VULKANMENU APPLY 1 1 2 0 0",{4318,33}).action==Action::apply);
static_assert(parse("VULKANMENU APPLY 1 0 4 0 0",{4318,32}).action==Action::unavailable);
static_assert(parse("VULKANMENU STATUS 1",{}).action==Action::unavailable);
static_assert(parse("VULKANMENU APPLY 3 5 2 1 1 1 3",{amdVendor,951}).action==Action::apply);
static_assert(parse("VULKANMENU APPLY 3 2 2 0 0 0 2",{intelVendor,55}).action==Action::apply);
static_assert(!Capabilities{intelVendor,65}.valid()&&!Capabilities{amdVendor,65}.valid());
static_assert(!Capabilities{0x1234,1}.valid());
static_assert(preference(u"VULKANMENU APPLY 3 2 4 0 1 1 3",{intelVendor,951}).settings.sr==SR::balanced);
static_assert(!supported({intelVendor,951},preference(u"VULKANMENU APPLY 3 2 4 0 1 1 3",{intelVendor,951}).settings));
static_assert(!Capabilities{65536,0}.valid());
static_assert(!Capabilities{4318,1024}.valid());
static_assert(!supported(full,{static_cast<SR>(255),FG::off,false,false}));
static_assert(!supported(full,{SR::off,static_cast<FG>(1),false,false}));

#define REQUIRE(expr) do { if (!(expr)) { std::cerr << "Failed at line " << __LINE__ << '\n'; return 1; } } while (false)
int main() {
    REQUIRE(reply(statusRequest,full,applyRequest.settings)=="VKM1 4318 511 5 4 1 1");
    REQUIRE(reply(applyRequest,full,applyRequest.settings,true)=="VKM1 OK");
    REQUIRE(reply(applyRequest,full,applyRequest.settings)=="VKM1 ERROR");
    REQUIRE(reply(applyRequest,full,{},true)=="VKM1 ERROR");
    REQUIRE(reply(applyRequest,{4318,32},applyRequest.settings,true)=="VKM1 UNAVAILABLE");
    REQUIRE(reply(statusRequest,{4098,384},{SR::off,FG::off,true,false})=="VKM1 4098 384 0 0 1 0");
    REQUIRE(reply(statusRequest,{4098,512},reflectOnly.settings)=="VKM1 4098 0 0 0 0 0");
    REQUIRE(reply(status2,{4098,512},reflectOnly.settings)=="VKM2 4098 512 0 0 0 0 1");
    REQUIRE(reply(reflectOnly,{4098,512},reflectOnly.settings,true)=="VKM2 OK");
    REQUIRE(reply(reflectOnly,{4098,512},{},true)=="VKM2 ERROR");
    REQUIRE(reply(lightsOnly,{4098,896},{SR::off,FG::off,true,true,true},true)=="VKM2 ERROR");
    REQUIRE(reply(parse("VULKANMENU STATUS 2",{}),{},{})=="VKM2 UNAVAILABLE");
    REQUIRE(reply(parse("VULKANMENU APPLY 2 0 0 0 0 1",{4098,0}),{4098,0},{})=="VKM2 UNAVAILABLE");
    REQUIRE(reply(parse("VULKANMENU APPLY 2 0 0 0 0",full),full,{})=="VKM2 INVALID");
    REQUIRE(reply(parse("GETRES",full),full,{}).empty());
    REQUIRE(parse("VULKANMENU2 STATUS 1",full).action==Action::unrelated);
    REQUIRE(reply(status2,{4098,512},reflect4.settings)=="VKM2 4098 512 0 0 0 0 1");
    REQUIRE(reply(status3,{4098,512},reflectOnly.settings)=="VKM3 4098 512 0 0 0 0 1 2");
    REQUIRE(reply(reflect4,{4098,512},reflectOnly.settings,true)=="VKM3 ERROR");
    REQUIRE(reply(parse("VULKANMENU APPLY 3 0 0 0 0 1 4",{4098,0}),{4098,0},{})=="VKM3 UNAVAILABLE");
    REQUIRE(reply(parse("VULKANMENU APPLY 3 0 0 0 0 1 5",full),full,{})=="VKM3 INVALID");
    for (auto line : {"VULKANMENU", "VULKANMENU STATUS 4", "VULKANMENU STATUS 1 ",
                      "VULKANMENU STATUS 3 ", "VULKANMENU APPLY 3 0 0 0 0 1",
                      "VULKANMENU APPLY 3 0 0 0 0 1 0", "VULKANMENU APPLY 3 0 0 0 0 1 02",
                      "VULKANMENU APPLY 3 0 0 0 0 1 4|QUIT", "VULKANMENU APPLY 3 0 0 0 0 1x4",
                      "VULKANMENU APPLY 3 0 0 0 0 2 2", "VULKANMENU APPLY 2 0 0 0 0 1 2",
                      "VULKANMENU STATUS 2 ", "VULKANMENU APPLY 2", "VULKANMENU APPLY 1 0 0 0 0 1",
                      "VULKANMENU APPLY 2 0 0 0 0 2", "VULKANMENU APPLY 2 0 0 0 0 1|QUIT",
                      "VULKANMENU APPLY 2 0 0 0 0 1 ", "VULKANMENU APPLY 2 0 0 0 0\t1",
                      "VULKANMENU APPLY 1 0 2 0", "VULKANMENU APPLY 1 0 2 0 0|QUIT",
                      "VULKANMENU APPLY 1 0 2 0 0\n", "VULKANMENU APPLY 1 0 3 0 0",
                      "VULKANMENU APPLY 1 6 0 0 0", "VULKANMENU APPLY 1 2 0 0 2",
                      "VULKANMENU APPLY 1 0 0 2 0", "VULKANMENU APPLY 1 0 0 1 10",
                      "VULKANMENU APPLY 1 0\t0 1 1", "VULKANMENU APPLY 1 0 0 1 A"}) {
        REQUIRE(parse(line,full).action==Action::invalid);
    }
    REQUIRE(parse(std::string_view("VULKANMENU STATUS 1\0x",21),full).action==Action::invalid);
    REQUIRE(parse(L"VULKANMENU APPLY 1 0 2 0 \u0130",full).action==Action::invalid);

    // All three protocol versions, two adapter families, all 10-bit masks
    // and every combination of syntactically valid settings.
    unsigned count=0;
    for (unsigned vendor : {4318u,4098u,32902u,1234u}) for (unsigned mask=0;mask<=1023;++mask)
    for (unsigned sr=0;sr<=5;++sr) for (unsigned fg : {0u,2u,4u})
    for (unsigned gi=0;gi<2;++gi) for (unsigned ao=0;ao<2;++ao) {
        const Capabilities caps{vendor,mask};
        constexpr unsigned srFlag[]={0,1,2,4,8,16};
        constexpr unsigned fgFlag[]={0,0,32,0,64};
        const unsigned needed=srFlag[sr] | fgFlag[fg] | (gi*128) | (ao*256);
        const bool available=(vendor==4318 || ((vendor==4098 || vendor==32902) ? !(mask&72) : mask%128==0)) && (mask&needed)==needed && (sr||!fg);
        const auto text=std::to_string(sr)+" "+std::to_string(fg)+" "+std::to_string(gi)+" "+std::to_string(ao);
        const auto r=parse("VULKANMENU APPLY 1 "+text,caps);
        REQUIRE(r.action==(available?Action::apply:Action::unavailable));
        if (available) {
            REQUIRE(reply(r,caps,r.settings,true)=="VKM1 OK");
            REQUIRE(r.settings.reflections==bool(mask&512));
            REQUIRE(reply(statusRequest,caps,r.settings)=="VKM1 "+std::to_string(vendor)+" "+std::to_string(mask&511)+" "+text);
        }
        ++count;
        for(unsigned mirrors : {0u,1u}) {
            const auto payload=text+" "+std::to_string(mirrors);
            const auto req=parse("VULKANMENU APPLY 2 "+payload,caps);
            const bool valid=available && (!mirrors || (mask&512));
            REQUIRE(req.version==2 && req.action==(valid ? Action::apply : Action::unavailable));
            if(valid) {
                REQUIRE(reply(req,caps,req.settings,true)=="VKM2 OK");
                REQUIRE(reply(status2,caps,req.settings)=="VKM2 "+std::to_string(vendor)+" "+std::to_string(mask)+" "+payload);
            }
            ++count;
            for(unsigned n=1;n<=4;++n) {
                const auto fields=payload+" "+std::to_string(n);
                const auto v3=parse("VULKANMENU APPLY 3 "+fields,caps);
                REQUIRE(v3.version==3 && v3.action==(valid ? Action::apply : Action::unavailable));
                if(valid) {
                    REQUIRE(v3.settings.bounces==n);
                    REQUIRE(reply(v3,caps,v3.settings,true)=="VKM3 OK");
                    REQUIRE(reply(status3,caps,v3.settings)=="VKM3 "+std::to_string(vendor)+" "+std::to_string(mask)+" "+fields);
                }
                ++count;
            }
        }
    }
    std::cout << "Protocol tests passed. " << count << " adapter, feature and settings combinations.\n";
}
