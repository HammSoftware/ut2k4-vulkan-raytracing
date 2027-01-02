// SPDX-License-Identifier: MPL-2.0
// UE2 omits the first person body and off-screen actors from a world draw.
// Request their current posed streams only. No extra scene or camera render.
class MirrorPoses extends Interaction;

// DynamicActors never visits static pickup bases.
var LevelInfo StationLevel;
var array<Actor> Stations;
var array<Pickup> FixedPickups;
var array<Pickup> LiveItems;
// Class and formatted position are safe across actor slot reuse. Keep
// neither a persistent pointer to a dynamic pickup nor its visibility.
struct CachedLight
{
    var class<Actor> Kind;
    var int Radius;
    var vector Centre;
    var string Token;
};
var array<CachedLight> LightSlots;
var int NextLight;
var array<Actor> FixedVehicles, VehicleParts;
struct RestPose
{
    var name Source;
    var Mesh Model;
    var StaticMesh Geometry;
    var Material Skin[4];
    var int NumSkins, Health;
    var vector Origin, Scale, Pivot;
    var rotator Angles;
    var float Size, Deadline;
};
var array<RestPose> Parked;
var bool Parking;
var array<Emitter> FixedEffects;
var string LightText;
var int LightCount;
// PostRender belongs to an Interaction, not the level. A destroyed
// emitter can be reclaimed before its next pass. Even an object equality
// test would ask the stale pointer whether it is pending deletion.
struct CombatPulse
{
    var name Source;
    var float Start;
};
var array<CombatPulse> Pulses;
var int PulseCount;

// Match the live name as well as mesh, transform and materials. Slots can
// change hands after a pickup is destroyed or a weapon is dropped.
struct PickupPose
{
    var name Source;
    var StaticMesh Model;
    var Material Skin[4];
    var int NumSkins, Light;
    var int LastYaw;
    var string ReplayToken;
    var vector Origin, Scale, Pivot;
    var rotator Angles;
    var float Size;
};
var array<PickupPose> Poses;
var array<Actor> Props;
// Stock LockerWeapon uses eight single-particle MeshEmitters. Their
// meshes are rigid after the locker assigns its loadout. The separate
// FX_WeaponLocker and the animated spark particles still draw every tick.
struct RackGun
{
    var StaticMesh Model;
    var int Active;
    var bool Disabled;
    var vector Offset;
    var RangeVector Spin, Size;
};
struct RackPose
{
    var RackGun Gun[8];
};
var array<Emitter> Racks;
var array<RackPose> Layouts;
var int Pending[12], PendingCount;
// Used only until the replay batch is flushed within this PostRender.
var Actor PendingSource[12];
var string Replay;
var bool Recording, LegacyLights;

event NotifyLevelChange()
{
    local int I;
    Pulses.Length=0;
    PulseCount=0;
    for (I=0; I<PendingCount; ++I) PendingSource[I]=None;
    StationLevel=None;
    Stations.Length=0;
    FixedPickups.Length=0;
    LiveItems.Length=0;
    LightSlots.Length=0;
    FixedVehicles.Length=0;
    VehicleParts.Length=0;
    Parked.Length=0;
    Parking=false;
    FixedEffects.Length=0;
    LightText="";
    LightCount=0;
    Poses.Length=0;
    Props.Length=0;
    Racks.Length=0;
    Layouts.Length=0;
    PendingCount=0;
    Replay="";
    Recording=false;
}

// ONSWeapon is an Actor in its own right. The corresponding seat
// (ONSWeaponPawn) may have no visible mesh or no driver. Collect each
// third-person component by its own visibility and animation state.
function bool VehicleMesh(Actor A)
{
    if (A.DrawType!=DT_Mesh && A.DrawType!=DT_StaticMesh)
        return false;
    if (Vehicle(A)!=None || A.IsA('ONSWeapon') || A.IsA('VehiclePart'))
        return true;
    if (Pawn(A)!=None || Inventory(A)!=None || WeaponAttachment(A)!=None ||
        Projectile(A)!=None || Pickup(A)!=None || A.IsA('ONSHUDOverlay'))
        return false;
    return Vehicle(A.Base)!=None || Vehicle(A.Owner)!=None ||
           (A.Base!=None && A.Base.IsA('ONSWeapon'));
}

