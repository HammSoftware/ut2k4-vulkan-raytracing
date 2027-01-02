// SPDX-License-Identifier: MPL-2.0
// Stationary emitters belong to the level. Import once, including sources
// behind the camera, without spending any of the moving pickup slots.
#pragma once
namespace utvk::level {

inline void appendWeaponSpot(const LevelPackage& map,Reader actor,const std::string& kind,RayMaterials& detail){
    std::optional<meshes::Point> pos;
    // xPickUpBase spawns the weapon along world Z, even on a tilted
    // pedestal. WeaponLocker has a default loadout unless overridden.
    const bool locker=kind=="WeaponLocker",charger=kind=="UDamageCharger";
    float height=charger?60.f:50.f;
    bool removed=false,armed=locker;
    properties(map,actor,[&](const std::string& field,unsigned type,Reader data){
        if(field=="Location")pos=meshes::point(data);
        else if(field=="bDeleteMe"||field=="bPendingDelete"||(locker&&field=="bHidden"))
            removed|=(type&128u)!=0;
        else if(!locker&&!charger&&field=="WeaponType")armed=map.className(data.compact())=="Class";
        else if(charger&&field=="PowerUp"){
            // Vulkan Lab uses explicit superweapon pickups on damage
            // chargers. Keep ordinary UDamagePack's own purple light.
            const int ref=data.compact();
            if(ref>=0||map.className(ref)!="Class")return;
            const auto& id=map.objectName(ref);
            const auto& package=map.objectName(map.object(ref).outer);
            armed=(package=="XWeapons"&&(id=="RedeemerPickup"||id=="PainterPickup"))||
                  (package=="OnslaughtFull"&&id=="ONSPainterPickup");
        }
        else if(!locker&&field=="SpawnHeight")height=data.f32();
        else if(locker&&field=="Weapons")armed=data.count(1)>0;
    });
    // bHidden on xWeaponBase hides only the stand. Paydor replaces
    // that mesh but still uses the actor to spawn the actual pickup.
    if(removed||!armed||!pos||!std::isfinite(height))return;
    // The existing shadow pass squares the angular falloff. Keep the
    // pool centred on the rotating weapon, wider for multi-gun racks.
    detail.weaponSpots.push_back(uint32_t(detail.lights.size()));
    detail.lights.push_back({{pos->x,pos->y,pos->z+96.f+std::clamp(height,0.f,96.f)},
        locker?360.f:320.f,{1.f,.90f,.77f},.84f,{0.f,0.f,-1.f,locker?.74f:.8f}});
}

// The lava jets in Smote are xEmitters, not SpriteEmitters or Light actors.
// Their particles start below the bridge and rise through its deck height.
// Model the illuminated column with one stationary source near the bright
// part of the plume, independent of how many sprites make the frustum.
inline void appendFlameJet(const LevelPackage& map,Reader actor,int flames,RayMaterials& detail){
    std::optional<meshes::Point> pos;
    float speed=0,size=0,life=0,on=0,off=0;
    bool visible=true,up=false,fire=false,paused=false;
    properties(map,actor,[&](const std::string& field,unsigned type,Reader data){
        if(field=="Location")pos=meshes::point(data);
        else if(field=="bHidden"||field=="bDeleteMe"||field=="bPendingDelete")
            visible&=!(type&128u);
        else if(field=="Rotation")up=std::abs(int(data.u32()&65535u)-16384)<=256;
        else if(field=="Skins")fire=data.count(1)==1&&data.compact()==flames;
        else if(field=="mSpeedRange")speed=std::max(speed,data.f32());
        else if(field=="mSizeRange")size=std::max(size,data.f32());
        else if(field=="mLifeRange")life=std::max(life,data.f32());
        else if(field=="mRegenPause")paused=(type&128u)!=0;
        else if(field=="mRegenOnTime")on=data.f32();
        else if(field=="mRegenOffTime")off=data.f32();
    });
    // Exclude the smaller wall sconces, smoke, and distant sky sprites
    // that use the same atlas. Only the tall narrow jets need this light.
    if(!visible||!pos||!up||!fire||!(speed>=900&&speed<=1100&&
       size>=200&&size<=300&&life>=1.5f&&life<=2.5f))return;
    const float duty=paused&&on>0&&off>0&&std::isfinite(on+off)?on/(on+off):1.f;
    // Keep a soft, stable contribution off camera. Visible LargeFlames
    // sprites add a separate moving highlight in the bridge.
    detail.lights.push_back({{pos->x,pos->y,pos->z+.46f*speed*life},
        size*3.3f,{1.f,.39f,.075f},1.05f*duty});
    detail.flameLights.resize(detail.lights.size());
    detail.flameLights.back()=jetAnchor;
}

inline void appendFixtureLights(const LevelPackage& map,RayMaterials& detail){
    int tank=0,lava=0;
    int cage=0,white=0,plate=0,streak=0,flames=0;
    int base=0,newBase=0,locker=0,charger=0;
    for(size_t i=0;i<map.imports.size();++i){
        const int ref=-int(i+1);
        const auto& id=map.objectName(ref);
        const int group=map.object(ref).outer;
        if(group>=0||std::size_t(-(group+1))>=map.imports.size())continue;
        if(id=="xWeaponBase"&&map.objectName(group)=="XGame")base=ref;
        if(id=="NewWeaponBase"&&map.objectName(group)=="XGame")newBase=ref;
        if(id=="WeaponLocker"&&map.objectName(group)=="XWeapons")locker=ref;
        if(id=="UDamageCharger"&&map.objectName(group)=="XGame")charger=ref;
        if(id!="Ligjht1"&&id!="White_Unlit"&&id!="GridPlate"&&id!="WhiteStreak01aw"&&id!="LargeFlames"&&
           id!="tankglass-finalblend"&&id!="cp_lava1combine1_epic")continue;
        const int package=map.object(group).outer;
        if(package>=0||std::size_t(-(package+1))>=map.imports.size()||map.object(package).outer)continue;
        const auto& folder=map.objectName(group);
        const auto& root=map.objectName(package);
        if(id=="tankglass-finalblend"&&folder=="tankstuff"&&root=="dom-goose")tank=ref;
        if(id=="cp_lava1combine1_epic"&&folder=="Shaders"&&root=="H_E_L_Ltx")lava=ref;
        if(id=="LargeFlames"&&folder=="MultiFrame"&&root=="EmitterTextures")flames=ref;
        if(id=="Ligjht1"&&folder=="Lights"&&root=="AbaddonHardware")cage=ref;
        if(id=="White_Unlit"&&folder=="SolidColours"&&root=="UCGeneric")white=ref;
        if(id=="GridPlate"&&folder=="JumpPad"&&root=="EpicParticles")plate=ref;
        if(id=="WhiteStreak01aw"&&folder=="Beams"&&root=="EpicParticles")streak=ref;
    }
    const bool lab=tank&&lava&&!_wcsicmp(map.path.stem().wstring().c_str(),L"DM-Insidious");
    // Each run is a continuous strip, even where level batching has
    // combined several spans into a single static mesh. Keep its wash
    // just in front of the lens rather than inside the opaque housing.
    const auto levelName=map.path.stem().wstring();
    if(!_wcsicmp(levelName.c_str(),L"CTF-Paydor-Alpha-2")||
       !_wcsicmp(levelName.c_str(),L"CTF-Paydor-Alpha-3")){
        auto led=[&](float x,float y,float z,bool blue){
            if(detail.lights.size()<RayMaterials::maxLights)
                detail.lights.push_back({{x,y,z},blue?154.f:125.f,
                    {blue?.04f:1.f,blue?.42f:.034f,blue?1.f:.017f},.69f});
        };
        for(auto run:{std::pair{2878.f,3130.f},std::pair{3142.f,3480.f},std::pair{3492.f,3938.f}}){
            const int count=int(std::ceil((run.second-run.first)/82.f));
            for(int i=0;i<count;++i)led(run.first+(run.second-run.first)*(i+.5f)/count,-2959.f,198.f,true);
        }
        for(int i=0;i<16;++i){
            const float x=-4384.68f+(i*.5f-.25f)*190.32f;
            led(x,2521.f,68.f,false);
            led(x,3062.f,68.f,false);
        }
    }
    if(!(cage&&white)&&!plate&&!base&&!newBase&&!locker&&!charger&&!flames&&!lab)return;
    for(size_t i=0;i<map.exports.size()&&detail.lights.size()<RayMaterials::maxLights;++i){
        try {
            const auto& kind=map.className(int(i+1));
            const auto& entry=map.exports[i];
            if(lab&&kind=="StaticMeshActor"){
                const auto a=meshes::placement(map,entry);
                if(a.hidden||a.skins.empty())continue;
                const int skin=a.skins.front();
                if(skin==tank){
                    // The pivot is on the rear support. Place the soft
                    // turquoise spill just beyond the glass facing the room.
                    detail.lights.push_back({{a.location.x-49.f,a.location.y-50.f,a.location.z},
                                             213.f,{.06f,.93f,1.f},.56f});
                }else if(skin>0&&map.objectName(skin)=="GrateBlend"&&map.object(skin).outer>0&&
                         map.objectName(map.object(skin).outer)=="Grates"){
                    // The grate is part of the static shadow mesh. The
                    // glowing pool casts light through its openings.
                    detail.embers.push_back(uint32_t(detail.lights.size()));
                    detail.lights.push_back({{a.location.x,a.location.y,a.location.z+72.f},
                                             285.f,{1.f,.275f,.044f},1.12f});
                }
            }
            if(cage&&white&&kind=="StaticMeshActor"){
                const auto a=meshes::placement(map,entry);
                if(a.hidden||a.mesh!=cage||a.skins.size()<3||a.skins[2]!=white||
                   a.pivot.x||a.pivot.y||a.pivot.z||a.scale.y<=0||a.scale.y>16)continue;
                // Grendelkeep. Local +Y faces out of the lamp. The luminous
                // insert ends at 13, with the grille extending to 16.
                const float sr=std::sin(a.roll),cr=std::cos(a.roll);
                const float sy=std::sin(a.yaw),cy=std::cos(a.yaw),sp=std::sin(a.pitch);
                const float x=sr*sp*cy-cr*sy,y=sr*sp*sy+cr*cy,z=-sr*std::cos(a.pitch);
                // Place the source outside the grille. A forward-only
                // cone left the entire wall around the fitting unlit.
                // Let the actual metal housing occlude the light.
                const float offset=24.f*a.scale.y;
                detail.lights.push_back({{a.location.x+x*offset,a.location.y+y*offset,a.location.z+z*offset},
                    std::clamp(210.f*a.scale.y,165.f,510.f),{1.f,.94f,.82f},.68f});
            }
            const bool weapon=entry.type<0&&(entry.type==base||entry.type==newBase||
                                            entry.type==locker||entry.type==charger);
            const bool jet=flames&&kind=="xEmitter";
            if(!weapon&&!jet&&(!plate||kind!="Emitter"))continue;
            auto actor=map.reader(entry);
            if(entry.flags&0x02000000u){
                int node=actor.compact();
                actor.compact();actor.skip(12);
                if(node)actor.compact();
            }
            if(jet){
                appendFlameJet(map,actor,flames,detail);
                continue;
            }
            if(weapon){
                appendWeaponSpot(map,actor,kind,detail);
                continue;
            }
            bool hidden=false;
            std::optional<meshes::Point> pos;
            std::optional<Reader> sprites;
            properties(map,actor,[&](const std::string& field,unsigned type,Reader data){
                if(field=="Location")pos=meshes::point(data);
                if(field=="Emitters")sprites=data;
                if(field=="bHidden"||field=="bDeleteMe"||field=="bPendingDelete")hidden|=(type&128u)!=0;
            });
            if(hidden||!pos||!sprites)continue;
            // UTJumpPad is an invisible navigation point. Mappers choose
            // a separate emitter and colour for each pad. GridPlate anchors
            // the field. Its upward streaks may have a different tint.
            bool pad=false,yellow=false;
            for(auto n=std::min<size_t>(16,sprites->count(1));n;--n){
                const int ref=sprites->compact();
                if(ref<=0||map.className(ref)!="SpriteEmitter")continue;
                auto sprite=map.reader(map.object(ref));
                if(sprite.remaining()>4096)continue;
                int texture=0;
                std::optional<Reader> colors;
                bool scaled=false,disabled=false;
                properties(map,sprite,[&](const std::string& field,unsigned type,Reader data){
                    if(field=="Texture")texture=data.compact();
                    if(field=="ColorScale")colors=data;
                    if(field=="UseColorScale")scaled=(type&128u)!=0;
                    if(field=="Disabled")disabled=(type&128u)!=0;
                });
                if(disabled||!texture||(texture!=plate&&texture!=streak))continue;
                pad|=texture==plate;
                if(!scaled||!colors)continue;
                for(auto count=std::min<size_t>(16,colors->count(1));count;--count){
                    properties(map,*colors,[&](const std::string& field,unsigned,Reader data){
                        if(field!="Color"||data.remaining()!=4)return;
                        const unsigned b=data.u8(),g=data.u8(),r=data.u8();
                        yellow|=r>=80&&g*10>=r*6&&g*10<=r*11&&b*5<g*3;
                    });
                }
            }
            if(pad&&yellow)detail.lights.push_back({{pos->x,pos->y,pos->z+36.f},
                                                    225.f,{1.f,.74f,.11f},.76f});
        }catch(const std::exception&){} // An unsupported actor must not discard the level.
    }
}
}
