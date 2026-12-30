// Copied to HammRoute.Paydor by test_menu.ps1 -SceneCheck Fireflies.
class Paydor extends Mutator;

var PlayerController PC;
var Eye Mount;
var array<xWeaponBase> Stations;
var xWeaponBase SuperStation;
var Pickup Locker;
var Emitter LockerFX, Tracked;
var Actor Current;
var bool Started;
var int Visit;
var float Next, Aimed;

function Finish(string Result)
{
    Log("FIREFLIES_TEST" @ Result);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

// Check each base's *own* stock effect. Other actors also use HotSpot.
function bool HasSpiral(Emitter FX)
{
    local SpriteEmitter Sparks;
    local Color Gold;
    if (FX==None || FX.bDeleteMe || !FX.IsA('Spiral') || FX.Emitters.Length!=1) return false;
    Sparks=SpriteEmitter(FX.Emitters[0]);
    if (Sparks==None || Sparks.Disabled || Sparks.Texture==None ||
        Sparks.Texture.Name!='HotSpot' || !Sparks.UseColorScale ||
        Sparks.ColorScale.Length<2) return false;
    Gold=Sparks.ColorScale[1].Color;
    return Gold.R==255 && Gold.G==170 && Gold.B==0;
}

function bool MatchesPickup(xWeaponBase W)
{
    return W.myPickup!=None && HasSpiral(W.myEmitter) &&
           W.myEmitter.Class==W.SpiralEmitter && W.myEmitter.bHidden==W.myPickup.bHidden &&
           VSize(W.myEmitter.Location-W.Location-vect(0,0,40))<=4;
}

function bool Enumerate()
{
    local xWeaponBase W;
    local Pickup Item;
    local Emitter FX;
    local int Bad, Modern, Lockers, OwnedCount, NormalCount;
    Stations.Length=2;
    foreach AllActors(class'xWeaponBase',W)
    {
        if (W.IsA('NewWeaponBase'))
        {
            ++Modern;
            SuperStation=W;
            if (W.WeaponType==None || W.WeaponType.Name!='Redeemer' || !MatchesPickup(W)) ++Bad;
            else Log("FIREFLIES_TEST delayed" @ W.Name @ "hidden" @ W.myPickup.bHidden @ W.myEmitter.bHidden);
        }
        else
        {
            ++NormalCount;
            if (W.Name=='xWeaponBase1') Stations[0]=W;
            else if (W.Name=='xWeaponBase25') Stations[1]=W;
            else Stations[Stations.Length]=W;
            if (!MatchesPickup(W) || W.myPickup.bHidden) ++Bad;
        }
        Log("FIREFLIES_TEST base" @ W.Name @ W.WeaponType @ W.Location @
            "hidden" @ W.bHidden @ "pickup" @ W.myPickup @ "spiral" @ W.myEmitter);
    }
    // The map adds a spiral alongside the locker's stock effect.
    foreach AllActors(class'Pickup',Item)
        if (Item.IsA('WeaponLocker')) { ++Lockers; Locker=Item; }
    if (Locker!=None)
    {
        foreach DynamicActors(class'Emitter',FX)
            if (FX.Owner==Locker && FX.IsA('Spiral')) { ++OwnedCount; LockerFX=FX; }
        if (OwnedCount!=1 || !HasSpiral(LockerFX) || LockerFX.bHidden ||
            VSize(LockerFX.Location-Locker.Location-vect(0,0,50))>4) ++Bad;
        Log("FIREFLIES_TEST locker" @ Locker @ "spiral" @ LockerFX @ "owned" @ OwnedCount);
    }
    Log("FIREFLIES_TEST summary bases" @ NormalCount @ "modern" @ Modern @
        "lockers" @ Lockers @ "missing" @ Bad);
    return NormalCount==20 && Modern==1 && Lockers==1 && Bad==0 &&
           Stations[0]!=None && Stations[1]!=None;
}

function bool Aim(Actor Pad, Emitter FX)
{
    local vector A,B;
    local rotator Facing;
    local int I;
    if (FX==None) return false;
    B=FX.Location;
    // Approach the park pad from the open side, clear of the arch.
    A=B+vect(146,-130,61);
    if (Pad==Stations[1]) A=B+vect(102,94,58);
    for (I=0;I<8 && !FastTrace(A,B);++I)
    {
        Facing.Yaw=I*8192;
        A=B+100*vector(Facing)+vect(0,0,38);
    }
    if (!FastTrace(A,B)) A=B+vect(0,0,70);
    if (Mount==None) Mount=Spawn(class'Eye',,,A);
    if (Mount==None || !Mount.SetLocation(A)) return false;
    Mount.SetRotation(rotator(B-A));
    PC.SetViewTarget(Mount);
    Current=Pad;
    Tracked=FX;
    Aimed=Level.TimeSeconds;
    Next=Aimed+0.35;
    if (Visit<2 || Visit>Stations.Length) Next=Aimed+1.;
    return true;
}

function bool TakeWeapon()
{
    local WeaponPickup Gun;
    Gun=WeaponPickup(Stations[0].myPickup);
    if (Gun==None || Gun.bHidden || PC.Pawn==None) return false;
    // Exercise the real Touch path in this test copy even with WeaponStay.
    Gun.bWeaponStay=false;
    PC.Pawn.SetPhysics(PHYS_Flying);
    PC.Pawn.Velocity=vect(0,0,0);
    PC.Pawn.Acceleration=vect(0,0,0);
    if (!PC.Pawn.SetLocation(Gun.Location+vect(0,0,24))) return false;
    Log("FIREFLIES_TEST approach" @ Gun.GetStateName() @ Gun.Location @ PC.Pawn.Location @
        Gun.GetRespawnTime() @ Gun.RespawnEffectTime @ PC.Pawn.FindInventoryType(Stations[0].WeaponType));
    return true;
}

function bool NextCamera()
{
    local xWeaponBase W;
    local Pickup Item;
    if (Visit<Stations.Length)
    {
        W=Stations[Visit];
        return Aim(W,W.myEmitter);
    }
    switch (Visit-Stations.Length)
    {
        case 0:
            if (!TakeWeapon()) return false;
            return Aim(Stations[0],Stations[0].myEmitter);
        case 1:
            Item=Stations[0].myPickup;
            if (Item==None || VSize(Item.Location-PC.Pawn.Location)<120) return false;
            Log("FIREFLIES_TEST wait" @ Item.GetStateName() @ Item.GetRespawnTime() @ Item.bHidden);
            return Aim(Stations[0],Stations[0].myEmitter);
        case 2:
            return Aim(Locker,LockerFX);
        case 3:
            Item=SuperStation.myPickup;
            if (Item==None || VSize(Item.Location-PC.Pawn.Location)<200) return false;
            return Aim(SuperStation,SuperStation.myEmitter);
    }
    return false;
}

function Tick(float DT)
{
    local xWeaponBase W;
    local string Label;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6 || Level.TimeSeconds<Next) return;
    if (PC==None) PC=Level.GetLocalPlayerController();
    if (PC==None || Level.Game.GameReplicationInfo==None) return;
    if (!(string(Level.Outer.Name) ~= "CTF-Paydor-Alpha-2")) { Finish("FAILED map"); return; }
    if (!Started)
    {
        if (Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!="1 0 1 1 1 4")
        {
            if (Level.TimeSeconds>45.) Finish("FAILED profile");
            return;
        }
        if (!Level.Game.GameReplicationInfo.bMatchHasBegun) Level.Game.StartMatch();
        Started=true;
        // Let the local effect helper complete several 0.1 s updates.
        Next=Level.TimeSeconds+0.5;
        return;
    }
    if (PC.Pawn==None || !Level.Game.GameReplicationInfo.bMatchHasBegun)
    {
        if (Level.TimeSeconds>45.) Finish("FAILED no active match");
        return;
    }
    if (Stations.Length==0)
    {
        if (!Enumerate()) { Finish("FAILED bases"); return; }
        if (!PC.bTogglescreenshotmodeOn) PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        PC.SetFOV(90);
    }
    if (Visit>Stations.Length+3) { Finish("complete"); return; }
    if (Current==None)
    {
        PC.Pawn.bHidden=true;
        if (!NextCamera()) Finish("FAILED approach" @ Visit);
        return;
    }
    W=xWeaponBase(Current);
    if (Visit==Stations.Length)
    {
        if (!MatchesPickup(W) || !W.myPickup.bHidden ||
            PC.Pawn.FindInventoryType(W.WeaponType)==None)
        {
            Finish("FAILED weapon or spiral still visible" @ W.Name);
            return;
        }
        Log("FIREFLIES_TEST hidden" @ W.Name @ W.myPickup.GetStateName() @ Tracked.bHidden);
        // Leave the pickup cylinder before the weapon becomes available again.
        PC.Pawn.bCanPickupInventory=false;
        if (!PC.Pawn.SetLocation(Mount.Location)) { Finish("FAILED leave pad"); return; }
        Label="Collected";
    }
    else
    {
        if (!HasSpiral(Tracked)) { Finish("FAILED spiral" @ Current.Name); return; }
        if (Tracked.bHidden || Tracked.LastRenderTime<=Aimed || Tracked.Emitters[0].ActiveParticles<=0 ||
            (W!=None && (!MatchesPickup(W) || W.myEmitter!=Tracked || W.myPickup.bHidden)))
        {
            if (Level.TimeSeconds-Aimed>35.)
            {
                if (W!=None) Log("FIREFLIES_TEST state" @ W.myPickup.GetStateName() @ W.myPickup.bHidden @
                    W.myPickup.Location @ W.Location @ Tracked.Location @ PC.Pawn.Location);
                Finish("FAILED invisible" @ Current.Name @ Tracked.bHidden @ Aimed @ Tracked.LastRenderTime @ Tracked.Emitters[0].ActiveParticles);
            }
            Next=Level.TimeSeconds+0.2;
            return;
        }
        Log("FIREFLIES_TEST visible" @ Current.Name @ Tracked @ "particles" @ Tracked.Emitters[0].ActiveParticles);
        if (Visit==0) Label="Park";
        if (Visit==1) Label="Indoor";
        if (Visit==Stations.Length+1) Label="Respawn";
        if (Current==Locker) Label="Locker";
        if (Current==SuperStation)
        {
            if (PC.Pawn.FindInventoryType(W.WeaponType)!=None) { Finish("FAILED Redeemer collected"); return; }
            Label="Redeemer";
        }
    }
    if (Label!="")
    {
        Log("FIREFLIES_TEST shot" @ Label @ Current.Name @ Mount.Location);
        PC.ConsoleCommand("SHOT");
        Next=Level.TimeSeconds+0.65;
    }
    ++Visit;
    Current=None;
}