function FindStations(PlayerController PC)
{
    local Actor A;
    local bool Outrigger, IceTomb;
    StationLevel=PC.Level;
    LegacyLights=false;
    Outrigger=PC.Level.NetMode==NM_Standalone && (string(PC.Level.Outer.Name) ~= "DOM-OutRigger");
    IceTomb=string(PC.Level.Outer.Name) ~= "DM-Icetomb";
    Stations.Length=0;
    FixedPickups.Length=0;
    FixedVehicles.Length=0;
    FixedEffects.Length=0;
    foreach PC.AllActors(class'Actor', A)
    {
        // The large upper pool extends past its own 1300 unit draw
        // distance. Keep all five stock water sheets until zone/fog
        // culling, including the native wave geometry and opacity map.
        if (IceTomb && A.Class==class'FluidSurfaceInfo' && A.CullDistance==1300 &&
            !A.bHidden && !A.bDeleteMe && A.Skins.Length==1 &&
            (string(A.Skins[0]) ~= "H_E_L_Ltx.Shaders.cp_watertest1"))
        {
            A.CullDistance=0;
        }
        // The shipping map saved its animated sky as a brush without
        // a Model. Restore the native xProcMesh draw path for that one
        // sky actor only. Leave networked games and teleporters alone.
        if (Outrigger && A.Class==class'xProcMesh' && A.Name=='xProcMesh0' &&
            A.DrawType==DT_Brush && !A.bHidden && !A.bDeleteMe && !A.bOnlyOwnerSee &&
            SkyZoneInfo(A.Region.Zone)!=None && A.StaticMesh!=None &&
            A.StaticMesh.Name=='ProcMeshTest_05' && A.Skins.Length==1 &&
            (string(A.Skins[0]) ~= "Bastien.Effects.RockTest"))
        {
            A.SetDrawType(class'xProcMesh'.default.DrawType);
            Log("VulkanMenu: restored Outrigger sky" @ A @ A.DrawType);
        }
        // The stock locker housing is already part of the level BLAS.
        // A second DrawActor can fault in v3374's static mesh batches.
        // Locker weapons and emitters are separate dynamic actors.
        if (A.bStatic && A.Class.Name=='WeaponLocker' && A.DrawType==DT_StaticMesh &&
            (string(A.Class) ~= "XWeapons.WeaponLocker") &&
            (string(A.StaticMesh) ~= "NewWeaponStatic.WeaponLockerM"))
            continue;
        if (A.bStatic && (xPickUpBase(A)!=None || Pickup(A)!=None))
            Stations[Stations.Length]=A;
        if (A.bStatic && Pickup(A)!=None)
            FixedPickups[FixedPickups.Length]=Pickup(A);
        if (A.bStatic && Emitter(A)!=None)
            FixedEffects[FixedEffects.Length]=Emitter(A);
        if (A.bStatic && VehicleMesh(A))
            FixedVehicles[FixedVehicles.Length]=A;
    }
}

function SendLights(PlayerController PC)
{
    if (LightCount==0)
        return;
    PC.ConsoleCommand("VULKANMENU LIGHTS"$LightText);
    LightCount=0;
    LightText="";
}

function int PickupKind(Pickup A)
{
    if (A.IsA('BioAmmoPickup')) return 150;
    if (A.IsA('ShockAmmoPickup')) return 101;
    if (A.IsA('LinkAmmoPickup')) return 102;
    if (A.IsA('SniperAmmoPickup')) return 103;
    if (A.IsA('RocketAmmoPickup')) return 104;
    if (A.IsA('FlakAmmoPickup')) return 105;
    if (A.IsA('Ammo') || A.IsA('UTAmmoPickup') || InStr(Caps(string(A.Class.Name)),"AMMOPICKUP")>=0)
        return 106;
    if (A.IsA('MiniHealthPack')) return 76;
    if (A.IsA('SuperHealthPack')) return 208;
    if (A.IsA('HealthPack')) return 144;
    if (A.IsA('UDamagePack')) return 190;
    if (A.IsA('SuperShieldPack')) return 196;
    if (A.IsA('ShieldPack')) return 160;
    if (A.IsA('AdrenalinePickup')) return 90;
    // Keep the electric core centred on the live pickup, even offscreen.
    if (A.IsA('TransPickup')) return 421;
    // The Link pickup has the same gold motes as the other weapon bases.
    // The green tube belongs to the equipped model.
    if (A.IsA('WeaponPickup')) return 100;
    return 0;
}

// Only send the live pickup, never the permanent charger. A collected
// item must leave no glow while it sleeps or respawns.
function PickupLight(PlayerController PC,Pickup A)
{
    local int Radius,I;
    local vector Centre;
    if (A==None || A.bHidden || A.bDeleteMe || A.DrawType==DT_None ||
        A.bOnlyOwnerSee || SkyZoneInfo(A.Region.Zone)!=None)
        return;
    I=NextLight++;
    if (I>=LightSlots.Length) LightSlots.Length=I+1;
    if (LightSlots[I].Kind!=A.Class)
    {
        LightSlots[I].Kind=A.Class;
        LightSlots[I].Radius=PickupKind(A);
        LightSlots[I].Token="";
    }
    Radius=LightSlots[I].Radius;
    if (Radius==0) return;
    if (Radius==150) Centre=vect(0,0,13.2);
    if (Centre==A.PrePivot)
        Centre=A.Location;
    else
        Centre=A.Location + (((Centre-A.PrePivot)*A.DrawScale3D*A.DrawScale) >> A.Rotation);
    if (LightSlots[I].Token=="" || LightSlots[I].Centre!=Centre)
    {
        LightSlots[I].Centre=Centre;
        LightSlots[I].Token=" "$Radius @ Centre;
    }
    LightText=LightText$LightSlots[I].Token;
    ++LightCount;
    if (LightCount==4)
        SendLights(PC);
}

