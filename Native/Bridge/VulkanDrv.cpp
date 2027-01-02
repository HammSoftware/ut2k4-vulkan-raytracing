// SPDX-License-Identifier: MPL-2.0
// Adapted from UrGLDrv v0.3.6 by urPackage contributors.
// https://github.com/urpackage-org/UrGLDrv/blob/v0.3.6/src/abi/win64_3374/UrGLRenderDevice.cpp
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// VulkanDrv.VulkanRenderDevice for OldUnreal UT2004 v3374, Windows x86-64.
//
// The URenderDevice vtables exported by Engine.dll are cloned and the device slots replaced.
// Under the MSVC x64 ABI a free function taking `this` as its first argument is directly
// call-compatible with a member function.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "../../external/UrGLDrv/include/ue2_abi_3374_win64.h"
#include "../../external/UrGLDrv/src/gl/gl_backend.h"
#include "../../external/UrGLDrv/src/abi/linux_3374/material_translate.h"
#include "WinUtil.h"
#include "VulkanVersion.h"
#include "../Renderer.h"
#define UTVK_MAP_PACKAGES
#include "LevelBsp.inl"
#include "LevelMeshes.inl"
#include "LevelTerrain.inl"
#include "FixtureLights.inl"
#include <string_view>

namespace urgl {
bool StartVulkan(UrGLBackend&, void* hwnd, int width, int height,std::unique_ptr<utvk::Renderer>);
bool HasPresented(const UrGLBackend&);
unsigned FramegenRate(const UrGLBackend&);
void TagGlass(UrGLBackend&,uint64_t id,bool window);
void TagLaminate(UrGLBackend&,uint64_t id,bool polished=false);
void TagMagnifier(UrGLBackend&,uint64_t id);
void TagStageLED(UrGLBackend&,uint64_t id,bool beam);
void TagTank(UrGLBackend&,uint64_t id);
void SetLightTime(UrGLBackend&,float);
void AddMover(UrGLBackend&,const std::string&,std::vector<utvk::RayVertex>&&,std::vector<utvk::RayUV>&&);
void AddWaterSurface(UrGLBackend&,const std::wstring&,unsigned,float,float,float);
bool SetWaterMaterial(UrGLBackend&,const wchar_t*,bool caustics);
void SetLostfaith(UrGLBackend&,bool);
void SetFlagLight(UrGLBackend&,const utvk::RayLight&);
void TagCrt(UrGLBackend&,uint64_t id);
void TagBakedFloor(UrGLBackend&,uint64_t id);
void TagRoadOverlay(UrGLBackend&,uint64_t id);
void TagHyperblast(UrGLBackend&,uint64_t id);
void TagIceMask(UrGLBackend&,uint64_t id);
void TagRankinPane(UrGLBackend&,uint64_t id);
void TagFern(UrGLBackend&,uint64_t id);
void SetPaydorDoor(UrGLBackend&,bool);
void appendPaydorDoor(std::vector<utvk::RayVertex>&,size_t);
void TagHud(UrGLBackend&,uint64_t id);
bool WantsPlayerSkin(UrGLBackend&,uint64_t id);
bool MatchesPlayerSkin(UrGLBackend&,const wchar_t* path);
void SkipPlayerSkin(UrGLBackend&,uint64_t id,int revision);
void SetPlayerSkin(UrGLBackend&,uint64_t id,int revision,unsigned width,unsigned height,std::vector<uint32_t> rgba);
GLuint uploadTexture(UrGLBackend&,const TextureUploadDesc&,std::vector<uint32_t>);
uint8_t* dynamicIndices(UrGLBackend&,size_t);
GLuint cachedStream(const UrGLBackend&,uint64_t,int,bool,size_t,int);
uint8_t* dynamicVertices(UrGLBackend&,size_t);
void TagEmission(UrGLBackend&,uint64_t id,utvk::Emission);
void SetWeaponFinish(UrGLBackend&,utvk::WeaponFinish);
void TagFinish(UrGLBackend&,uint64_t id,const wchar_t*);
void StopVulkan(UrGLBackend&);
utvk::RayScene* newLevel(UrGLBackend&,void* token,bool& reflections);
std::string ExecVulkan(UrGLBackend&, const wchar_t*);
}

// FLightMapTexture implements these two slots after FBaseTexture (Win64 3374).
struct FCompositeTexture : FBaseTexture {
    virtual INT GetNumChildren() = 0;
    virtual FTexture* GetChild(INT index, INT* x, INT* y) = 0;
};

extern "C" {
__declspec(dllexport) const wchar_t* GPackageVulkanDrv = L"VulkanDrv";
__declspec(dllexport) void* autoclassUVulkanRenderDevice = nullptr;
}

