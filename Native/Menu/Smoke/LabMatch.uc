// Isolated DM-VulkanLab bot match. Compiled as HammRoute.Paydor.
// Enter through the launcher's local URL, including its spectator override.
// Leave the match, player spawn, possession, camera and bot population to DM.
class Paydor extends Mutator;

var PlayerController PC;
var Pawn Shooter;
var Weapon Gun;
var class<Weapon> Requested;
var int Step, MaxBots, MovingBots, AmmoBefore, Wave, PeakPulses, FXCount;
var float Next, Deadline;
var bool BotsLogged;
var class<Actor> Kind[10];

function Finish(string Reason)
{
    Log("LABMATCH_TEST" @ Reason @ "step" @ Step @ "time" @ Level.TimeSeconds);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function bool InPlay()
{
    local PlayerReplicationInfo PRI;
    PRI=PC.PlayerReplicationInfo;
    return PRI!=None && !PRI.bOnlySpectator && !PRI.bIsSpectator && !PRI.bWaitingPlayer &&
        PC.Pawn!=None && PC.Pawn.Controller==PC && !PC.Pawn.bDeleteMe &&
        PC.Pawn.Health>0 && PC.ViewTarget==PC.Pawn && !PC.bBehindView &&
        !PC.Pawn.bHidden && PC.Pawn.Weapon!=None;
}

function bool HasMirrorPass()
{
    local InteractionMaster Master;
    local Interaction Pass;
    local int I;
    if (PC.Player==None) return false;
    Master=PC.Player.InteractionMaster;
    if (Master==None) return false;
    for (I=0; I<Master.GlobalInteractions.Length; ++I)
    {
        Pass=Master.GlobalInteractions[I];
        if (Pass!=None && Pass.IsA('MirrorPoses') && Pass.bVisible) return true;
    }
    return false;
}

function CountOpponents()
{
    local Pawn Other;
    local int Live, Moving;
    foreach DynamicActors(class'Pawn',Other)
        if (Other.Controller!=None && Other.Controller.IsA('Bot') && Other.Health>0 &&
            Other.PlayerReplicationInfo!=None && Other.PlayerReplicationInfo.bBot &&
            !Other.PlayerReplicationInfo.bIsSpectator && Other.Weapon!=None)
        {
            ++Live;
            if (VSize(Other.Velocity)>20.) ++Moving;
        }
    MaxBots=Max(MaxBots,Live);
    MovingBots=Max(MovingBots,Moving);
    if (!BotsLogged && MaxBots>=3 && MovingBots>0)
    {
        BotsLogged=true;
        Log("LABMATCH_TEST bots" @ MaxBots @ "moving" @ MovingBots);
    }
}

function bool LoadEffects()
{
    local int I;
    Kind[0]=class'ShockBeamEffect';
    Kind[1]=class'ShockBeamCoil';
    Kind[2]=class'ShockProjectile';
    Kind[3]=class'ShockExplosion';
    Kind[4]=class'ShockAltExplosion';
    Kind[5]=class'ShockComboCore';
    Kind[6]=class<Actor>(DynamicLoadObject("XEffects.RedeemerExplosion",class'Class'));
    // Also cover concurrent projectile classes with unrelated glow paths.
    Kind[7]=class'LinkProjectile';
    Kind[8]=class'RocketProj';
    Kind[9]=class'BioGlob';
    for (I=0; I<ArrayCount(Kind); ++I)
        if (Kind[I]==None) return false;
    return true;
}

function bool Burst()
{
    local int I, J, Count, Pulses;
    local vector Place;
    local Actor FX;
    local xEmitter Shaft;
    // Alternate immediate replacement after a rendered frame with natural
    // expiry. Never retain actor references across ticks in the test itself.
    if (Wave%2==1)
        foreach DynamicActors(class'Actor',FX,'LabMatchPulse')
            if (!FX.bDeleteMe) FX.Destroy();
    // 26 shock impacts alone exceed the former 24-entry light history.
    for (I=0; I<ArrayCount(Kind); ++I)
    {
        Count=1;
        if (I==3 || I==4) Count=13;
        for (J=0; J<Count; ++J)
        {
            Place=vect(800,-235,110);
            Place.X+=32*(J%4);
            Place.Y+=32*(J/4);
            Place.Z+=20*(I%3);
            if (I==6) Place=vect(-2048,1200,168);
            Place.Y+=Wave*64;
            if (I>=7) Place.X-=120+(I-7)*80;
            if (I==3 || I==4) FX=Spawn(Kind[I],Shooter,'LabMatchPulse',Place,rot(0,0,0));
            else FX=Spawn(Kind[I],Shooter,,Place,rot(0,0,0));
            if (FX==None || FX.bDeleteMe)
            {
                Log("LABMATCH_TEST missing" @ Kind[I] @ Place);
                return false;
            }
            if (I<=1)
            {
                Shaft=xEmitter(FX);
                if (Shaft==None) return false;
                Shaft.mSpawnVecA=Place+vect(290,0,30);
            }
            if (Projectile(FX)!=None)
            {
                FX.SetPhysics(PHYS_None);
                FX.Velocity=vect(0,0,0);
                FX.LifeSpan=0.48;
            }
            if (I>=3 && I<=6 && !FX.bHidden) ++Pulses;
            ++FXCount;
        }
    }
    PeakPulses=Max(PeakPulses,Pulses);
    ++Wave;
    Log("LABMATCH_TEST stress" @ Wave @ "pulses" @ Pulses @ "actors" @ FXCount);
    return true;
}

function Capture(string Label)
{
    Log("LABMATCH_TEST shot" @ Label @ PC.ViewTarget @ Shooter.Location @ Level.TimeSeconds);
    PC.ConsoleCommand("SHOT");
}

function Tick(float DT)
{
    local int Ammo;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<0.7) return;
    if (PC==None)
    {
        PC=Level.GetLocalPlayerController();
        if (PC==None) return;
        if (!(string(Level.Outer.Name) ~= "DM-VulkanLab") || !Level.Game.IsA('xDeathMatch'))
        { Finish("FAILED local deathmatch"); return; }
        Log("LABMATCH_TEST entry" @ Level.Game @ PC @ PC.GetStateName());
    }
    if (Level.TimeSeconds>65.)
    {
        Log("LABMATCH_TEST waiting" @ PC.GetStateName() @ PC.Pawn @ PC.ViewTarget @ MaxBots @ MovingBots);
        Finish("FAILED timeout");
        return;
    }
    CountOpponents();
    if (Level.TimeSeconds<Next) return;
    if (Step==0)
    {
        if (Level.Game.GameReplicationInfo==None || !Level.Game.GameReplicationInfo.bMatchHasBegun ||
            !InPlay() || !BotsLogged || !HasMirrorPass()) return;
        if (Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!="1 2 1 1 1 4") return;
        Shooter=PC.Pawn;
        Log("LABMATCH_TEST player" @ Shooter @ PC.GetStateName() @ Shooter.Weapon @ Shooter.Health @
            PC.ConsoleCommand("VULKANMENU STATUS 3"));
        Capture("Player");
        Step=1;
        Next=Level.TimeSeconds+0.65;
        return;
    }
    // Continue through normal bot combat and effect cleanup after the burst.
    // Death and respawn are valid once the input checks have completed.
    if (Step==5 && Level.TimeSeconds<34.) return;
    if (Step<5 && (!InPlay() || PC.Pawn!=Shooter)) { Finish("FAILED lost player"); return; }
    switch (Step)
    {
        case 1:
            // Use the normal inventory switch. Never assign Pawn.Weapon.
            if (Shooter.Weapon.IsA('ShockRifle')) Requested=class'LinkGun';
            else Requested=class'ShockRifle';
            if (Shooter.FindInventoryType(Requested)==None) Shooter.GiveWeapon(string(Requested));
            Gun=Weapon(Shooter.FindInventoryType(Requested));
            if (Gun==None) { Finish("FAILED inventory"); return; }
            PC.SwitchWeapon(Gun.InventoryGroup);
            Deadline=Level.TimeSeconds+4.;
            break;
        case 2:
            if (Level.TimeSeconds>Deadline) { Finish("FAILED weapon switch" @ Shooter.Weapon @ Gun); return; }
            if (Shooter.PendingWeapon!=None || Shooter.Weapon!=Gun || !Gun.GetFireMode(0).AllowFire()) return;
            AmmoBefore=Gun.AmmoAmount(0);
            if (AmmoBefore<=0) { Finish("FAILED empty weapon"); return; }
            PC.bFire=1;
            if (!Gun.StartFire(0)) { PC.bFire=0; return; }
            Log("LABMATCH_TEST switch" @ Gun @ AmmoBefore);
            break;
        case 3:
            Ammo=Gun.AmmoAmount(0);
            if (Ammo>=AmmoBefore)
            {
                if (Level.TimeSeconds>Deadline) Finish("FAILED no shot");
                return;
            }
            PC.bFire=0;
            Gun.StopFire(0);
            Log("LABMATCH_TEST fired" @ Gun @ AmmoBefore @ Ammo);
            Capture("Fired");
            if (!LoadEffects()) { Finish("FAILED stock effects"); return; }
            Next=Level.TimeSeconds+0.45;
            break;
        case 4:
            if (!Burst()) { Finish("FAILED burst"); return; }
            if (Wave%2==1) Next=Level.TimeSeconds+0.12;
            else Next=Level.TimeSeconds+1.15;
            if (Wave<4) return;
            break;
        default:
            if (PeakPulses<=24 || !HasMirrorPass()) { Finish("FAILED combat coverage" @ PeakPulses); return; }
            Finish("complete" @ Wave @ FXCount @ PeakPulses @ MaxBots);
            return;
    }
    ++Step;
}