// Each DynamicActors pass visits an effect once. Keep the names found
// this pass at the front. Drop the unseen tail before the next pass.
function BeginPulses()
{
    if (Pulses.Length!=PulseCount) Pulses.Length=PulseCount;
    PulseCount=0;
}

function float PulseAge(name Source, float Now)
{
    local int I;
    local CombatPulse Pulse;
    for (I=PulseCount; I<Pulses.Length; ++I)
        if (Pulses[I].Source==Source) break;
    if (I<Pulses.Length)
        Pulse=Pulses[I];
    else
    {
        Pulse.Source=Source;
        Pulse.Start=Now;
        Pulses.Length=I+1;
    }
    if (I!=PulseCount) Pulses[I]=Pulses[PulseCount];
    Pulses[PulseCount]=Pulse;
    ++PulseCount;
    return Now-Pulse.Start;
}

// Use a single live actor per effect. Its attachment sprites and rings
// must not multiply the energy of the explosion.
function CombatLight(PlayerController PC,Actor A)
{
    local int Kind;
    local vector EndPoint;
    local float Fade;
    if (A.bDeleteMe || A.bHidden) return;
    switch (A.Class.Name)
    {
        case 'ShockBeamEffect':
        case 'ShockBeamCoil':
            if (xEmitter(A)==None) return;
            EndPoint=xEmitter(A).mSpawnVecA;
            Kind=1;
            break;
        case 'ShockProjectile': case 'ShockRifleProjectile': Kind=2; break;
        case 'ShockExplosion': case 'ShockAltExplosion': Kind=3; break;
        case 'ShockCombo': case 'ShockComboCore': Kind=4; break;
        case 'RedeemerExplosion': Kind=5; break;
        default: return;
    }
    Fade=1.;
    // Particle systems can end with LifeSpan still zero. Time their light
    // envelope from the first observed frame, independently of frame rate.
    if (Kind>=3)
    {
        Fade=PulseAge(A.Name,PC.Level.TimeSeconds);
        if (Kind==5) Fade=1.-FMax(0.,Fade-0.18)/2.0;
        else if (Kind==4) Fade=1.-FMax(0.,Fade-0.12)/1.1;
        else Fade=1.-Fade/0.55;
        if (Fade<=0.) return;
        Fade=Fade*Fade;
    }
    if (Kind!=2 && A.LifeSpan>0. && A.Default.LifeSpan>0.)
        Fade=FMin(Fade,1.4*A.LifeSpan/A.Default.LifeSpan);
    PC.ConsoleCommand("VULKANMENU PULSE" @ Kind @ A.Location @ EndPoint @ Fade);
}

// With reflections disabled, ask for only the particle streams whose
// light can still reach the screen. Do not capture the rest of the world.
function LightEffect(Canvas C,PlayerController PC,Actor A,optional int Kind)
{
    local int I;
    local Emitter FX;
    if (A==None || A.bHidden || A.bDeleteMe || A.DrawType==DT_None ||
        A.bOnlyOwnerSee || SkyZoneInfo(A.Region.Zone)!=None)
        return;
    FX=Emitter(A);
    if (A.IsA('Spiral'))
        Kind=1;
    else if (FX!=None)
        for (I=0; I<FX.Emitters.Length && Kind==0; ++I)
            if (FX.Emitters[I]!=None && FX.Emitters[I].Texture!=None)
            {
                if (FX.Emitters[I].Texture.Name=='HotBolt01aw') Kind=2;
                else if (FX.Emitters[I].Texture.Name=='LargeFlames') Kind=3;
            }
    if (Kind!=0 && PC.ConsoleCommand("VULKANMENU LIGHTFX" @ Kind @ A.Location)=="DRAW")
        C.DrawActor(A,false,false);
}

function RecordItem(Canvas C,PlayerController PC,Actor A,int I)
{
    // The UE2 shell is a second, cube-only material. Its 2D texture
    // alone does not distinguish the health and armour glass.
    local int Shell;
    local string Command;
    if (A.IsA('HealthPack') || A.IsA('SuperHealthPack')) Shell=1;
    else if (A.IsA('UDamagePack')) Shell=2;
    else if (A.IsA('ShieldPack') || A.IsA('SuperShieldPack')) Shell=3;
    Command="VULKANMENU RECORD" @ I @ (A.Rotation.Yaw & 65535) @ A.Location @ Shell;
    if (Poses[I].Light>0) Command=Command @ Poses[I].Light;
    PC.ConsoleCommand(Command);
    Recording=true;
    C.DrawActor(A,false,false);
}