namespace {

using urgl_win64::gImports;

void Log(const char* message) {
    FOutputDevice* out = gImports.log ? *gImports.log : nullptr;
    if (!out || !gImports.logf) {
        utvk::platform::DebugOut(message);
        return;
    }
    TCHAR wide[1024];
    utvk::platform::Utf8ToWide(message, wide, 1024);
    gImports.logf(out, L"%s", wide);
}

// --- render interface -------------------------------------------------------
urgl::Color4f ToColor4f(FColor c) {
    return {c.R / 255.0f, c.G / 255.0f, c.B / 255.0f, c.A / 255.0f};
}

// WeaponSpecMap2 changes Material2 for every mesh section. A pickup or
// third-person attachment often supplies that bitmap directly. Match the
// stock package and group in both cases, never the shared environment cube.
template<class Name>
utvk::WeaponFinish StockWeapon(const UMaterial* item,int type,const wchar_t* id,Name name){
    using W=utvk::WeaponFinish;
    if((type&MT_Combiner)&&(*id|32)==L'w'&&!_wcsicmp(id,L"WeaponSpecMap2")){
        item=ReadOffset<const UMaterial*>(item,kUCombinerMaterial2Offset);
        if(!item)return W::None;
        id=name(item);
    }
    const auto* group=ReadOffset<void*>(item,kUObjectOuterOffset);
    const auto* package=group?ReadOffset<void*>(group,kUObjectOuterOffset):nullptr;
    if(!package)return W::None;
    const auto* section=name(group);
    const auto initial=*section|32;
    auto is=[&](const wchar_t* s){return (*id|32)==(*s|32)&&!_wcsicmp(id,s);};
    if(initial==L'a'&&!_wcsicmp(section,L"AmmoPickups")&&!_wcsicmp(name(package),L"WeaponSkins")){
        if(is(L"RocketAmmoTex"))return W::RocketCell;
        if(is(L"ShockAmmoTex"))return W::ShockCell;
        if(is(L"LinkAmmoTex"))return W::LinkCell;
        if(is(L"FlakAmmoTex"))return W::FlakCell;
    }else if(initial==L's'&&!_wcsicmp(section,L"Skins")&&!_wcsicmp(name(package),L"WeaponSkins")){
        // SniperTex0 is the Lightning Gun. UTClassic's sniper uses
        // NewSniperRifle, with separate first- and third-person skins.
        if(is(L"RocketTex0")||is(L"SniperTex0")||is(L"ShieldTex0"))return W::Reduced;
        if(is(L"ShockTex0"))return W::Shock; // SuperShockRiflePickup
        if(is(L"SniperScreen1C")||is(L"SniperScreen1"))return W::LightningSight;
        if(is(L"SniperScreen2"))return W::LightningDisplay;
        if(is(L"BioRifleGlass0"))return W::BioGlass;
        if(is(L"BioRifleTex0"))return W::BioMetal;
        if(is(L"RedeemerTex0")||is(L"Rmissle"))return W::Redeemer;
        if(is(L"MinigunTex0"))return W::Satin;
        if(is(L"LinkTex0")||is(L"PainterTex0")||
           is(L"FlakTex0")||is(L"FlakTex1")||is(L"Flak3rdperson"))return W::Reduced;
        if(is(L"AssaultTex0")||is(L"BallLauncherTex0")||is(L"TransLauncherTex0")||
           is(L"NEWTranslocatorTEX")||is(L"NEWTranslocatorBLUE"))return W::Metal;
    }else if(initial==L'n'&&!_wcsicmp(section,L"NewWeaps")&&!_wcsicmp(name(package),L"UT2004Weapons")){
        if(is(L"ShockRifleTex0"))return W::Shock;
        if(is(L"FatLinkGunTex0")||is(L"LinkGunTex0"))return W::Reduced;
        if(is(L"AssaultRifleTex0"))return W::Metal;
    }else if(initial==L's'&&!_wcsicmp(section,L"Shaders")&&!_wcsicmp(name(package),L"UT2004Weapons")){
        if(is(L"ShockPowerShader")||is(L"PurpleShockShader")||is(L"BlueShockShader")||is(L"RedShockShader"))
            return W::ShockGlass;
        if(is(L"LinkGlassShader"))return W::Glass;
        if(is(L"LinkGunShader")||is(L"LinkGunRedShader")||is(L"LinkGunBlueShader")||is(L"LinkGunYellowShader"))
            return W::Reduced;
    }else if(initial==L'b'&&is(L"newTransLauncherboltSHAD")&&
             !_wcsicmp(section,L"Beams")&&!_wcsicmp(name(package),L"EpicParticles")){
        // The panning bitmap is also used by full-size electrical arcs.
        // Classify only this draw, never the shared HotBolt01aw texture.
        return W::TransCore;
    }else if(initial==L'p'&&!_wcsicmp(section,L"PlayerWeaponsGroup")&&!_wcsicmp(name(package),L"VMWeaponsTX")){
        if(is(L"minelayerTEX"))return W::MineLayer;
        if(is(L"GrenadeLauncherTEX"))return W::GrenadeLauncher;
        if(is(L"AVRiLtex"))return W::AVRiL;
    }else if(initial==L'p'&&is(L"TargetPainterTEX")&&!_wcsicmp(section,L"PlayerWeaponsGroup")&&
             !_wcsicmp(name(package),L"ONSFullTextures"))return W::Reduced;
    else if(initial==L'1'&&!_wcsicmp(section,L"1stPerson")&&!_wcsicmp(name(package),L"NewSniperRifle")){
        if(is(L"sniper2"))return W::SniperLens;
        if(is(L"Sniper1")||is(L"NewSniper1"))return W::Satin;
    }
    return W::None;
}

// Match the actual package and bitmap. Several weapons share the same
// temporary FinalBlend, ParticleMaterial and ProjectorMaterial objects.
template<class Name>
void StockEmission(urgl::UrGLBackend& backend,const UMaterial* item,urgl::MaterialDesc& desc,Name name){
    using E=utvk::Emission;
    for(unsigned i=0;item&&i<7;++i){
        const auto type=ReadOffset<int>(item,kUMaterialTypeOffset);
        if(type&MT_ParticleMaterial)item=ReadOffset<const UMaterial*>(item,kUParticleMaterialBitmapMaterialOffset);
        else if(type&MT_ProjectorMaterial)item=ReadOffset<const UMaterial*>(item,kUProjectorMaterialProjectedOffset);
        else if(type&(MT_Modifier|MT_FinalBlend))item=ReadOffset<const UMaterial*>(item,kUModifierMaterialOffset);
        else {
            const auto* token=name(item);
            if((type&(MT_Texture|MT_Combiner|MT_Shader))&&!desc.softParticle){
                const auto finish=StockWeapon(item,type,token,name);
                if(finish!=utvk::WeaponFinish::None){
                    urgl::SetWeaponFinish(backend,finish);
                    // This shader also supplies the green plasma bitmap.
                    if(_wcsicmp(token,L"LinkGunShader"))return;
                }
                const auto& base=desc.stages[0];
                if((type&MT_Texture)&&base.isValid&&!base.isCubemap)
                    urgl::TagFinish(backend,base.texCacheId,token);
            }
            // Team-coloured LED inserts use separate material slots from the
            // graphite surround. Do not brighten the rest of the rail mesh.
            if((type&MT_Texture)&&(*token==L'A'||*token==L'R')&&
               (!_wcsicmp(token,L"Azure")||!_wcsicmp(token,L"Rail"))){
                auto* package=ReadOffset<void*>(item,kUObjectOuterOffset);
                if(package&&!_wcsicmp(name(package),L"PaydorTransit")){
                    desc.emissiveOverride=true;
                    // Use the lamp shader for both teams. Treating the strips
                    // as lava enables twelve fullscreen samples even for blue.
                    desc.emissiveScale=1.f;
                    const auto& stage=desc.stages[0];
                    if(stage.isValid&&!stage.isCubemap)urgl::TagEmission(backend,stage.texCacheId,E::Lamp);
                    return;
                }
            }
            if((type&MT_Texture)&&((*token|32)==L'f'||(*token|32)==L'g'||(*token|32)==L'p')&&
               ObjectClassOf(item)==&UTextureClass){
                const bool polished=!_wcsicmp(token,L"Portoro");
                if(polished||!_wcsicmp(token,L"Flurlaminat")||!_wcsicmp(token,L"Grillemail")){
                    const auto* pkg=ReadOffset<void*>(item,kUObjectOuterOffset);
                    if(pkg&&!ReadOffset<void*>(pkg,kUObjectOuterOffset)&&!_wcsicmp(name(pkg),L"PDStadtpark")){
                        const auto& stage=desc.stages[0];
                        if(stage.isValid&&!stage.isCubemap)urgl::TagLaminate(backend,stage.texCacheId,polished);
                        return;
                    }
                }
            }
            // Separate opal and brass sections. Never classify the lamp
            // fittings or any other map's floor by colour.
            if((type&MT_Texture)&&((*token|32)==L'e'||(*token|32)==L'o')&&
               ObjectClassOf(item)==&UTextureClass){
                const bool oak=!_wcsicmp(token,L"Eichenlaminat");
                if(oak||!_wcsicmp(token,L"OpalWarm")||!_wcsicmp(token,L"OpalVanille")){
                    const auto* pkg=ReadOffset<void*>(item,kUObjectOuterOffset);
                    if(pkg&&!ReadOffset<void*>(pkg,kUObjectOuterOffset)&&
                       (!_wcsicmp(name(pkg),L"PDInterieur")||(oak&&!_wcsicmp(name(pkg),L"PDLinden")))){
                        if(oak){
                            const auto& stage=desc.stages[0];
                            if(stage.isValid&&!stage.isCubemap)urgl::TagLaminate(backend,stage.texCacheId);
                        }else{
                            desc.emissiveOverride=true;
                            desc.emissiveScale=1.f;
                        }
                        return;
                    }
                }
            }
            if((type&MT_Texture)&&((*token|32)==L'l'||(*token|32)==L'w'||(*token|32)==L'f'||(*token|32)==L'd')&&
               ObjectClassOf(item)==&UTextureClass){
                const bool lens=!_wcsicmp(token,L"Lupenglas");
                if(lens||!_wcsicmp(token,L"Werklicht")||!_wcsicmp(token,L"Farblicht")||!_wcsicmp(token,L"Dunst")){
                    const auto* pkg=ReadOffset<void*>(item,kUObjectOuterOffset);
                    if(pkg&&!_wcsicmp(name(pkg),L"PDWerkraum")&&!ReadOffset<void*>(pkg,kUObjectOuterOffset)){
                        if(lens){
                            const auto& stage=desc.stages[0];
                            if(stage.isValid&&!stage.isCubemap)urgl::TagMagnifier(backend,stage.texCacheId);
                        }else{
                            const auto& stage=desc.stages[0];
                            if(!_wcsicmp(token,L"Dunst")&&stage.isValid&&!stage.isCubemap)
                                urgl::TagStageLED(backend,stage.texCacheId,true);
                            desc.emissiveOverride=true;
                            desc.emissiveScale=1.f;
                        }
                        return;
                    }
                }
            }
            if((type&MT_Texture)&&((*token|32)==L'k'||(*token|32)==L't')&&
               ObjectClassOf(item)==&UTextureClass){
                const bool strip=!_wcsicmp(token,L"Technik");
                if(strip||!_wcsicmp(token,L"Konzert")){
                    const auto* pkg=ReadOffset<void*>(item,kUObjectOuterOffset);
                    if(pkg&&!_wcsicmp(name(pkg),L"PDBuehne")&&!ReadOffset<void*>(pkg,kUObjectOuterOffset)){
                        if(strip){
                            const auto& stage=desc.stages[0];
                            if(stage.isValid&&!stage.isCubemap)urgl::TagStageLED(backend,stage.texCacheId,false);
                        }else{
                            desc.emissiveOverride=true;
                            desc.emissiveScale=1.f;
                        }
                        return;
                    }
                }
            }
            // Isolated status lamps and lantern glass. Wood and electronics
            // share the meshes but never use these two material slots.
            if((type&MT_Texture)&&
               (((*token|32)==L'k'&&!_wcsicmp(token,L"KonsolenLED"))||
                ((*token|32)==L'b'&&!_wcsicmp(token,L"BernsteinGlas")))&&
               ObjectClassOf(item)==&UTextureClass){
                const auto* pkg=ReadOffset<void*>(item,kUObjectOuterOffset);
                if(pkg&&!_wcsicmp(name(pkg),L"PDWohnwelt")&&!ReadOffset<void*>(pkg,kUObjectOuterOffset)){
                    desc.emissiveOverride=true;
                    desc.emissiveScale=1.f;
                    return;
                }
            }
            // Only the film atlas pages on the screen. Keep the cabinet lit
            // normally and let HotSurface lift the midtones without clipping.
            if((type&MT_Texture)&&(*token|32)==L's'&&!_wcsnicmp(token,L"Stern",5)&&
               token[5]>=L'0'&&token[5]<=L'3'&&token[6]>=L'0'&&token[6]<=L'9'&&!token[7]&&
               ObjectClassOf(item)==&UTextureClass){
                const auto* pkg=ReadOffset<void*>(item,kUObjectOuterOffset);
                if(pkg&&!ReadOffset<void*>(pkg,kUObjectOuterOffset)&&!_wcsicmp(name(pkg),L"PDKino")){
                    desc.emissiveOverride=true;
                    desc.emissiveScale=1.35f;
                    return;
                }
            }
            // This sheet is used exclusively by the basement screens,
            // LED strips, fan inserts and the illuminated lettering.
            if((type&MT_Texture)&&(*token|32)==L'n'&&!_wcsicmp(token,L"Nachtturnier")&&
               ObjectClassOf(item)==&UTextureClass){
                const auto* pkg=ReadOffset<void*>(item,kUObjectOuterOffset);
                if(pkg&&!ReadOffset<void*>(pkg,kUObjectOuterOffset)&&
                   (!_wcsicmp(name(pkg),L"PDKeller")||!_wcsicmp(name(pkg),L"PDLinden")||
                    !_wcsicmp(name(pkg),L"PDKontor"))){
                    desc.emissiveOverride=true;
                    desc.emissiveScale=1.f;
                    return;
                }
            }
            // The input set is authored as an unlit mesh with baked keycap
            // shading. Keep its active RGB atlas free of RT shadows too.
            // Losing power swaps it to SpielsetAus, outside this list.
            if((type&MT_Texture)&&
               (((*token|32)==L'n'&&(!_wcsicmp(token,L"NulfStart")||!_wcsicmp(token,L"NulfLive")))||
                ((*token|32)==L't'&&(!_wcsicmp(token,L"TowerRGB")||!_wcsicmp(token,L"Tastenlicht"))))&&
               ObjectClassOf(item)==&UTextureClass){
                const auto* package=ReadOffset<void*>(item,kUObjectOuterOffset);
                if(package&&!_wcsicmp(name(package),L"PDAussen")&&!ReadOffset<void*>(package,kUObjectOuterOffset)){
                    desc.emissiveOverride=true;
                    desc.emissiveScale=1.f;
                }
                return;
            }
            // Skip the ordinary world textures without scanning the full name.
            if(!(type&MT_Shader)){
                switch(*token){
                case L'L':case L'l':case L'x':case L'B':case L'b':case L'S':
                case L's':case L'G':case L'g':case L'C':case L'H':case L'h':case L'E':case L'e':break;
                default:return;
                }
            }
            const std::wstring_view id=token;
            const auto initial=*token|32; // ASCII fast reject before case-insensitive comparisons.
            if(initial==L'e'&&(type&MT_Texture)&&!_wcsicmp(token,L"EarthofRog")){
                // AS-Mothership's lower sky face already contains city
                // lights and a day/night terminator. The nearby cloud
                // domes must not cast a second shadow on this backdrop.
                const auto* group=ReadOffset<void*>(item,kUObjectOuterOffset);
                const auto* package=group?ReadOffset<void*>(group,kUObjectOuterOffset):nullptr;
                if(package&&!_wcsicmp(name(group),L"Base")&&!_wcsicmp(name(package),L"Desp_SMS-Tex"))
                    desc.emissiveOverride=true;
                return;
            }
            E kind=E::None;
            const wchar_t* expected=nullptr;
            if(id==L"LampGlow"){expected=L"PaydorCavern";kind=E::Lamp;}
            else if(initial==L'l'&&(type&MT_Texture)&&!_wcsicmp(token,L"LargeFlames")){
                const auto* group=ReadOffset<void*>(item,kUObjectOuterOffset);
                if(!group||_wcsicmp(name(group),L"MultiFrame"))return;
                expected=L"EmitterTextures";kind=E::Jet;
            }
            else if(initial==L'h'&&(type&MT_Texture)&&desc.softParticle&&!_wcsicmp(token,L"HotSpot")){
                // XEffects.Spiral.SpriteEmitter2. The ion cannon and
                // MutantGlow reuse this bitmap with different vertex tints.
                const auto* group=ReadOffset<void*>(item,kUObjectOuterOffset);
                if(!group||_wcsicmp(name(group),L"Flares"))return;
                expected=L"EpicParticles";kind=E::Spiral;
            }
            else if(initial==L'l'&&(type&MT_Texture)&&!_wcsicmp(token,L"LightningBoltT")){
                const auto* group=ReadOffset<void*>(item,kUObjectOuterOffset);
                if(!group||_wcsicmp(name(group),L"Skins"))return;
                expected=L"XEffects";kind=E::Lightning;
            }
            else if(initial==L'h'&&(type&MT_Texture)&&!_wcsicmp(token,L"HotBolt01aw")){
                const auto* group=ReadOffset<void*>(item,kUObjectOuterOffset);
                if(!group||_wcsicmp(name(group),L"Beams"))return;
                expected=L"EpicParticles";kind=E::Arc;
            }
            else if(initial==L's'&&(type&MT_Texture)&&id.size()==12&&!_wcsicmp(token,L"SuperkegSkin")){
                // This is the outer section of E_Pickups.Health.SuperKeg.
                // Its inner FinalHealthCore also appears on the +25 pickup.
                const auto* group=ReadOffset<void*>(item,kUObjectOuterOffset);
                if(!group||_wcsicmp(name(group),L"Health"))return;
                expected=L"PickupSkins";kind=E::Keg;
            }
            else if(id==L"xbiosplat"||id==L"xbiosplat2"){expected=L"XEffects";kind=E::Splat;}
            else if(initial==L'b'&&((id.size()==10&&!_wcsicmp(token,L"BRInnerGoo"))||
                    (id.size()==9&&!_wcsicmp(token,L"BRPickupC")))){
                // Shared by Weapons.BioRifle_1st and WeaponStaticMesh.BioAmmoPickup.
                const auto* group=ReadOffset<void*>(item,kUObjectOuterOffset);
                if(!group||_wcsicmp(name(group),L"BioGoo"))return;
                expected=L"WeaponSkins";kind=E::BioTank;
            }
            else if(id==L"bio_flash"){expected=L"XGameShaders";kind=E::Particle;}
            else if(id==L"LinkPowerGreen"||id==L"LinkGunShader"){expected=L"UT2004Weapons";kind=E::Plasma;}
            else if(id==L"GoopShader"||id==L"SlimeSkin"||id==L"goop_green_a"){expected=L"XEffectMat";kind=E::Liquid;}
            else if(initial==L'l'&&(type&MT_Texture)&&id.size()>=13&&!_wcsnicmp(token,L"link_beam_",10)){
                const auto* group=ReadOffset<void*>(item,kUObjectOuterOffset);
                if(!group||_wcsicmp(name(group),L"Link"))return;
                expected=L"XEffectMat";
                if(!_wcsicmp(token+10,L"green"))kind=E::Beam;
                else if(!_wcsicmp(token+10,L"red"))kind=E::BeamRed;
                else if(!_wcsicmp(token+10,L"blue"))kind=E::BeamBlue;
                else if(!_wcsicmp(token+10,L"yellow"))kind=E::BeamGold;
                else return;
            }
            else if(initial==L'u'&&(type&MT_Shader)&&!_wcsicmp(token,L"UdamShader")){
                // Only the panning inner U. The shell shares FinalHealthGlass
                // with MidHealth, so it cannot identify the pickup.
                const auto* group=ReadOffset<void*>(item,kUObjectOuterOffset);
                if(!group||_wcsicmp(name(group),L"Shaders"))return;
                expected=L"PickupSkins";kind=E::Damage;
            }
            else if(id==L"ShieldRipComb"||id==L"shield_elec_green_a"||id==L"shield_elec_green_rip_a"){
                expected=L"XEffectMat";kind=E::Shield;
            }else if(id==L"link_muz_green"||id==L"link_muzmesh_green"||id==L"link_spark_green"||
                    id==L"link_ring_green"||id==L"ShieldSpark"||id==L"shock_Energy_green_faded"){
                expected=L"XEffectMat";kind=E::Particle;
            }else if(type&MT_Shader){
                // xMonitor changes the second combiner input to the live
                // team logo. The separate DOMScreens glass keeps its cube.
                if((initial==L'b'&&!_wcsicmp(token,L"BlueScreenS"))||
                   (initial==L'r'&&!_wcsicmp(token,L"RedScreenS"))){
                    const auto* group=ReadOffset<void*>(item,kUObjectOuterOffset);
                    const auto* package=group?ReadOffset<void*>(group,kUObjectOuterOffset):nullptr;
                    if(package&&!_wcsicmp(name(group),L"SuperPickups")&&!_wcsicmp(name(package),L"XGameTextures"))
                        desc.emissiveOverride=true;
                    return;
                }
                // Rankin embeds the same BC3 texture as diffuse and opacity
                // on the pane shader. Its window frame and cobwebs are
                // separate materials in the map.
                if(initial==L'i'&&!_wcsicmp(token,L"ihatethisproblemthatitrytofufjffb")){
                    const auto* glass=ReadOffset<const UMaterial*>(item,kUShaderDiffuseOffset);
                    if(glass&&glass==ReadOffset<const UMaterial*>(item,kUShaderOpacityOffset)&&
                       !_wcsicmp(name(glass),L"shaiWindow1b2")&&
                       ReadOffset<void*>(glass,kUObjectOuterOffset)==ReadOffset<void*>(item,kUObjectOuterOffset))
                        urgl::TagRankinPane(backend,desc.stages[0].texCacheId);
                    return;
                }
                if(initial==L'w'&&!_wcsicmp(token,L"wm_Ice1")){
                    // This is the solid BSP surrounding the five fluid grids.
                    // Both bitmaps use the same unmodified surface coordinates.
                    const auto* level=ReadOffset<void*>(item,kUObjectOuterOffset);
                    const auto* base=ReadOffset<const UMaterial*>(item,kUShaderDiffuseOffset);
                    const auto* mask=ReadOffset<const UMaterial*>(item,kUShaderSpecularityMaskOffset);
                    if(level&&!_wcsicmp(name(level),L"DM-Icetomb")&&base&&mask&&
                       !_wcsicmp(name(base),L"icebrg02a")&&!_wcsicmp(name(mask),L"icebrg02amaskonly")&&
                       desc.stages[3].isValid&&!desc.stages[3].isCubemap)
                        urgl::TagIceMask(backend,desc.stages[3].texCacheId);
                    return;
                }
                if(initial==L'h'&&(!_wcsnicmp(token,L"HyperblastShade",15)||
                   !_wcsicmp(token,L"Hyperblast8F")||!_wcsicmp(token,L"HyperblastMEshade"))){
                    // The tiled metal is shared across maps. Only the
                    // ship's own objectNN specularity masks identify it.
                    const auto* package=ReadOffset<void*>(item,kUObjectOuterOffset);
                    const auto* spec=ReadOffset<const UMaterial*>(item,kUShaderSpecularOffset);
                    const auto* mask=ReadOffset<const UMaterial*>(item,kUShaderSpecularityMaskOffset);
                    if(package&&!_wcsicmp(name(package),L"DespTech")&&spec&&!_wcsicmp(name(spec),L"RimEnv1")&&
                       mask&&ReadOffset<void*>(mask,kUObjectOuterOffset)==package&&
                       !_wcsnicmp(name(mask),L"object",6)&&desc.stages[3].isValid)
                        urgl::TagHyperblast(backend,desc.stages[3].texCacheId);
                    return;
                }
                if(initial==L'p'&&!_wcsicmp(token,L"PlantLeafA_AlphaTwoSided")){
                    const auto* group=ReadOffset<void*>(item,kUObjectOuterOffset);
                    const auto* package=group?ReadOffset<void*>(group,kUObjectOuterOffset):nullptr;
                    if(package&&!_wcsicmp(name(group),L"Plantlife")&&!_wcsicmp(name(package),L"ArboreaHardwareBrush"))
                        urgl::TagFern(backend,desc.stages[0].texCacheId);
                    return;
                }
                // Screen01AB has a separate curved display section. Its
                // surrounding cabinet uses ScreenMainAB1 from another package.
                if(initial==L's'&&id.size()==9&&!_wcsicmp(token,L"screenAB1")){
                    const auto* group=ReadOffset<void*>(item,kUObjectOuterOffset);
                    const auto* package=group?ReadOffset<void*>(group,kUObjectOuterOffset):nullptr;
                    if(package&&!_wcsicmp(name(group),L"Anim")&&!_wcsicmp(name(package),L"Dom-goose")){
                        urgl::TagCrt(backend,desc.stages[0].texCacheId);
                        return;
                    }
                }
                item=ReadOffset<const UMaterial*>(item,kUShaderDiffuseOffset);
                continue;
            }else if(id==L"Combiner12"&&(type&MT_Combiner)){
                item=ReadOffset<const UMaterial*>(item,kUCombinerMaterial1Offset);
                continue;
            }else return;
            for(unsigned depth=0;depth<4;++depth){
                const auto* outer=ReadOffset<const UMaterial*>(item,kUObjectOuterOffset);
                if(!outer)break;
                item=outer;
            }
            if(!_wcsicmp(name(item),expected)){
                // LinkGunShader shares its diffuse skin with team variants.
                // Tag the green self-illumination stage used by PowerPulseShader.
                const auto& stage=desc.stages[id==L"LinkGunShader"?4:0];
                if(stage.isValid&&!stage.isCubemap)urgl::TagEmission(backend,stage.texCacheId,kind);
            }
            return;
        }
    }
}

// Match the material graph, never a shared texture. In Lostfaith the river
// and waterfall both pan FireEngine.Liquids.waterriver, and the rippling
// light pattern is a projector on the ground, not a second water surface.
template<class Name>
void StockWater(urgl::UrGLBackend& backend,const UMaterial* item,const urgl::MaterialDesc& desc,Name name){
    const bool projector=desc.mode==urgl::MaterialMode::Projector;
    for(unsigned i=0;item&&!desc.softParticle&&i<6;++i){
        const auto type=ReadOffset<int>(item,kUMaterialTypeOffset);
        if(type&MT_ParticleMaterial)break;
        if(type&MT_ProjectorMaterial){
            item=ReadOffset<const UMaterial*>(item,kUProjectorMaterialProjectedOffset);
            continue;
        }
        if(projector){
            if((type&MT_Combiner)&&!_wcsicmp(name(item),L"water-effect-combiner")){
                const auto* group=ReadOffset<const void*>(item,kUObjectOuterOffset);
                const auto* package=group?ReadOffset<const void*>(group,kUObjectOuterOffset):nullptr;
                if(package&&!_wcsicmp(name(group),L"Anim")&&!_wcsicmp(name(package),L"dom-goose")){
                    urgl::SetWaterMaterial(backend,nullptr,true);
                    return;
                }
            }
        }else if(type&(MT_Shader|MT_FinalBlend|MT_TexModifier|MT_ColorModifier)){
            if(urgl::SetWaterMaterial(backend,name(item),false))return;
            if(!(type&(MT_Modifier|MT_FinalBlend)))return;
        }
        if(!(type&(MT_Modifier|MT_FinalBlend)))break;
        item=ReadOffset<const UMaterial*>(item,kUModifierMaterialOffset);
    }
    urgl::SetWaterMaterial(backend,nullptr,false);
}

void StockMaterial(urgl::UrGLBackend& backend,UMaterial* material,urgl::MaterialDesc& desc,bool gael){
    const auto* names=gImports.names;
    if(!material||!names||!names->Data){urgl::SetWaterMaterial(backend,nullptr,false);return;}
    const auto name=[&](const void* item)->const wchar_t*{
        const auto id=ReadOffset<int>(item,kUObjectNameOffset);
        if(id<0||id>=names->ArrayNum)return L"";
        const auto* entry=static_cast<void**>(names->Data)[id];
        return entry?reinterpret_cast<const wchar_t*>(static_cast<const uint8_t*>(entry)+kFNameEntryNameOffset):L"";
    };
    const auto* token=name(material);
    const auto initial=*token|32;
    StockWater(backend,material,desc,name);
    // Adara's puddles are transparent quads on top of the road. UE2
    // sends the same headlight projector for both surfaces. Its receiver
    // owns a separate alpha bitmap, unlike the unmasked terrain below.
    if(desc.mode==urgl::MaterialMode::Projector&&desc.stages[0].coordSource==12&&
       desc.blendMode==urgl::BlendMode::Additive&&
       (MaterialTypeOf(material)&MT_ProjectorMaterial||ObjectClassOf(material)==&UProjectorMaterialClass)){
        // The bulbs now light depth receivers individually. Preserve the
        // stock beam pattern without clipping the road to a white stripe.
        const auto* image=ReadOffset<const UMaterial*>(material,kUProjectorMaterialProjectedOffset);
        if(image&&(!_wcsicmp(name(image),L"RVprojector")||!_wcsicmp(name(image),L"PRVprojector"))){
            const auto* group=ReadOffset<void*>(image,kUObjectOuterOffset);
            const auto* package=group?ReadOffset<void*>(group,kUObjectOuterOffset):nullptr;
            if(package&&!_wcsicmp(name(package),L"VMVehicles-TX")){
                if(!desc.hasColorMod)desc.colorModTint={1.f,1.f,1.f,1.f};
                desc.hasColorMod=true;
                desc.colorModTint.a*=.16f;
            }
        }
        const auto* receiver=ReadOffset<const UMaterial*>(material,kUProjectorMaterialBaseMaterialOffset);
        if(receiver&&(MaterialTypeOf(receiver)&MT_Shader)&&!_wcsicmp(name(receiver),L"waterplasitsatradition")){
            const auto* package=ReadOffset<void*>(receiver,kUObjectOuterOffset);
            auto* mask=ReadOffset<UMaterial*>(receiver,kUShaderOpacityOffset);
            if(package&&!_wcsicmp(name(package),L"HourAdaraTexor")&&mask&&ObjectClassOf(mask)==&UTextureClass&&
               !_wcsicmp(name(mask),L"waterplasonceagain")){
                const auto bitmap=urgl_linux::CacheBaseTexture(backend,BitmapGetRenderInterface(mask));
                if(bitmap.valid&&!bitmap.isCubemap){
                    auto& stage=desc.stages[2];
                    stage.isValid=true;
                    stage.texCacheId=bitmap.cacheId;
                }
            }
        }
    }
    // Outrigger's sky has no Diffuse. RockPanning drives the entire
    // self-lit surface, with OutSkyRotating in the specular slot.
    if(initial==L'r'&&!desc.stages[0].isValid&&desc.mode==urgl::MaterialMode::Shader&&
       !_wcsicmp(token,L"RockTest")){
        const auto* group=ReadOffset<void*>(material,kUObjectOuterOffset);
        const auto* package=group?ReadOffset<void*>(group,kUObjectOuterOffset):nullptr;
        if(package&&!_wcsicmp(name(group),L"Effects")&&!_wcsicmp(name(package),L"Bastien"))
            desc.emissiveOverride=true;
    }
    if(desc.stages[0].isValid){
        // The two upper Gael lifts project the same six-frame strobe
        // that is on the light housing. Bind the animation head directly
        // for both draws, preserving the projector UVs and attenuation.
        // Do not change UE's animation timer or other maps using this art.
        if(gael&&(initial==L'a'||desc.mode==urgl::MaterialMode::Projector)){
            auto* light=material;
            if(desc.mode==urgl::MaterialMode::Projector&&
               (MaterialTypeOf(material)&MT_ProjectorMaterial||ObjectClassOf(material)==&UProjectorMaterialClass))
                light=ReadOffset<UMaterial*>(material,kUProjectorMaterialProjectedOffset);
            if(light&&ObjectClassOf(light)==&UTextureClass&&!_wcsicmp(name(light),L"animLa_00")){
                const auto* group=ReadOffset<void*>(light,kUObjectOuterOffset);
                const auto* package=group?ReadOffset<void*>(group,kUObjectOuterOffset):nullptr;
                if(package&&!_wcsicmp(name(group),L"Projective")&&!_wcsicmp(name(package),L"DavesTextures")){
                    const auto head=urgl_linux::CacheBaseTexture(backend,BitmapGetRenderInterface(light));
                    if(head.valid&&!head.isCubemap)desc.stages[0].texCacheId=head.cacheId;
                }
            }
        }
        StockEmission(backend,material,desc,name);
        // The unlit asphalt-to-grass mesh uses a graded alpha texture.
        // Its edges are raised above both receivers to avoid z-fighting.
        if(desc.blendMode==urgl::BlendMode::AlphaBlend&&desc.mode==urgl::MaterialMode::Simple){
            const auto* item=material;
            for(unsigned i=0;item&&i<6;++i){
                const auto* token=name(item);
                const auto* expected=!_wcsicmp(token,L"Gefaelle")?L"PDAnstieg":
                    !_wcsicmp(token,L"Bodensaum")?L"PDWege":
                    !_wcsicmp(token,L"Asphaltsaum")?L"PDWerkraum":nullptr;
                if(expected){
                    const auto* outer=ReadOffset<void*>(item,kUObjectOuterOffset);
                    if(outer&&!_wcsicmp(name(outer),expected)&&!ReadOffset<void*>(outer,kUObjectOuterOffset)&&
                       ObjectClassOf(item)==&UTextureClass)
                        urgl::TagRoadOverlay(backend,desc.stages[0].texCacheId);
                    break;
                }
                if(!(MaterialTypeOf(item)&(MT_Modifier|MT_FinalBlend)))break;
                item=ReadOffset<const UMaterial*>(item,kUModifierMaterialOffset);
            }
        }
        // The HalfSun's two mesh sections use the lightmap as input 1.
        // The border wraps its product in a shader, the paving does not.
        if((initial==L'b'||initial==L'r')&&
           (desc.mode==urgl::MaterialMode::Combiner||desc.mode==urgl::MaterialMode::Shader)&&
           (!_wcsicmp(token,L"BlueHalfSunLM")||!_wcsicmp(token,L"RedHalfSunLM")||
            !_wcsicmp(token,L"BlueSunHalfShade")||!_wcsicmp(token,L"RedSunHalfShade"))){
            const auto* outer=ReadOffset<void*>(material,kUObjectOuterOffset);
            if(outer&&!_wcsicmp(name(outer),L"cf_tex02"))
                urgl::TagBakedFloor(backend,desc.stages[0].texCacheId);
        }
        // A temporary Canvas FinalBlend can wrap the stock atlas. Only
        // tag its exact package and group, never menu glyphs or cursors.
        const auto& viewport=backend.State().mainViewport;
        const auto* hud=viewport.w*9>viewport.h*16?material:nullptr;
        for(int i=0;hud&&i<6;++i){
            const std::wstring_view id=i?name(hud):token;
            const bool skin=id==L"SkinA";
            if(skin||(id.size()==3&&!_wcsicmp(id.data(),L"HUD"))||id==L"HUDPulse"||
               id==L"fbHUDAlertSlow"||id==L"TimerDots"||id==L"fb_Pulse001"||id==L"fbLinks"){
                const auto* group=ReadOffset<void*>(hud,kUObjectOuterOffset);
                const auto* package=group?ReadOffset<void*>(group,kUObjectOuterOffset):nullptr;
                if(package&&!_wcsicmp(name(group),skin?L"HUD":L"Generic")&&
                   !_wcsicmp(name(package),skin?L"InterfaceContent":L"HudContent"))
                    urgl::TagHud(backend,desc.stages[0].texCacheId);
                break;
            }
            if(!(ReadOffset<int>(hud,kUMaterialTypeOffset)&(MT_Modifier|MT_FinalBlend)))break;
            hud=ReadOffset<const UMaterial*>(hud,kUModifierMaterialOffset);
        }
        const bool window=initial==L'p'&&(!_wcsicmp(token,L"PaydorWindowVisibleGlass")||!_wcsicmp(token,L"PaydorVisibleGlassSurface"));
        bool glass=window;
        if((initial==L'k'&&!_wcsicmp(token,L"Klarglas"))||(initial==L's'&&!_wcsicmp(token,L"Schliff"))){
            const auto* outer=ReadOffset<void*>(material,kUObjectOuterOffset);
            glass=outer&&!_wcsicmp(name(outer),L"PDWohnung");
        }
        if(glass)urgl::TagGlass(backend,desc.stages[0].texCacheId,window);
        if(initial==L't'&&(!_wcsicmp(token,L"tankglass-finalblend")||!_wcsicmp(token,L"tankglassShiny"))){
            const auto* group=ReadOffset<void*>(material,kUObjectOuterOffset);
            const auto* pkg=group?ReadOffset<void*>(group,kUObjectOuterOffset):nullptr;
            if(pkg&&!_wcsicmp(name(group),L"tankstuff")&&!_wcsicmp(name(pkg),L"dom-goose"))
                urgl::TagTank(backend,desc.stages[0].texCacheId);
        }
        if(initial==L'c'&&!_wcsicmp(token,L"cp_lava1combine1_epic")){
            const auto* group=ReadOffset<void*>(material,kUObjectOuterOffset);
            const auto* pkg=group?ReadOffset<void*>(group,kUObjectOuterOffset):nullptr;
            if(pkg&&!_wcsicmp(name(group),L"Shaders")&&!_wcsicmp(name(pkg),L"H_E_L_Ltx")){
                desc.emissiveOverride=true;desc.emissiveScale=1.35f;
            }
        }
    }
    // Cold rock shares the same combiner as the molten rock in this package.
    if(initial!=L's'||_wcsnicmp(token,L"SC_",3)!=0)return;
    const auto* group=ReadOffset<void*>(material,kUObjectOuterOffset);
    const auto* package=group?ReadOffset<void*>(group,kUObjectOuterOffset):nullptr;
    if(!package||_wcsicmp(name(package),L"SC_Volcano_T")!=0)return;
    auto is=[&](const wchar_t* s){return _wcsicmp(token,s)==0;};
    if(is(L"SC_LavaLake_S")||is(L"SC_Lava1_T")||is(L"SC_MagmaHot_T")||
       is(L"SC_LavaTrim1_S")||is(L"SC_LavaTrim1_T")||is(L"SC_LavaFlowNoAlpha_S")||
       is(L"SC_LavaFlowFallback_S")||is(L"SC_LavaFlow_S")){
        desc.emissiveOverride=true;desc.emissiveScale=1.35f;
    }else if(is(L"SC_Hurricane3_S")||is(L"SC_Sky1Grad_T")){
        desc.emissiveOverride=true;desc.emissiveScale=1.f;
    }
}

std::uint16_t ComponentByteSize(INT type) {
    switch (type) {
    case CT_Float4: return 16;
    case CT_Float3: return 12;
    case CT_Float2: return 8;
    case CT_Float1: return 4;
    case CT_Color: return 4;
    default: return 0;
    }
}

void AdvanceStreamTexCoords(FVertexStream* stream, int& nextTexCoord) {
    FVertexComponent comps[16]{};
    const INT count = std::min<INT>(stream->GetComponents(comps), 16);
    for (INT i = 0; i < count; ++i) {
        if (ComponentByteSize(comps[i].Type) == 0) continue;
        if (comps[i].Function >= FVF_TexCoord0 && comps[i].Function <= FVF_TexCoord7 &&
            nextTexCoord < 8) {
            ++nextTexCoord;
        }
    }
}

void FillStreamBinding(urgl::StreamBinding& sb, FVertexStream* stream, std::uint64_t cacheId,
                       urgl::GLuint vbo, bool rgbaColor, int& nextTexCoord) {
    sb = urgl::StreamBinding{};
    sb.cacheId = cacheId;
    sb.vbo = vbo;
    sb.stride = stream->GetStride();
    sb.baseOffset = 0;

    FVertexComponent comps[16]{};
    const INT count = std::min<INT>(stream->GetComponents(comps), 16);
    std::uint16_t offset = 0;
    for (INT i = 0; i < count; ++i) {
        const std::uint16_t sz = ComponentByteSize(comps[i].Type);
        if (sz == 0) continue;
        INT func = comps[i].Function;
        if (func >= FVF_TexCoord0 && func <= FVF_TexCoord7) {
            if (nextTexCoord >= 8) {
                offset = static_cast<std::uint16_t>(offset + sz);
                continue;
            }
            func = FVF_TexCoord0 + nextTexCoord++;
        }
        const std::uint8_t type =
            (comps[i].Type == CT_Color && rgbaColor)
                ? static_cast<std::uint8_t>(urgl::VertexAttribType::ColorRGBA)
                : static_cast<std::uint8_t>(comps[i].Type);
        if (func >= 0 && func < static_cast<INT>(urgl::kMaxVertexAttribs) &&
            sb.attribCount < urgl::kMaxVertexAttribs) {
            sb.attribs[sb.attribCount++] = {
                static_cast<std::uint8_t>(func),
                type,
                offset,
            };
        }
        offset = static_cast<std::uint16_t>(offset + sz);
    }
}

static uint64_t Lightmap(urgl::UrGLBackend& b,FBaseTexture* tex){
    if(!tex)return 0;
    auto* atlas=tex->GetCompositeTextureInterface();
    if(!atlas){
        const auto ref=urgl_linux::CacheBaseTexture(b,tex);
        return ref.valid&&!ref.isCubemap?ref.cacheId:0;
    }
    const auto id=atlas->GetCacheId();
    const int rev=atlas->GetRevision();
    if(b.IsTextureCached(id,rev,nullptr))return id;
    const int w=atlas->GetWidth(),h=atlas->GetHeight(),n=atlas->GetNumChildren();
    if(!id||w<=0||h<=0||w>4096||h>4096||n<=0||n>65536)return 0;
    std::vector<uint32_t> pixels(size_t(w)*h,0xff000000u);
    for(int i=0;i<n;++i){
        int x=0,y=0;
        auto* tile=atlas->GetChild(i,&x,&y);
        if(!tile||x<0||y<0||x>=w||y>=h)continue;
        int cw=tile->GetWidth(),ch=tile->GetHeight();
        if(cw<1||ch<1||cw>w-x||ch>h-y)continue;
        tile->GetTextureData(0,pixels.data()+y*w+x,w*4,TEXF_RGBA8,0);
    }
    urgl::TextureUploadDesc desc{};
    desc.cacheId=id;desc.revision=rev;
    desc.width=w;desc.height=h;desc.numMips=1;
    desc.uClamp=desc.vClamp=urgl::TexClamp::Clamp;
    desc.mips[0][0]={pixels.data(),pixels.size()*4,w,h};
    return urgl::uploadTexture(b,desc,std::move(pixels))?id:0;
}

// Compare the complete UObject path with the pawn's actual Skins entries.
// Names alone are ambiguous across packages, groups and custom player models.
bool PlayerSkinPath(urgl::UrGLBackend& backend,const void* item){
    const auto* names=gImports.names;
    if(!names||!names->Data)return false;
    wchar_t path[512];
    size_t at=511;
    path[at]=0;
    for(unsigned depth=0;item&&depth<16;++depth){
        const auto index=ReadOffset<int>(item,kUObjectNameOffset);
        if(index<0||index>=names->ArrayNum)return false;
        const auto* entry=static_cast<void**>(names->Data)[index];
        if(!entry)return false;
        const auto* name=reinterpret_cast<const wchar_t*>(static_cast<const uint8_t*>(entry)+kFNameEntryNameOffset);
        if(depth)path[--at]=L'.';
        size_t length=0;
        while(length<at&&name[length])++length;
        if(!length||length==at)return false;
        at-=length;
        std::memcpy(path+at,name,length*sizeof(wchar_t));
        item=ReadOffset<const void*>(item,kUObjectOuterOffset);
    }
    return !item&&urgl::MatchesPlayerSkin(backend,path+at);
}

// Only follow colour inputs of a known material class. A wrapper may itself
// be the skin, but an unrelated mask or specular map must never qualify.
FBaseTexture* PlayerSkinBitmap(urgl::UrGLBackend& backend,UMaterial* item,uint64_t id,
                               bool matched,unsigned& remaining){
    if(!item||!remaining)return nullptr;
    --remaining; // bound both cycles and branching combiners
    matched=matched||PlayerSkinPath(backend,item);
    const auto child=[&](size_t offset){
        return PlayerSkinBitmap(backend,ReadOffset<UMaterial*>(item,offset),id,matched,remaining);
    };
    auto* cls=ObjectClassOf(item);
    for(unsigned depth=0;cls&&depth<32;++depth,cls=SuperClassOf(cls)){
        if(cls==&UModifierClass)return child(kUModifierMaterialOffset);
        if(cls==&UShaderClass){
            if(auto* base=child(kUShaderDiffuseOffset))return base;
            return child(kUShaderSelfIlluminationOffset);
        }
        if(cls==&UCombinerClass){
            if(auto* base=child(kUCombinerMaterial1Offset))return base;
            return child(kUCombinerMaterial2Offset);
        }
        if(cls==&UTextureClass){
            if(!matched)return nullptr;
            auto* base=BitmapGetRenderInterface(item);
            return base&&base->GetCacheId()==id?base:nullptr;
        }
    }
    return nullptr;
}

void CapturePlayerSkin(urgl::UrGLBackend& backend,UMaterial* material,const urgl::MaterialDesc& m){
    using Mode=urgl::MaterialMode;
    if(!material||(m.mode!=Mode::Simple&&m.mode!=Mode::Shader&&m.mode!=Mode::Combiner))return;
    // Match the base stage chosen by writeTriangles, including self-lit skins.
    const auto& first=m.stages[0];
    const bool missing=!first.isValid||first.isCubemap;
    const auto& stage=missing&&m.mode==Mode::Combiner?m.stages[1]:
                      missing&&m.mode==Mode::Shader&&(m.legacySlotMask&16)?m.stages[4]:first;
    const auto id=stage.texCacheId;
    if(!stage.isValid||stage.isCubemap||!id||!urgl::WantsPlayerSkin(backend,id))return;
    unsigned remaining=24;
    auto* base=PlayerSkinBitmap(backend,material,id,false,remaining);
    if(!base||base->GetRenderTargetInterface()||base->GetCubemapInterface())return;
    const int revision=base->GetRevision();
    bool cube=false;
    if(!backend.IsTextureCached(id,revision,&cube)||cube)return;
    auto* tex=base->GetTextureInterface();
    if(!tex||tex->GetCacheId()!=id||tex->GetFormat()==TEXF_NODATA)return;
    const int width=tex->GetWidth(),height=tex->GetHeight(),count=tex->GetNumMips();
    if(width<=0||height<=0||width>16384||height>16384||count<=0||count>31)return;
    for(int mip=std::max(0,tex->GetFirstMip());mip<count;++mip){
        const int w=std::max(1,width>>mip),h=std::max(1,height>>mip);
        if(w>512||h>512||!TextureMipValid(tex,mip))continue;
        // Use the raster decoder. Asking the engine for RGBA after a
        // compressed mip was unloaded can return an entirely black tile.
        using Format=urgl::TexFormat;
        const auto src=tex->GetFormat();
        const auto fmt=src==TEXF_DXT1?Format::DXT1:src==TEXF_DXT3?Format::DXT3:
                       src==TEXF_DXT5?Format::DXT5:Format::RGBA8;
        std::vector<uint32_t> rgba;
        rgba.reserve(size_t(w)*h);
        if(fmt!=Format::RGBA8||src==TEXF_RGBA8){
            const size_t bytes=fmt==Format::RGBA8?size_t(w)*h*4:
                size_t((w+3)/4)*((h+3)/4)*(fmt==Format::DXT1?8:16);
            auto* raw=tex->GetRawTextureData(mip);
            if(!raw)continue;
            const bool decoded=urgl::texdecode::appendMip(fmt,{raw,bytes,w,h},w,h,rgba);
            tex->UnloadRawTextureData(mip);
            if(!decoded)continue;
        }else{
            rgba.resize(size_t((w+3)&~3)*((h+3)&~3));
            tex->GetTextureData(mip,rgba.data(),w*4,TEXF_RGBA8,0);
            rgba.resize(size_t(w)*h);
            for(auto& c:rgba)c=(c&0xff00ff00u)|((c&255u)<<16)|((c>>16)&255u);
        }
        const bool empty=std::none_of(rgba.begin(),rgba.end(),[](uint32_t p){return p&0xffffffu;});
        if(getenv("UTVK_TRACE")){
            char msg[160];
            std::snprintf(msg,sizeof msg,"VulkanDrv: player mip %d %d x %d format %d empty %d",mip,w,h,int(src),int(empty));
            Log(msg);
        }
        if(empty)continue;
        urgl::SetPlayerSkin(backend,id,revision,unsigned(w),unsigned(h),std::move(rgba));
        return;
    }
    urgl::SkipPlayerSkin(backend,id,revision);
}

class FVulkanRenderInterface final : public FRenderInterface {
    using Clock=std::chrono::steady_clock;
    struct Measure {
        Clock::duration* sum{};
        Clock::time_point at{};
        Measure(bool enabled,Clock::duration& out){
            if(enabled){sum=&out;at=Clock::now();}
        }
        ~Measure(){if(sum)*sum+=Clock::now()-at;}
    };
    const bool profiling=std::getenv("UTVK_PROFILE")!=nullptr;
    bool flagReported=false;
    float FlagLightScale(const FDynamicLight& light){
        // Stock team flags move with the carrier's animated attachment.
        // Inside its small orbit non-incidence lighting is strongest on
        // the view weapon. Give that orbit a gentle, constant gain, then
        // smoothly restore the authored intensity for other players.
        const auto* cls=ObjectClassOf(light.Actor);
        const auto* names=gImports.names;
        if(!cls||!names||!names->Data)return 1.f;
        const auto id=ReadOffset<int>(cls,kUObjectNameOffset);
        if(id<0||id>=names->ArrayNum)return 1.f;
        const auto* entry=static_cast<void**>(names->Data)[id];
        if(!entry)return 1.f;
        const auto* name=reinterpret_cast<const wchar_t*>(static_cast<const uint8_t*>(entry)+kFNameEntryNameOffset);
        if(_wcsicmp(name,L"xRedFlag")&&_wcsicmp(name,L"xBlueFlag"))return 1.f;
        const auto& m=B.State().view.m;
        const auto& p=light.Position;
        float distance2=0;
        for(unsigned j=0;j<3;++j){
            float q=m[j]*p.X+m[j+4]*p.Y+m[j+8]*p.Z+m[12+j];
            distance2+=q*q;
        }
        if(!std::isfinite(distance2))return 1.f;
        const float t=std::clamp((std::sqrt(distance2)-48.f)/80.f,0.f,1.f);
        const float scale=.2f+.8f*t*t*(3.f-2.f*t);
        if(light.Radius>0.f)
            urgl::SetFlagLight(B,{{p.X,p.Y,p.Z},light.Radius,
                {light.ColorR*scale,light.ColorG*scale,light.ColorB*scale},1.f});
        if(profiling&&!flagReported&&scale<1.f){
            char msg[128];
            snprintf(msg,sizeof(msg),"VulkanDrv: near flag %ls, gain %.3f at %.1f",name,scale,std::sqrt(distance2));
            Log(msg);
            flagReported=true;
        }
        return scale;
    }
    unsigned samples{};
    Clock::duration materialTime{},streamTime{},drawTime{},stockTime{};
public:
    void ReportTimings(){
        if(!profiling||++samples<24)return;
        auto ms=[](Clock::duration t){return std::chrono::duration<double,std::milli>(t).count()/24.;};
        char report[256];
        std::snprintf(report,sizeof(report),"VulkanDrv: interface CPU (24 frames) ms material %.3f (stock %.3f) streams %.3f draw %.3f",
                      ms(materialTime),ms(stockTime),ms(streamTime),ms(drawTime));
        Log(report);
        samples=0;materialTime=stockTime=streamTime=drawTime=Clock::duration{};
    }
    FVulkanRenderInterface(urgl::UrGLBackend& backend, urgl::SidecarStore& sidecars)
        : B(backend), Sidecars(sidecars) {}