// Keep the command small even at the largest slot and yaw. A bit in
// the reply requests a fresh DrawActor, e.g. after a device reset.
function ReplayItems(Canvas C,PlayerController PC)
{
    local int Misses,J,I;
    local string Result;
    if (PendingCount==0)
        return;
    Result=PC.ConsoleCommand("VULKANMENU ITEMS"$Replay);
    Recording=false;
    if (Left(Result,2)=="OK")
        Misses=int(Mid(Result,3));
    else
        Misses=-1;
    for (J=0; J<PendingCount; ++J)
    {
        if ((Misses & (1<<J))!=0)
        {
            I=Pending[J];
            RecordItem(C,PC,PendingSource[J],I);
        }
        PendingSource[J]=None;
    }
    PendingCount=0;
    Replay="";
}

function QueueReplay(Canvas C,PlayerController PC,Actor A,int I)
{
    local int Yaw;
    Yaw=A.Rotation.Yaw & 65535;
    if (Poses[I].LastYaw!=Yaw || Poses[I].ReplayToken=="")
    {
        Poses[I].LastYaw=Yaw;
        Poses[I].ReplayToken=" "$((I<<16) | Yaw);
    }
    Replay=Replay$Poses[I].ReplayToken;
    Pending[PendingCount]=I;
    PendingSource[PendingCount]=A;
    ++PendingCount;
    if (PendingCount==ArrayCount(Pending))
        ReplayItems(C,PC);
}

function SubmitRack(Canvas C,PlayerController PC,Emitter A,int R,int I)
{
    local MeshEmitter M;
    local RackGun G;
    local RangeVector Zero;
    local int J;
    local bool Same;
    if (I>=1024)
    {
        SubmitPickup(C,PC,A,I);
        return;
    }
    if (I>=Poses.Length) Poses.Length=I+1;
    if (R>=Layouts.Length) Layouts.Length=R+1;
    Same=Poses[I].Source==A.Name && Poses[I].Origin==A.Location && Poses[I].Angles==A.Rotation &&
        Poses[I].Size==A.DrawScale && Poses[I].Scale==A.DrawScale3D && A.OverlayMaterial==None;
    for (J=0; J<8; ++J)
    {
        M=MeshEmitter(A.Emitters[J]);
        if (M==None || M.MaxParticles!=1 || (M.SpinParticles && M.SpinsPerSecondRange!=Zero))
        {
            Poses[I].Source='None';
            SubmitPickup(C,PC,A,I);
            return;
        }
        G.Model=M.StaticMesh;
        G.Active=M.ActiveParticles;
        G.Disabled=M.Disabled;
        G.Offset=M.StartLocationOffset;
        G.Spin=M.StartSpinRange;
        G.Size=M.StartSizeRange;
        if (Layouts[R].Gun[J]!=G)
        {
            Layouts[R].Gun[J]=G;
            Same=false;
        }
    }
    if (Same)
    {
        QueueReplay(C,PC,A,I);
        return;
    }
    Poses[I].Source=A.Name;
    Poses[I].Origin=A.Location;
    Poses[I].Angles=A.Rotation;
    Poses[I].Size=A.DrawScale;
    Poses[I].Scale=A.DrawScale3D;
    Poses[I].Light=0;
    RecordItem(C,PC,A,I);
}

function SubmitPickup(Canvas C,PlayerController PC,Actor A,int I,optional Pickup Item)
{
    local int J;
    if (A==None || A.bHidden || A.bDeleteMe || A.DrawType==DT_None ||
        A.bOnlyOwnerSee || SkyZoneInfo(A.Region.Zone)!=None)
        return;
    // A mover parked at a keyframe can reuse its rigid mesh. Check its
    // actual transform below, including the first frame it moves again.
    if (I>=1024 || A.DrawType!=DT_StaticMesh || A.StaticMesh==None ||
        A.Skins.Length>4 || A.OverlayMaterial!=None)
    {
        if (Item!=None) PickupLight(PC,Item);
        if (Recording)
        {
            PC.ConsoleCommand("VULKANMENU PICKUPS");
            Recording=false;
        }
        C.DrawActor(A,false,false);
        return;
    }
    if (I>=Poses.Length)
        Poses.Length=I+1;
    else if (Poses[I].Source==A.Name && Poses[I].Model==A.StaticMesh &&
        Poses[I].NumSkins==A.Skins.Length && Poses[I].Origin==A.Location &&
        Poses[I].Pivot==A.PrePivot &&
        Poses[I].Size==A.DrawScale && Poses[I].Scale==A.DrawScale3D &&
        Poses[I].Angles.Pitch==A.Rotation.Pitch && Poses[I].Angles.Roll==A.Rotation.Roll)
    {
        for (J=0; J<A.Skins.Length; ++J)
            if (Poses[I].Skin[J]!=A.Skins[J])
                break;
        if (J==A.Skins.Length)
        {
            if (Poses[I].Light<0) PickupLight(PC,Item);
            QueueReplay(C,PC,A,I);
            return;
        }
    }
    Poses[I].Source=A.Name;
    Poses[I].Model=A.StaticMesh;
    Poses[I].NumSkins=A.Skins.Length;
    for (J=0; J<A.Skins.Length; ++J)
        Poses[I].Skin[J]=A.Skins[J];
    Poses[I].Origin=A.Location;
    Poses[I].Pivot=A.PrePivot;
    Poses[I].Size=A.DrawScale;
    Poses[I].Scale=A.DrawScale3D;
    Poses[I].Angles=A.Rotation;
    // ITEMS is sent only for this frame's live actors. A centred pickup
    // reuses the pivot already sent in RECORD, avoiding per-frame vector
    // formatting and parsing. Offset lights still follow the live yaw.
    Poses[I].Light=0;
    if (Item!=None)
    {
        if (!LegacyLights && A.PrePivot==vect(0,0,0))
            Poses[I].Light=PickupKind(Item);
        else
            Poses[I].Light=-1;
        if (Poses[I].Light==150) Poses[I].Light=-1;
        if (Poses[I].Light<0) PickupLight(PC,Item);
    }
    RecordItem(C,PC,A,I);
}

// An unoccupied vehicle can still receive a physics impulse. Test the
// actual transform and driver every frame. Stagger bone-only resamples
// while parked so an entire team base never refreshes on the same tick.
function SubmitVehicle(Canvas C,PlayerController PC,Actor A,int I)
{
    local int J, Reuse;
    local Vehicle V;
    V=Vehicle(A);
    if (V==None) V=Vehicle(A.Base);
    if (V==None) V=Vehicle(A.Owner);
    if (I>=256 || V==None || V.Controller!=None || V.Driver!=None || V.Health<=0 ||
        A.Velocity!=vect(0,0,0) || V.Velocity!=vect(0,0,0) || A.Skins.Length>4 ||
        A.OverlayMaterial!=None || A.bHidden || A.IsAnimating())
    {
        if (I<Parked.Length) Parked[I].Source='None';
        if (Parking) PC.ConsoleCommand("VULKANMENU VEHICLES");
        Parking=false;
        C.DrawActor(A,false,false);
        return;
    }
    if (I>=Parked.Length) Parked.Length=I+1;
    if (Parked[I].Source==A.Name && Parked[I].Health==V.Health &&
        Parked[I].Origin==A.Location && Parked[I].Angles==A.Rotation &&
        Parked[I].Model==A.Mesh && Parked[I].Geometry==A.StaticMesh &&
        Parked[I].Scale==A.DrawScale3D && Parked[I].Size==A.DrawScale &&
        Parked[I].Pivot==A.PrePivot && Parked[I].NumSkins==A.Skins.Length &&
        PC.Level.TimeSeconds<Parked[I].Deadline)
    {
        for (J=0; J<A.Skins.Length; ++J)
            if (Parked[I].Skin[J]!=A.Skins[J]) break;
        if (J==A.Skins.Length) Reuse=1;
    }
    Parking=true;
    if (PC.ConsoleCommand("VULKANMENU PARK" @ I @ Reuse)=="OK") return;
    Parked[I].Source=A.Name;
    Parked[I].Health=V.Health;
    Parked[I].Origin=A.Location;
    Parked[I].Angles=A.Rotation;
    Parked[I].Model=A.Mesh;
    Parked[I].Geometry=A.StaticMesh;
    Parked[I].Size=A.DrawScale;
    Parked[I].Scale=A.DrawScale3D;
    Parked[I].Pivot=A.PrePivot;
    Parked[I].NumSkins=A.Skins.Length;
    for (J=0; J<A.Skins.Length; ++J)
        Parked[I].Skin[J]=A.Skins[J];
    Parked[I].Deadline=PC.Level.TimeSeconds+0.12+0.011*((I*7)%11);
    C.DrawActor(A,false,false);
}

// Local lighting still reaches the desk when its source is off screen.
// A shattered monitor leaves the tower running. Loss of power replaces
// the panel's first material, even if the glass is still intact.
function DeskLight(PlayerController PC,Actor A)
{
    if (A.bHidden || A.bDeleteMe || A.StaticMesh==None) return;
    if (A.StaticMesh.Name=='RGBTower')
        PC.ConsoleCommand("VULKANMENU TOWER" @ A.Location @ A.Rotation);
    else if (A.StaticMesh.Name=='Panoramadisplay' &&
             (A.Skins.Length==0 || A.Skins[0]==None || A.Skins[0].Name=='NulfStart'))
        PC.ConsoleCommand("VULKANMENU SCREEN" @ A.Location @ A.Rotation);
}