    void SetCurrentViewport(UViewport* viewport,bool gael=false) { currentViewport=viewport;onGael=gael; }

    void PushState() override { B.PushState(); }
    void PopState() override { B.PopState(); }
    UBOOL SetRenderTarget(FRenderTarget* Target) override {
        if (!Target) return B.SetRenderTarget(0, 0, 0) ? 1 : 0;
        return B.SetRenderTarget(static_cast<std::uint64_t>(Target->GetCacheId()),
                                 Target->GetWidth(), Target->GetHeight())
                   ? 1
                   : 0;
    }
    void SetViewport(INT X, INT Y, INT Width, INT Height) override {
        B.SetViewport(X, Y, Width, Height);
    }
    void Clear(UBOOL UseColor, FColor C, UBOOL UseDepth, FLOAT Depth, UBOOL UseStencil,
               DWORD Stencil) override {
        B.Clear(UseColor != 0, C.R / 255.f, C.G / 255.f, C.B / 255.f, C.A / 255.f,
                UseDepth != 0, Depth, UseStencil != 0, Stencil);
    }
    void PushHit(const BYTE*, INT) override {}
    void PopHit(INT, UBOOL) override {}
    void SetCullMode(ECullMode Mode) override { B.State().cullMode = Mode; }
    void SetAmbientLight(FColor C) override { B.SetAmbientLight(ToColor4f(C)); }
    void EnableLighting(UBOOL UseDynamic, UBOOL UseStatic, UBOOL Modulate2X,
                        FBaseTexture* LightmapTexture, UBOOL LightingOnly, FSphere) override {
        const auto lmCacheId=Lightmap(B,LightmapTexture);
        // UE2 packs multiple BSP surface lightmaps into shared 512x512 atlases without per-chart
        // UV bounds, so disable 4-tap bicubic filtering on UT2004 lightmaps to avoid atlas bleed.
        B.SetLighting(UseDynamic != 0, UseStatic != 0, Modulate2X != 0, lmCacheId,
                      LightingOnly != 0, false);
    }
    void SetLight(INT LightIndex, FDynamicLight* Light, FLOAT Scale) override {
        urgl::LightDesc desc{};
        if (Light && Scale != 0.0f) {
            const BYTE effect = LightEffectOf(Light);
            float k = Light->Alpha * Scale;
            desc.enabled = true;
            if (effect == LE_Sunlight) {
                k *= 2.25f;
                desc.directional = true;
                // Negate the incoming light direction to form the surface-to-light vector.
                desc.direction = {Light->Direction.X, Light->Direction.Y, Light->Direction.Z};
            } else if (effect == LE_QuadraticNonIncidence) {
                k *= FlagLightScale(*Light);
                desc.directional = false;
                desc.quadratic = true;
                desc.position = {Light->Position.X, Light->Position.Y, Light->Position.Z};
                desc.radius = Light->Radius;
            } else {
                k *= 1.25f;
                desc.directional = false;
                desc.position = {Light->Position.X, Light->Position.Y, Light->Position.Z};
                desc.radius = Light->Radius;
            }
            // UE2 LE_StaticSpot (8) / LE_Spotlight (12): point light plus cone.
            if (effect == 8 || effect == 12) {
                const BYTE lightCone = ReadOffset<BYTE>(Light->Actor, kActorLightConeOffset);
                const float cutoffDeg =
                    std::clamp(static_cast<float>(lightCone) * (90.0f / 256.0f), 0.0f, 90.0f);
                desc.spotCosCutoff =
                    std::cos(cutoffDeg * (3.14159265358979323846f / 180.0f));
                const float x = Light->Direction.X;
                const float y = Light->Direction.Y;
                const float z = Light->Direction.Z;
                const float length = std::sqrt(x * x + y * y + z * z);
                if (length > 0.0f) desc.direction = {x / length, y / length, z / length};
            }
            if (effect == LE_Negative) k = -k;
            desc.color = {Light->ColorR * k, Light->ColorG * k, Light->ColorB * k};
        }
        B.SetLight(LightIndex, desc);
    }
    void SetNPatchTesselation(FLOAT) override {}
    void SetDistanceFog(UBOOL Enable, FLOAT FogStart, FLOAT FogEnd, FColor C) override {
        B.SetFog({Enable != 0, FogStart, FogEnd, ToColor4f(C)});
    }
    void SetGlobalColor(FColor C) override { B.SetGlobalColor(ToColor4f(C)); }
    void SetTransform(ETransformType Type, const FMatrix& Matrix) override {
        static_assert(sizeof(FMatrix) == sizeof(urgl::Mat4::m));
        urgl::Mat4 m{};
        std::memcpy(m.m, &Matrix, sizeof(m.m));
        B.SetTransform(static_cast<urgl::TransformType>(Type), m);
    }
    void SetMaterial(UMaterial* Material, FString*, UMaterial**, INT* NumPasses) override {
        Measure total(profiling,materialTime);
        const float timeSeconds = ViewportTimeSeconds(currentViewport);
        urgl::MaterialDesc desc = urgl_linux::TranslateMaterial(
            B, Sidecars, Material, currentViewport, timeSeconds, B.State().lightingOnly);
        B.SetMaterial(desc);
        Measure stock(profiling,stockTime);
        StockMaterial(B,Material,B.State().material,onGael);
        CapturePlayerSkin(B,Material,B.State().material);
        if (NumPasses) *NumPasses = 1;
    }
    void SetStencilOp(ECompareFunction Test, DWORD Ref, DWORD Mask, EStencilOp FailOp,
                      EStencilOp ZFailOp, EStencilOp PassOp, DWORD WriteMask) override {
        B.SetStencil({static_cast<std::int32_t>(Test), Ref, Mask,
                      static_cast<std::int32_t>(FailOp), static_cast<std::int32_t>(ZFailOp),
                      static_cast<std::int32_t>(PassOp), WriteMask});
    }
    void SetPrecacheMode(EPrecacheMode) override {}
    void SetZBias(INT ZBias) override { B.State().zBias = ZBias; }
    INT SetVertexStreams(EVertexShader, FVertexStream** Streams, INT NumStreams) override {
        Measure measure(profiling,streamTime);
        // Fill only the live prefix. A StreamLayout contains 16 full
        // descriptions and an ordinary draw uses just one to three.
        auto& layout=B.State().streams;
        layout.streamCount=0;
        if (Streams && NumStreams > 0) {
            const INT count = std::min<INT>(NumStreams, static_cast<INT>(urgl::kMaxVertexStreams));
            int nextTexCoord = 0;
            for (INT i = 0; i < count; ++i) {
                FVertexStream* stream = Streams[i];
                if (!stream) continue;
                const std::uint64_t cacheId = static_cast<std::uint64_t>(stream->GetCacheId());
                const std::int32_t revision = stream->GetRevision();
                const INT sizeBytes = stream->GetSize();
                if (!cacheId || sizeBytes <= 0) {
                    AdvanceStreamTexCoords(stream, nextTexCoord);
                    continue;
                }

                auto vbo=urgl::cachedStream(B,cacheId,revision,false,size_t(sizeBytes),0);
                if (!vbo) {
                    void* raw = nullptr;
                    stream->GetRawStreamData(&raw, 0);
                    if (!raw) {
                        streamScratch_.resize(static_cast<std::size_t>(sizeBytes));
                        stream->GetStreamData(streamScratch_.data());
                        raw = streamScratch_.data();
                    }
                    vbo = B.UploadVertexBuffer(cacheId, revision, raw,
                                               static_cast<std::size_t>(sizeBytes));
                }
                if (vbo) {
                    FillStreamBinding(layout.streams[layout.streamCount++], stream, cacheId, vbo,
                                      false, nextTexCoord);
                } else {
                    AdvanceStreamTexCoords(stream, nextTexCoord);
                }
            }
        }
        if(!layout.streamCount)layout.streams[0]={};
        return 0;
    }
    INT SetDynamicStream(EVertexShader, FVertexStream* Stream) override {
        Measure measure(profiling,streamTime);
        auto& layout=B.State().streams;
        layout.streamCount=0;
        if (Stream) {
            const INT sizeBytes = Stream->GetSize();
            if (sizeBytes > 0) {
                void* raw = nullptr;
                Stream->GetRawStreamData(&raw, 0);
                std::int32_t byteOffset = 0;
                urgl::GLuint vbo = 0;
                if(raw){
                    vbo=B.UploadDynamicVertexBuffer(raw,static_cast<std::size_t>(sizeBytes),&byteOffset);
                }else if(auto* dst=urgl::dynamicVertices(B,static_cast<std::size_t>(sizeBytes))){
                    // Skinned models and particles can fill the actual
                    // stream directly. No scratch copy per instance.
                    Stream->GetStreamData(dst);
                    vbo=1;
                }
                if (vbo) {
                    int nextTexCoord = 0;
                    FillStreamBinding(layout.streams[0], Stream, 0, vbo, false, nextTexCoord);
                    layout.streams[0].baseOffset = byteOffset;
                    layout.streamCount = 1;
                }
            }
        }
        if(!layout.streamCount)layout.streams[0]={};
        return 0;
    }
    INT SetIndexBuffer(FIndexBuffer* IndexBuffer, INT BaseIndex) override {
        Measure measure(profiling,streamTime);
        if (!IndexBuffer) {
            B.BindIndexBuffer(0, 0, 2, BaseIndex, 0, false); // intentionally non-indexed
            return 0;
        }
        const std::uint64_t cacheId = static_cast<std::uint64_t>(IndexBuffer->GetCacheId());
        const std::int32_t revision = IndexBuffer->GetRevision();
        const INT sizeBytes = IndexBuffer->GetSize();
        const INT indexSize = (IndexBuffer->GetIndexSize() == 4) ? 4 : 2;
        if (!cacheId || sizeBytes <= 0) {
            B.BindIndexBuffer(0, 0, 2, BaseIndex, 0, true); // suppresses the broken draw
            return 0;
        }

        auto ibo=urgl::cachedStream(B,cacheId,revision,true,size_t(sizeBytes),indexSize);
        if (!ibo) {
            indexScratch_.resize(static_cast<std::size_t>(sizeBytes));
            IndexBuffer->GetContents(indexScratch_.data());
            ibo = B.UploadIndexBuffer(cacheId, revision, indexScratch_.data(),
                                      static_cast<std::size_t>(sizeBytes), indexSize);
        }
        B.BindIndexBuffer(ibo ? cacheId : 0, ibo, ibo ? indexSize : 2, BaseIndex, 0, ibo == 0);
        return 0;
    }
    INT SetDynamicIndexBuffer(FIndexBuffer* IndexBuffer, INT BaseIndex) override {
        Measure measure(profiling,streamTime);
        if (!IndexBuffer) {
            B.BindIndexBuffer(0, 0, 2, BaseIndex, 0, false); // intentionally non-indexed
            return 0;
        }
        const INT sizeBytes = IndexBuffer->GetSize();
        const INT indexSize = (IndexBuffer->GetIndexSize() == 4) ? 4 : 2;
        if (sizeBytes <= 0) {
            B.BindIndexBuffer(0, 0, 2, BaseIndex, 0, true); // suppresses the broken draw
            return 0;
        }
        // The backend owns the dynamic index stream until its next update.
        auto* contents=urgl::dynamicIndices(B,static_cast<std::size_t>(sizeBytes));
        if(contents)IndexBuffer->GetContents(contents);
        B.BindIndexBuffer(0,contents?2:0,indexSize,BaseIndex,0,!contents);
        return 0;
    }
    void DrawPrimitive(EPrimitiveType PrimitiveType, INT FirstIndex, INT NumPrimitives,
                       INT MinIndex, INT MaxIndex) override {
        Measure measure(profiling,drawTime);
        B.DrawPrimitive(static_cast<urgl::PrimitiveType>(PrimitiveType), FirstIndex, NumPrimitives,
                        MinIndex, MaxIndex);
    }
    void PixoSetHint(DWORD) override {}
    void PixoResetHint(DWORD) override {}
    FRenderTarget* PixoCreateTexture(FRenderTarget*, UBOOL) override { return nullptr; }
    INT LockDynBuffer(BYTE** Out, INT NumVerts, INT ComponentSize, DWORD ComponentFlags) override {
        const INT granted = B.LockScratch(Out, NumVerts, ComponentSize);
        if (granted > 0) { // a rejected lock must not change the active format
            dynStride = ComponentSize;
            dynFlags = ComponentFlags;
        }
        return granted;
    }
    INT UnlockDynBuffer() override {
        B.UnlockScratch();
        return 1;
    }
    void DrawDynQuads(INT NumPrimitives) override {
        B.DrawDynQuads(NumPrimitives, dynStride, dynFlags, false);
    }
    void DrawQuads(INT FirstVertex, INT NumPrimitives) override {
        B.DrawQuads(FirstVertex, NumPrimitives);
    }
    UBOOL IsLightmapping() const override { return 0; }

private:
    urgl::UrGLBackend& B;
    urgl::SidecarStore& Sidecars;
    UViewport* currentViewport = nullptr;
    bool onGael = false;
    INT dynStride = 0;
    DWORD dynFlags = 0;
    std::vector<std::uint8_t> streamScratch_;
    std::vector<std::uint8_t> indexScratch_;
};

// --- device -----------------------------------------------------------------
struct DeviceState {
    std::unique_ptr<utvk::Renderer> preparing;
    urgl::UrGLBackend backend{&Log};
    urgl::SidecarStore sidecars{&Log};
    FVulkanRenderInterface renderInterface{backend, sidecars};
    FRenderCaps caps{1, 0, 1, 1};
    void* window = nullptr;
    void* startupWindow = nullptr;
    int width = 0, height = 0;
    bool started = false, frameOpen = false, fullscreen = false;
    void* currentLevel=nullptr;
    std::wstring currentMap;