// UE2 keeps the headlight actors attached while parked. bCorona is
// switched on by the vehicle, independently of visibility and DrawType.
function VehicleLamp(PlayerController PC, Actor A)
{
    local Vehicle V;
    // ONSBrakelightCorona derives from the front-lamp class.
    if (A.bDeleteMe || A.bHidden || A.IsA('ONSBrakelightCorona')) return;
    V=Vehicle(A.Owner);
    if (V==None) V=Vehicle(A.Base);
    if (V!=None && V.Health>0 && !V.bDeleteMe && !V.bHidden &&
        (A.IsA('ONSHeadlightCorona') || A.IsA('BulldogHeadlightCorona') ||
         InStr(Caps(string(A.Class.Name)),"HEADLIGHT")>=0))
        PC.ConsoleCommand("VULKANMENU HEADLAMP" @ A.Location @ A.Rotation);
}

// Follow the native STAT FPS switch and live STAT FPOS margins. Restore
// the canvas before scene collection or any subsequent HUD interactions.
function DrawFrameRate(Canvas C, PlayerController PC)
{
    local string Info, LabelText;
    local int SplitAt, Rate, Margin, Top, X, Y;
    local float W, H, OldX, OldY, OldYL, ScaleX, ScaleY;
    local float OriginX, OriginY, ClipX, ClipY, SpacingX, SpacingY;
    local color OldColor;
    local font OldFont;
    local byte OldStyle;
    local bool Centered, ForceAlpha;

    Info=PC.ConsoleCommand("VULKANMENU FPS");
    SplitAt=InStr(Info," ");
    if (SplitAt<=0 || C.MedFont==None) return;
    Rate=int(Left(Info,SplitAt));
    Info=Mid(Info,SplitAt+1);
    SplitAt=InStr(Info," ");
    if (Rate<=0 || SplitAt<=0) return;
    Margin=int(Left(Info,SplitAt));
    Top=int(Mid(Info,SplitAt+1));
    LabelText=Rate $ " gen FPS";

    OldColor=C.DrawColor; OldFont=C.Font; OldStyle=C.Style;
    OldX=C.CurX; OldY=C.CurY; OldYL=C.CurYL; Centered=C.bCenter;
    ScaleX=C.FontScaleX; ScaleY=C.FontScaleY;
    SpacingX=C.SpaceX; SpacingY=C.SpaceY;
    OriginX=C.OrgX; OriginY=C.OrgY; ClipX=C.ClipX; ClipY=C.ClipY;
    ForceAlpha=C.bForceAlpha; C.bForceAlpha=false;
    C.Font=C.MedFont; C.Style=1; C.bCenter=false;
    C.FontScaleX=1; C.FontScaleY=1; C.SpaceX=0; C.SpaceY=0;
    C.SetOrigin(0,0); C.SetClip(C.SizeX,C.SizeY);
    C.SetPos(0,0);
    C.StrLen(LabelText,W,H);
    X=Clamp(C.SizeX-Margin-int(W),0,Max(0,C.SizeX-int(W)-1));
    Y=Clamp(Top+2*int(H),0,Max(0,C.SizeY-int(H)-1));
    // STAT FPS draws MedFont once. The glyphs already contain the shadow.
    C.SetPos(X,Y);
    if (Rate<20) C.SetDrawColor(255,0,0,255);
    else if (Rate<30) C.SetDrawColor(255,0,255,255);
    else if (Rate<40) C.SetDrawColor(255,255,0,255);
    else C.SetDrawColor(0,255,0,255);
    C.DrawText(LabelText,false);
    C.bForceAlpha=ForceAlpha;
    C.Font=OldFont; C.DrawColor=OldColor; C.Style=OldStyle;
    C.CurX=OldX; C.CurY=OldY; C.CurYL=OldYL; C.bCenter=Centered;
    C.FontScaleX=ScaleX; C.FontScaleY=ScaleY;
    C.SpaceX=SpacingX; C.SpaceY=SpacingY;
    C.OrgX=OriginX; C.OrgY=OriginY; C.ClipX=ClipX; C.ClipY=ClipY;
}

function PostRender(Canvas C)
{
    local PlayerController PC;
    local Pawn P;
    local Actor FX;
    local int I,J,K,R,N;
    local Pickup Item;
    local string Mode, SkinList, SkinPath;
    local int Slot;
    local Emitter Lamp;
    local Projectile Orb;
    local xEmitter Shaft;
    local bool UpdateSky;
    if (C == None || C.Viewport == None)
        return;
    PC = C.Viewport.Actor;
    if (PC == None || PC.Level == None)
        return;
    DrawFrameRate(C,PC);
    // The bridge knows whether this frame contains any reflective draw,
    // including the view weapon, water or glass on a stock map.
    Mode=PC.ConsoleCommand("VULKANMENU POSE");
    if (Mode!="POSE" && Mode!="OFF")
        return;
    if (StationLevel!=PC.Level)
        FindStations(PC);
    BeginPulses();
    LightText="";
    LightCount=0;
    NextLight=0;
    for (I=0; I<FixedPickups.Length; ++I)
        PickupLight(PC,FixedPickups[I]);
    for (I=0; I<FixedEffects.Length; ++I)
        LightEffect(C,PC,FixedEffects[I]);
    if (Mode!="POSE")
    {
        foreach PC.DynamicActors(class'Actor', FX)
        {
            if (FX.bCorona) VehicleLamp(PC,FX);
            if (FX.Name=='PDPanoramadisplay' || FX.Name=='PDRGBTower') DeskLight(PC,FX);
            if (xEmitter(FX)!=None || Emitter(FX)!=None || Projectile(FX)!=None || Effects(FX)!=None)
                CombatLight(PC,FX);
        }
        foreach PC.DynamicActors(class'Pickup', Item)
            PickupLight(PC,Item);
        SendLights(PC);
        foreach PC.DynamicActors(class'Emitter', Lamp)
            LightEffect(C,PC,Lamp);
        foreach PC.DynamicActors(class'Projectile', Orb)
            if (Orb.IsA('BioGlob') || Orb.IsA('LinkProjectile'))
                LightEffect(C,PC,Orb,4);
        foreach PC.DynamicActors(class'xEmitter', Shaft)
            if (Shaft.IsA('LinkBeamEffect') || Shaft.IsA('LightningBolt'))
                LightEffect(C,PC,Shaft,5);
        PC.ConsoleCommand("VULKANMENU ENDPOSE");
        return;
    }
    // Let the bridge pace the sky updates. Reuse the actor walk below.
    UpdateSky=PC.ConsoleCommand("VULKANMENU SKY")=="SYNC";
    // A projectile's glow, sparks, trail or beam are usually independent
    // actors. Some have no owner and others outlive the projectile itself.
    // Collect their current world-space draws, including off-screen actors.
    // First-person-only muzzle overlays are in weapon space, not the level.
    foreach PC.DynamicActors(class'Actor', FX)
    {
        if (FX.bCorona) VehicleLamp(PC,FX);
        if (FX.Name=='PDPanoramadisplay' || FX.Name=='PDRGBTower') DeskLight(PC,FX);
        if (xEmitter(FX)!=None || Emitter(FX)!=None || Projectile(FX)!=None || Effects(FX)!=None)
            CombatLight(PC,FX);
        // Skybox actors use a separate camera and a different world origin.
        // Submitting them here can also put a false blocker in the level.
        // Preserve the dynamic actor order, including hidden slots. Avoid a
        // second pass over every actor when replaying pickups below.
        Item=Pickup(FX);
        if (Item!=None)
        {
            if (N>=LiveItems.Length) LiveItems.Length=N+1;
            LiveItems[N++]=Item;
            continue;
        }
        if (FX.bHidden || FX.bDeleteMe || FX.DrawType == DT_None || FX.bOnlyOwnerSee)
            continue;
        if (SkyZoneInfo(FX.Region.Zone) != None)
        {
            if (UpdateSky && FX.StaticMesh!=None && FX.DrawType==DT_StaticMesh)
                PC.ConsoleCommand("VULKANMENU SKY" @ FX.Name @ FX.Location @ FX.Rotation);
            continue;
        }
        // A statically batched door can fault in v3374's RenderStaticMesh
        // when Canvas.DrawActor requests a second dynamic draw. Its mesh
        // comes from the level. Submit only the current rigid transform.
        if (FX.DrawType==DT_StaticMesh && Mover(FX)!=None &&
            FX.bStaticLighting && !FX.bUseDynamicLights)
        {
            if (FX.StaticMesh!=None)
                PC.ConsoleCommand("VULKANMENU MOVER" @ FX.Name @ FX.Location @ FX.Rotation);
            continue;
        }
        if (FX.Class.Name=='LockerWeapon' && Emitter(FX)!=None && Emitter(FX).Emitters.Length==8)
        {
            if (R>=Racks.Length) Racks.Length=R+1;
            Racks[R++]=Emitter(FX);
            continue;
        }
        if (VehicleMesh(FX))
        {
            if (K>=VehicleParts.Length)
                VehicleParts.Length=K+1;
            VehicleParts[K]=FX;
            ++K;
            continue;
        }
        // ShieldAltFire toggles the attachment's ShieldEffect3rd (including
        // its team variants). Its first-person ShieldEffect uses a weapon
        // FOV and must not be submitted a second time in world space.
        P = Pawn(FX);
        if (P != None)
        {
            if (P.Health > 0 || P.Physics == PHYS_KarmaRagdoll)
            {
                // DrawActor also submits attachments. Only matching material
                // paths from this pawn may use the player texture allowance.
                SkinList="";
                for (Slot=0; Slot<P.Skins.Length && Slot<16; ++Slot)
                {
                    if (P.Skins[Slot]==None) continue;
                    SkinPath=string(P.Skins[Slot]);
                    if (Len(SkinList)+Len(SkinPath)<960 && InStr(SkinPath,"|")<0 &&
                        InStr(SkinPath," ")<0 && InStr(SkinPath,Chr(10))<0 && InStr(SkinPath,Chr(13))<0)
                        SkinList=SkinList @ SkinPath;
                }
                // Keep the scope exclusion for pawns using default mesh skins.
                if (SkinList=="" && P==PC.Pawn) SkinList=" None";
                // Preserve the skin list for older drivers. A trailing actor
                // name disambiguates two nearby players in matching uniforms.
                SkinPath=string(P.Name);
                if (SkinList!="" && Len(SkinList)+Len(SkinPath)+2<=960 &&
                    InStr(SkinPath,"|")<0 && InStr(SkinPath," ")<0 &&
                    InStr(SkinPath,Chr(10))<0 && InStr(SkinPath,Chr(13))<0)
                    SkinList=SkinList $ " @" $ SkinPath;
                if (SkinList!="")
                    PC.ConsoleCommand("VULKANMENU PLAYER " $ int(P==PC.Pawn) $ SkinList);
                C.DrawActor(P, false, false);
                if (SkinList!="") PC.ConsoleCommand("VULKANMENU ENDPLAYER");
            }
        }
        // Drawing the pawn includes its third-person weapon attachment.
        else if (Projectile(FX) != None || xEmitter(FX) != None || Emitter(FX) != None ||
            Effects(FX) != None || ClientMover(FX) != None ||
            FX.IsA('MeshEffect') || FX.IsA('ShieldEffect3rd'))
            C.DrawActor(FX, false, false);
        else if ((FX.DrawType==DT_StaticMesh || FX.DrawType==DT_Mesh) &&
            WeaponAttachment(FX)==None && Weapon(FX)==None)
        {
            if (J>=Props.Length)
                Props.Length=J+1;
            Props[J]=FX;
            ++J;
        }
    }
    Props.Length=J;
    Racks.Length=R;
    VehicleParts.Length=K;
    // Keep wheels, turrets and mounted equipment in the same ray scene
    // as the hull. Their bones can move independently of the actor yaw.
    if (K!=0 || FixedVehicles.Length!=0)
    {
        PC.ConsoleCommand("VULKANMENU VEHICLES");
        Parking=false;
        for (I=0; I<K; ++I)
            SubmitVehicle(C,PC,VehicleParts[I],I);
        for (I=0; I<FixedVehicles.Length; ++I)
        {
            FX=FixedVehicles[I];
            if (FX!=None && !FX.bHidden && !FX.bDeleteMe && !FX.bOnlyOwnerSee &&
                FX.DrawType!=DT_None && SkyZoneInfo(FX.Region.Zone)==None)
                SubmitVehicle(C,PC,FX,K+I);
        }
    }
    // Keep ownership independent. On clients a visible base may have
    // no myPickup reference, and a collected weapon leaves its base.
    // Older drivers log unknown requests. Remember a refusal for this level.
    if (!LegacyLights && PC.ConsoleCommand("VULKANMENU PICKUPS LIGHTS")!="OK")
        LegacyLights=true;
    if (LegacyLights) PC.ConsoleCommand("VULKANMENU PICKUPS");
    Recording=false;
    for (I=0; I<Stations.Length; ++I)
        SubmitPickup(C,PC,Stations[I],I);
    for (R=0; R<Racks.Length; ++R)
    {
        SubmitRack(C,PC,Racks[R],R,I);
        ++I;
    }
    for (J=0; J<N; ++J)
    {
        Item=LiveItems[J];
        LiveItems[J]=None;
        SubmitPickup(C,PC,Item,I,Item);
        ++I;
    }
    for (J=0; J<Props.Length; ++J)
    {
        SubmitPickup(C,PC,Props[J],I);
        ++I;
    }
    SendLights(PC);
    ReplayItems(C,PC);
    if (Poses.Length>I)
        Poses.Length=I;
    PC.ConsoleCommand("VULKANMENU ENDPOSE");
}

defaultproperties
{
    bVisible=True
    bActive=False
    bRequiresTick=False
}