    DeviceState() {
        backend.SetSidecarPbr(false);
        backend.SetSidecarDiffuse(false);
        sidecars.SetPbrEnabled(false);
        sidecars.SetDiffuseEnabled(false);
        sidecars.SetHeightEnabled(false);
    }
};

struct UVulkanRenderDevice : URenderDevice {
    DeviceState* Device;
};
static_assert(sizeof(UVulkanRenderDevice) == 0xf0);

DeviceState& StateOf(UVulkanRenderDevice* self) {
    if (!self->Device) self->Device = new DeviceState();
    return *self->Device;
}

int ViewportInt(UViewport* viewport, std::size_t offset) {
    return ReadOffset<INT>(viewport, offset);
}

void* ViewportWindow(UViewport* viewport) {
    using Fn = void* (*)(UViewport*);
    return reinterpret_cast<Fn>(VTableSlot(viewport, kViewportGetWindowSlot))(viewport);
}

bool EnsureSurface(DeviceState& s, UViewport* viewport) {
    void* window = ViewportWindow(viewport);
    // Re-check after Alt+Tab as WinDrv also restores its cached frame size
    // without calling SetRes. Do this before creating or acquiring a swapchain.
    if (s.fullscreen && utvk::platform::FitFullscreen(window))
        Log("VulkanDrv: fitted borderless viewport to monitor");
    const int width = ViewportInt(viewport, kViewportSizeXOffset);
    const int height = ViewportInt(viewport, kViewportSizeYOffset);
    if (!utvk::platform::ValidWindow(window) || width <= 0 || height <= 0) return false;
    if (s.started && s.window == window && s.width == width && s.height == height)
        return true;
    utvk::platform::StartupBackground(s.startupWindow, window);
    if (!urgl::StartVulkan(s.backend, window, width, height,std::move(s.preparing))) {
        // Drop stale dimensions even if resizing a previously working swapchain failed.
        utvk::platform::StartupBackground(s.startupWindow, nullptr);
        s.window = nullptr;
        return false;
    }
    s.started = true;
    s.window = window;
    s.width = width;
    s.height = height;
    return true;
}

void CleanupDevice(UVulkanRenderDevice* self) {
    if (!self || !self->Device) return;
    auto* s = std::exchange(self->Device, nullptr);
    utvk::platform::StartupBackground(s->startupWindow, nullptr);
    s->renderInterface.SetCurrentViewport(nullptr);
    if (s->started) urgl::StopVulkan(s->backend);
    urgl_linux::ClearTextureAnalysis();
    delete s;
}

// --- URenderDevice slots ----------------------------------------------------
UBOOL DeviceInit(UVulkanRenderDevice* self) {
    if (!self) return 0;
    try {
        auto& state=StateOf(self);
        if(!state.started&&!state.preparing)state.preparing=std::make_unique<utvk::Renderer>();
        WriteOffset<UBOOL>(self, kRenderDeviceSupportsCubemapsOffset, 1);
        // v3374 suppresses BSP projector batches without this depth-bias
        // capability. The Vulkan pipeline applies the per-draw Z bias.
        WriteOffset<UBOOL>(self, kRenderDeviceSupportsZTrickOffset, 1);
        WriteOffset<UBOOL>(self, kRenderDeviceSupportsRenderTargetsOffset, 1);
        WriteOffset<UBOOL>(self, kRenderDeviceSupportsAuxRenderTargetsOffset, 0);
        WriteOffset<UBOOL>(self, kRenderDeviceSupportsNpotOffset, 1);
        Log("VulkanDrv: Init (UT2004 v3374 Win64)");
        return 1;
    } catch (...) {
        Log("VulkanDrv: device initialization failed");
        return 0;
    }
}

UBOOL DeviceSetRes(UVulkanRenderDevice* self, UViewport* viewport, INT newX, INT newY,
                   UBOOL fullscreen, INT /*colorBytes*/, UBOOL saveSize) {
    if (!self || !viewport) return 0;
    try {
        DeviceState& s = StateOf(self);
        if (s.frameOpen) return 0;
        if (fullscreen && !utvk::platform::DesktopSize(ViewportWindow(viewport), newX, newY))
            return 0;
        // WinDrv's 0x80 blit flag requests an HWND with presentation owned by the renderer.
        // No driver global or system display mode is changed.
        using ResizeFn = INT (*)(UViewport*, DWORD, INT, INT, INT);
        const auto resize = reinterpret_cast<ResizeFn>(VTableSlot(viewport, kViewportResizeSlot));
        const bool wasFullscreen = s.fullscreen;
        s.fullscreen = fullscreen != 0;
        if (!s.started) utvk::platform::StartupBackground(s.startupWindow, ViewportWindow(viewport));
        if (!resize(viewport, kBlitOpenGL | (fullscreen ? kBlitFullscreen : 0u),
                    newX, newY, saveSize)) {
            s.fullscreen = wasFullscreen;
            utvk::platform::StartupBackground(s.startupWindow, nullptr);
            Log("VulkanDrv: ResizeViewport failed");
            return 0;
        }
        if (!EnsureSurface(s, viewport)) {
            Log("VulkanDrv: cannot initialize the viewport surface");
            return 0;
        }
        return 1;
    } catch (...) {
        Log("VulkanDrv: exception during SetRes");
        return 0;
    }
}

void DeviceExit(UVulkanRenderDevice* self, UViewport*) { CleanupDevice(self); }

using DestroyFn = void (*)(UVulkanRenderDevice*);
DestroyFn gBaseDestroy = nullptr;

void DeviceDestroy(UVulkanRenderDevice* self) {
    CleanupDevice(self);
    if (gBaseDestroy) gBaseDestroy(self);
}

void DeviceFlush(UVulkanRenderDevice* self, UViewport*) {
    if (!self || !self->Device) return;
    auto& s = *self->Device;
    if (s.started) s.backend.FlushAllResources();
    s.sidecars.Clear();
    urgl_linux::ClearTextureAnalysis();
}

void DeviceFlushResource(UVulkanRenderDevice* self, QWORD cacheId) {
    if (!self || !self->Device) return;
    auto& s = *self->Device;
    if (s.started) s.backend.FlushResource(cacheId);
    s.sidecars.Forget(cacheId);
    urgl_linux::ForgetTextureAnalysis(cacheId);
}

UBOOL DeviceResourceCached(UVulkanRenderDevice* self, QWORD cacheId) {
    return self && self->Device && self->Device->started &&
           self->Device->backend.ResourceCached(cacheId);
}

// Copies the user's Brightness/Contrast/Gamma from UClient; implausible values are ignored.
void SyncViewportGamma(UViewport* viewport, urgl::UrGLBackend& backend) {
    const void* client = ReadOffset<void*>(viewport, kUObjectOuterOffset);
    if (!client) return;
    const FLOAT brightness = ReadOffset<FLOAT>(client, kUClientBrightnessOffset);
    const FLOAT contrast = ReadOffset<FLOAT>(client, kUClientContrastOffset);
    const FLOAT gamma = ReadOffset<FLOAT>(client, kUClientGammaOffset);
    const auto inRange = [](FLOAT v, FLOAT lo, FLOAT hi) {
        return std::isfinite(v) && v >= lo && v <= hi;
    };
    if (!inRange(brightness, -2.0f, 4.0f) || !inRange(contrast, 0.0f, 4.0f) ||
        !inRange(gamma, 0.05f, 10.0f)) {
        return;
    }
    backend.SetColorCorrection(brightness, contrast, gamma);
}

void DeviceUpdateGamma(UVulkanRenderDevice* self, UViewport* viewport) {
    if (self && self->Device && viewport) SyncViewportGamma(viewport, self->Device->backend);
}

void DeviceRestoreGamma(UVulkanRenderDevice* self) {
    if (self && self->Device) self->Device->backend.SetColorCorrection(0.5f, 0.5f, 1.0f);
}

void IdentifyLevel(DeviceState& device,UViewport* viewport) {
    using namespace utvk::level;
    auto* token=levelToken(viewport);
    if(device.currentLevel!=token){
        device.currentMap=mapName(viewport);
        device.currentLevel=token;
    }
}
void LoadRayLevel(DeviceState& device) {
    using namespace utvk::level;
    auto& backend=device.backend;
    auto* token=device.currentLevel;
    const auto& name=device.currentMap;
    const bool door=!_wcsicmp(name.c_str(),L"CTF-Paydor-Alpha-2");
    urgl::SetPaydorDoor(backend,door);
    urgl::SetLostfaith(backend,!_wcsicmp(name.c_str(),L"CTF-Lostfaith"));
    bool reflections=false;
    auto* scene=urgl::newLevel(backend,token,reflections);
    if(!scene)return;
    const auto start=std::chrono::steady_clock::now();
    try {
        if(name.empty())return;
        LevelPackage map(mapPath(name));
        meshes::waterSurfaces(map,[&](const std::string& token,unsigned flags,meshes::Point p){
            urgl::AddWaterSurface(backend,std::wstring(token.begin(),token.end()),flags,p.x,p.y,p.z);
        });
        // Mirrors, glass and water share the same material resolver.
        MaterialColors colors(map,reflections);
        constexpr size_t budget=6000000;
        auto& out=scene->level;
        out.reserve(300000);
        appendBsp(map,out,budget,colors,&scene->surfaces);
        const auto bsp=out.size();
        std::vector<MoverMesh> movers;
        appendStaticMeshes(map,out,budget,colors,&scene->surfaces,reflections?&movers:nullptr);
        const auto meshes=out.size()-bsp;
        scene->terrainLoaded=appendTerrain(map,out,budget,colors,&scene->surfaces);
        colors.finish(scene->surfaces);
        const auto terrain=out.size()-bsp-meshes;
        appendFixtureLights(map,scene->surfaces);
        if(door)urgl::appendPaydorDoor(out,budget);
        for(auto& m:movers)
            urgl::AddMover(backend,m.name,std::move(m.vertices),std::move(m.coords));
        char report[512];
        snprintf(report,sizeof(report),"VulkanDrv: ray level %ls BSP %zu mesh %zu terrain %zu triangles%s",
            name.c_str(),bsp/3,meshes/3,terrain/3,out.size()>=budget?" (budget reached)":"");
        Log(report);
        if(std::getenv("UTVK_PROFILE")){
            snprintf(report,sizeof(report),"VulkanDrv: imported %ls in %.2f ms",name.c_str(),
                std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
            Log(report);
        }
    } catch (const std::exception& e) {
        scene->level.clear();
        scene->surfaces={};
        Log("VulkanDrv: level data unavailable, using submitted geometry");
        Log(e.what());
    }
}

FRenderInterface* DeviceLock(UVulkanRenderDevice* self, UViewport* viewport, BYTE*, INT* hitSize) {
    if (hitSize) *hitSize = 0;
    if (!self || !self->Device || !viewport) return nullptr;
    auto& s = *self->Device;
    try {
        if (!s.frameOpen) {
            if (!EnsureSurface(s, viewport)) return nullptr;
            SyncViewportGamma(viewport, s.backend);
            IdentifyLevel(s,viewport);
            s.backend.BeginFrame(s.width, s.height);
            LoadRayLevel(s);
            urgl::SetLightTime(s.backend,ViewportTimeSeconds(viewport));
            s.frameOpen = true;
        }
        // Unlock may be followed by another Lock before the engine asks to present.
        s.renderInterface.SetCurrentViewport(viewport,!_wcsicmp(s.currentMap.c_str(),L"DM-Gael"));
        return &s.renderInterface;
    } catch (...) {
        Log("VulkanDrv: exception during Lock");
        return nullptr;
    }
}

void DeviceUnlock(UVulkanRenderDevice* self, FRenderInterface*) {
    if (self && self->Device) self->Device->renderInterface.SetCurrentViewport(nullptr);
}

void DevicePresent(UVulkanRenderDevice* self, UViewport*) {
    if (!self || !self->Device) return;
    auto& s = *self->Device;
    if (!std::exchange(s.frameOpen, false)) return;
    try {
        s.backend.EndFrame(); // Includes vkQueuePresentKHR.
        s.renderInterface.ReportTimings();
        if (s.startupWindow && urgl::HasPresented(s.backend))
            utvk::platform::StartupBackground(s.startupWindow, nullptr);
    } catch (...) {
        Log("VulkanDrv: exception during Present");
    }
}

void DeviceReadPixels(UVulkanRenderDevice* self, UViewport* viewport, FColor* pixels, UBOOL flipped) {
    if (!self || !self->Device || !viewport || !pixels) return;
    auto& s = *self->Device;
    if (!s.started || s.window != ViewportWindow(viewport) ||
        s.width != ViewportInt(viewport, kViewportSizeXOffset) ||
        s.height != ViewportInt(viewport, kViewportSizeYOffset)) return;
    s.backend.ReadPixels(s.width, s.height, reinterpret_cast<std::uint8_t*>(pixels), flipped != 0);
}

void DeviceSetEmulationMode(UVulkanRenderDevice*, EHardwareEmulationMode) {}

FRenderCaps* DeviceGetRenderCaps(UVulkanRenderDevice* self) {
    return &StateOf(self).caps;
}

// Like UE2's ParseCommand(&cmd, "GETRES"): leading blanks, any case, whole word.
bool IsDeviceCommand(const TCHAR* cmd, const char* word, bool noArguments = false) {
    if (!cmd) return false;
    while (*cmd == L' ' || *cmd == L'\t') ++cmd;
    for (; *word; ++word, ++cmd) {
        const TCHAR c = (*cmd >= L'a' && *cmd <= L'z') ? static_cast<TCHAR>(*cmd - L'a' + L'A')
                                                       : *cmd;
        if (c != static_cast<TCHAR>(*word)) return false;
    }
    if (noArguments) {
        while (*cmd == L' ' || *cmd == L'\t') ++cmd;
        return *cmd == 0;
    }
    const bool longerWord = (*cmd >= L'a' && *cmd <= L'z') || (*cmd >= L'A' && *cmd <= L'Z') ||
                            (*cmd >= L'0' && *cmd <= L'9') || *cmd == L'_';
    return !longerWord;
}

UBOOL DeviceExec(void* execThis, const TCHAR* cmd, FOutputDevice* ar) {
    if (!execThis || !cmd) return 0;
    if (IsDeviceCommand(cmd, "VULKANVERSION", true)) {
        if (ar && gImports.logf) gImports.logf(ar, L"%s", UTVK_VERSION_WIDE);
        return 1;
    }
    const bool resolutions = IsDeviceCommand(cmd, "GETRES");
    if (!resolutions) {
        const std::wstring_view line(cmd);
        if (line != L"VULKANMENU" && line.substr(0, 11) != L"VULKANMENU ") return 0;
    }
    // URenderDevice's FExec secondary base immediately follows UObject.
    auto* self = reinterpret_cast<UVulkanRenderDevice*>(static_cast<BYTE*>(execThis) - kUObjectSize);
    auto* s = self->Device;
    try {
        std::wstring response;
        if (std::wstring_view(cmd)==L"VULKANMENU FPS") {
            const unsigned rate=s&&s->started?urgl::FramegenRate(s->backend):0;
            if (!rate) return 1;
            // Win64 3374: follow the engine's active STAT FPS and STAT FPOS,
            // including the alternate position. No independent toggle state.
            static auto engine=utvk::platform::FindExport(L"Engine.dll","?GEngine@UEngine@@2PEAV1@EA");
            static auto stats=utvk::platform::FindExport(L"Engine.dll","?GStats@@3VFStats@@A");
            const auto* instance=engine?ReadOffset<const void*>(engine,0):nullptr;
            if (!instance || !stats || !ReadOffset<int>(instance,0x78)) return 1;
            if (ar && gImports.logf)
                gImports.logf(ar,L"%u %d %d",rate,ReadOffset<int>(stats,4),ReadOffset<int>(stats,8));
            return 1;
        }
        if (resolutions) {
            response = utvk::platform::DisplayResolutions(s ? s->window : nullptr);
        } else {
            const std::string result = s && s->started
                ? urgl::ExecVulkan(s->backend, cmd) : "VKM1 UNAVAILABLE";
            if (result.empty()) return 0;
            response.assign(result.begin(), result.end()); // Protocol is ASCII.
        }
        if (ar && gImports.logf) gImports.logf(ar, L"%s", response.c_str());
    } catch (...) {
        if (!resolutions && ar && gImports.logf) gImports.logf(ar, L"VKM1 ERROR");
    }
    return 1;
}

// --- vtable and class registration ------------------------------------------
alignas(16) UClass gClassStorage;
void* gVTable[SLOT_Count];
void* gExecVTable[1];

void BuildVTables() {
    std::memcpy(gVTable, gImports.renderDeviceVTable, sizeof(gVTable));
    gExecVTable[0] = reinterpret_cast<void*>(&DeviceExec);

    const auto set = [](int slot, auto* fn) { gVTable[slot] = reinterpret_cast<void*>(fn); };
    gBaseDestroy = reinterpret_cast<DestroyFn>(gVTable[SLOT_Destroy]);
    set(SLOT_Destroy, &DeviceDestroy);
    set(SLOT_Init, &DeviceInit);
    set(SLOT_SetRes, &DeviceSetRes);
    set(SLOT_Exit, &DeviceExit);
    set(SLOT_Flush, &DeviceFlush);
    set(SLOT_FlushResource, &DeviceFlushResource);
    set(SLOT_ResourceCached, &DeviceResourceCached);
    set(SLOT_UpdateGamma, &DeviceUpdateGamma);
    set(SLOT_RestoreGamma, &DeviceRestoreGamma);
    set(SLOT_Lock, &DeviceLock);
    set(SLOT_Unlock, &DeviceUnlock);
    set(SLOT_Present, &DevicePresent);
    set(SLOT_ReadPixels, &DeviceReadPixels);
    set(SLOT_SetEmulationMode, &DeviceSetEmulationMode);
    set(SLOT_GetRenderCaps, &DeviceGetRenderCaps);
}

void InternalConstructor(void* X) {
    if (!X) return;
    using Ctor = void* (*)(void*);
    reinterpret_cast<Ctor>(gImports.renderDeviceConstructor)(X);
    auto* self = static_cast<UVulkanRenderDevice*>(X);
    void** primary = gVTable;
    std::memcpy(X, &primary, sizeof(primary));
    self->ExecVTable = gExecVTable;
    self->Device = nullptr;
}

// Called as a UObject member function; there are no extra config properties.
void StaticConstructor(void*) {}

template <typename T>
bool Resolve(T& out, const wchar_t* module, const char* name) {
    out = reinterpret_cast<T>(utvk::platform::FindExport(module, name));
    if (!out) {
        utvk::platform::DebugOut("VulkanDrv: missing engine export:");
        utvk::platform::DebugOut(name);
    }
    return out != nullptr;
}

bool ResolveClass(UClass*& out, const char* name) {
    UClass* (*staticClass)() = nullptr;
    if (!Resolve(staticClass, L"Engine.dll", name)) return false;
    out = staticClass();
    return out != nullptr;
}

bool ResolveImports() {
    constexpr const wchar_t* core = L"Core.dll";
    constexpr const wchar_t* engine = L"Engine.dll";
    urgl_win64::Imports& i = gImports;
    bool ok = true;
    ok &= Resolve(i.uclassConstructor, core,
                  "??0UClass@@QEAA@W4ENativeConstructor@@KKPEAV0@1VFGuid@@PEB_W33KP6AXPEAX@Z"
                  "P8UObject@@EAAXXZ@Z");
    ok &= Resolve(i.objectStaticClass, core, "?StaticClass@UObject@@SAPEAVUClass@@XZ");
    ok &= Resolve(i.staticConfigName, core, "?StaticConfigName@UObject@@SAPEB_WXZ");
    ok &= Resolve(i.log, core, "?GLog@@3PEAVFOutputDevice@@EA");
    ok &= Resolve(i.logf, core, "?Logf@FOutputDevice@@QEAAXPEB_WZZ");
    ok &= Resolve(i.names, core, "?Names@FName@@0V?$TArray@PEAUFNameEntry@@@@A");

    ok &= Resolve(i.renderDeviceStaticClass, engine,
                  "?StaticClass@URenderDevice@@SAPEAVUClass@@XZ");
    ok &= Resolve(i.renderDeviceConstructor, engine, "??0URenderDevice@@QEAA@XZ");
    ok &= Resolve(i.renderDeviceVTable, engine, "??_7URenderDevice@@6BUObject@@@");
    ok &= Resolve(i.renderDeviceExecVTable, engine, "??_7URenderDevice@@6BFExec@@@");

#define URGL_CLASS(field, name) \
    ok &= ResolveClass(i.field, "?StaticClass@" name "@@SAPEAVUClass@@XZ")
    URGL_CLASS(modifier, "UModifier");
    URGL_CLASS(texModifier, "UTexModifier");
    URGL_CLASS(finalBlend, "UFinalBlend");
    URGL_CLASS(colorModifier, "UColorModifier");
    URGL_CLASS(opacityModifier, "UOpacityModifier");
    URGL_CLASS(shader, "UShader");
    URGL_CLASS(combiner, "UCombiner");
    URGL_CLASS(bitmapMaterial, "UBitmapMaterial");
    URGL_CLASS(texture, "UTexture");
    URGL_CLASS(cubemap, "UCubemap");
    URGL_CLASS(constantMaterial, "UConstantMaterial");
    URGL_CLASS(vertexColor, "UVertexColor");
    URGL_CLASS(terrainMaterial, "UTerrainMaterial");
    URGL_CLASS(particleMaterial, "UParticleMaterial");
    URGL_CLASS(projectorMaterial, "UProjectorMaterial");
#undef URGL_CLASS
    return ok;
}

void RegisterClassWithCore() {
    // On MSVC x64, FGuid (16 bytes > 8) passed by value is passed by hidden pointer
    // automatically; StaticConstructor is an 8-byte plain code pointer.
    using UClassCtor = void* (*)(
        void*, INT, DWORD, DWORD, UClass*, UClass*, FGuid, const TCHAR*, const TCHAR*,
        const TCHAR*, DWORD, void (*)(void*), void (*)(void*));
    reinterpret_cast<UClassCtor>(gImports.uclassConstructor)(
        &gClassStorage, 0 /* EC_NativeConstructor */,
        static_cast<DWORD>(sizeof(UVulkanRenderDevice)), 0x4u /* CLASS_Config */,
        gImports.renderDeviceStaticClass(), gImports.objectStaticClass(), FGuid{0, 0, 0, 0},
        L"VulkanRenderDevice", GPackageVulkanDrv, gImports.staticConfigName(),
        0x04084004u /* Public | Standalone | Transient | Native | Marked */,
        &InternalConstructor, &StaticConstructor);
}

} // namespace

bool RegisterVulkanDevice() {
    if (!ResolveImports()) return false;
    BuildVTables();
    RegisterClassWithCore();
    autoclassUVulkanRenderDevice = &gClassStorage;
    return true;
}
