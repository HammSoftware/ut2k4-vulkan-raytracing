// Standalone DM-VulkanLab check, compiled as HammRoute.Paydor in the test copy.
class Paydor extends Mutator;

var PlayerController PC;
var Eye Mount;
var Weapon Rifle;
var ShockProjectile Ball;
var Pickup Cell;
var xEmitter Beam;
var bool Fired;
var int Step;
var float Next, PanTime;

function Finish(string Reason)
{
    Log("COMBAT_TEST" @ Reason);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

// At pitch zero the stock fan arms lie along X and Z. Stop the trace
// short of the steel housing behind the fan, even for a full pawn.
function bool Passage(Mover Fan, vector Start, bool Blocked)
{
    local Actor LineHit, BodyHit;
    local LinkProjectile Bolt;
    local vector Extent, End, H, N;
    local bool Stopped;
    End=Start-vect(0,180,0);
    Extent.X=PC.Pawn.CollisionRadius;
    Extent.Y=Extent.X;
    Extent.Z=PC.Pawn.CollisionHeight;
    LineHit=PC.Trace(H,N,End,Start,true);
    BodyHit=PC.Trace(H,N,End,Start,true,Extent);
    Bolt=Spawn(class'LinkProjectile',PC.Pawn,,Start,rot(0,-16384,0));
    if (Bolt==None) return false;
    Bolt.Move(End-Start);
    Stopped=Bolt==None || Bolt.bDeleteMe || VSize(Bolt.Location-End)>1.;
    if (Bolt!=None && !Bolt.bDeleteMe) Bolt.Destroy();
    Log("COMBAT_TEST rotor" @ Start @ Blocked @ LineHit @ BodyHit @ Extent @ Stopped);
    if (Blocked) return LineHit==Fan && BodyHit==Fan && Stopped;
    return LineHit==None && BodyHit==None && !Stopped;
}

function bool Rotor()
{
    local Mover Fan;
    foreach AllActors(class'Mover',Fan,'HammRotor')
    {
        Fan.SetPhysics(PHYS_None);
        Fan.SetRotation(rot(0,0,0));
        if (!Passage(Fan,vect(132,-1650,289),true) ||
            !Passage(Fan,vect(132,-1650,421),false)) return false;
        Fan.SetPhysics(PHYS_Rotating);
        return true;
    }
    return false;
}

function bool Sniper()
{
    local class<Weapon> Type;
    local Pawn P;
    Type=class<Weapon>(DynamicLoadObject("UTClassic.ClassicSniperRifle",class'Class'));
    P=PC.Pawn;
    if (Type==None || !P.SetLocation(vect(-2048,-1190,106))) return false;
    P.GiveWeapon(string(Type));
    Rifle=Weapon(P.FindInventoryType(Type));
    if (Rifle==None) return false;
    P.bHidden=false;
    // Centre the junction of yellow, green and the grey strip in the sight.
    P.SetRotation(rot(2504,-16384,0));
    PC.SetRotation(rot(2504,-16384,0));
    PC.SetViewTarget(P);
    P.PendingWeapon=None;
    if (P.Weapon!=None && P.Weapon!=Rifle) P.Weapon.DetachFromPawn(P);
    P.Weapon=Rifle;
    Rifle.Instigator=P;
    if (Rifle.ThirdPersonActor==None) Rifle.AttachToPawn(P);
    Rifle.BringUp();
    return true;
}

function Look(vector P, vector Target)
{
    if (Mount==None) Mount=Spawn(class'Eye',,,P);
    if (Mount==None || !Mount.SetLocation(P)) { Finish("FAILED camera"); return; }
    Mount.SetRotation(rotator(Target-P));
    PC.SetViewTarget(Mount);
}

function Capture(string Label)
{
    if ((PC.ViewTarget!=Mount && PC.ViewTarget!=PC.Pawn) ||
        Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!="1 0 1 1 1 4")
    { Finish("FAILED view or lighting" @ Label @ PC.ViewTarget @ PC.ConsoleCommand("VULKANMENU STATUS 3")); return; }
    Log("COMBAT_TEST shot" @ Label @ PC.ViewTarget @ PC.ViewTarget.Location @ Level.TimeSeconds);
    PC.ConsoleCommand("SHOT");
    Next=Level.TimeSeconds+0.45;
}

function Tick(float DT)
{
    local Pickup Item;
    local Actor FX;
    local class<Actor> Blast;
    local float T;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6 || Level.TimeSeconds<Next) return;
    if (PC==None)
    {
        PC=Level.GetLocalPlayerController();
        if (PC==None) return;
        if (string(Level.Outer.Name) ~= "CTF-Paydor-Alpha-2")
        {
            Disable('Tick');
            PC.ConsoleCommand("open DM-VulkanLab?Game=XGame.xDeathMatch?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False");
            return;
        }
        if (!(string(Level.Outer.Name) ~= "DM-VulkanLab")) { Finish("FAILED map"); return; }
        if (!Level.Game.GameReplicationInfo.bMatchHasBegun) Level.Game.StartMatch();
        PC.SetFOV(90);
    }
    if (Level.TimeSeconds>40.) { Finish("FAILED timeout" @ Step); return; }
    if (PC.Pawn==None || (Step==0 && Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!="1 0 1 1 1 4")) return;
    Next=Level.TimeSeconds+0.8;
    switch(Step)
    {
        case 0:
            PC.Pawn.DeactivateSpawnProtection();
            PC.Pawn.SetPhysics(PHYS_Flying);
            PC.Pawn.Velocity=vect(0,0,0);
            PC.myHUD.bHideHUD=true;
            PC.myHUD.bCrosshairShow=false;
            if (!Rotor()) { Finish("FAILED rotor"); return; }
            PC.Pawn.bHidden=true;
            Look(vect(105,-790,115),vect(0,-1410,15));
            break;
        case 1: Capture("PoolA"); Next=Level.TimeSeconds+0.64; break;
        case 2: Capture("PoolB"); break;
        case 3:
            if (PanTime==0) PanTime=Level.TimeSeconds;
            T=(Level.TimeSeconds-PanTime)/1.5;
            if (T<1.)
            {
                Look(vect(105,-790,115)+T*vect(-365,-270,-30),vect(0,-1410,15)+T*vect(65,-160,45));
                Next=0.;
                return;
            }
            Look(vect(-260,-1060,85),vect(65,-1570,60));
            break;
        case 4: Capture("Pan"); break;
        case 5:
            if (!Sniper()) { Finish("FAILED sniper"); return; }
            Next=Level.TimeSeconds+1.25;
            break;
        case 6:
            if (PC.ViewTarget!=PC.Pawn || PC.Pawn.Weapon!=Rifle || PC.bBehindView)
            { Finish("FAILED first person"); return; }
            Log("COMBAT_TEST weapon" @ Rifle @ PC.FOVAngle);
            Capture("Sniper");
            break;
        case 7:
            // Same rifle and camera position, now facing the violet light
            // on the dark column to the right of the colour chart.
            PC.Pawn.SetRotation(rot(2400,-11564,0));
            PC.SetRotation(rot(2400,-11564,0));
            break;
        case 8:
            if (PC.ViewTarget!=PC.Pawn || PC.Pawn.Weapon!=Rifle || PC.bBehindView)
            { Finish("FAILED second sight"); return; }
            Capture("SniperTurn");
            break;
        case 9:
            PC.Pawn.bHidden=true;
            foreach AllActors(class'Pickup',Item)
                if (Item.IsA('ShockAmmoPickup')) { Cell=Item; break; }
            if (Cell==None) { Finish("FAILED ammo"); return; }
            Cell.SetPhysics(PHYS_None);
            Cell.bHidden=true;
            if (!Cell.SetLocation(vect(800,-246,40))) { Finish("FAILED ammo location"); return; }
            Look(vect(680,-56,99),vect(800,-259,53));
            break;
        case 10: Capture("AmmoOff"); break;
        case 11: Cell.bHidden=false; break;
        case 12:
            if (Cell.bHidden) { Finish("FAILED hidden ammo"); return; }
            Capture("AmmoOn");
            break;
        case 13:
            Cell.bHidden=true;
            if (!Fired)
            {
                Fired=true;
                Beam=Spawn(class'ShockBeamEffect',PC.Pawn,,vect(695,-150,82));
                if (Beam==None) { Finish("FAILED beam"); return; }
                Beam.mSpawnVecA=vect(820,-260,60);
                Next=Level.TimeSeconds+0.05;
                return;
            }
            if (Beam!=None)
            {
                Capture("Beam");
                Beam.Destroy();
                Beam=None;
                Next=Level.TimeSeconds+0.6;
                return;
            }
            Ball=Spawn(class'ShockProjectile',PC.Pawn,,vect(800,-235,72));
            if (Ball==None) { Finish("FAILED ShockProjectile"); return; }
            Ball.SetPhysics(PHYS_None);
            Next=Level.TimeSeconds+0.26;
            break;
        case 14:
            if (Ball==None || Ball.ShockBallEffect==None) { Finish("FAILED ball"); return; }
            Capture("Shock");
            break;
        case 15:
            Ball.SuperExplosion();
            Next=Level.TimeSeconds+0.19;
            break;
        case 16:
            foreach DynamicActors(class'Actor',FX)
                if (FX.IsA('ShockCombo')) { Capture("Combo"); ++Step; return; }
            Finish("FAILED combo");
            return;
        case 17: Look(vect(-2048,504,157),vect(-2048,1200,168)); break;
        case 18: Capture("RedeemerOff"); break;
        case 19:
            Blast=class<Actor>(DynamicLoadObject("XEffects.RedeemerExplosion",class'Class'));
            if (Blast!=None) FX=Spawn(Blast,,,vect(-2048,1200,168));
            if (FX==None) { Finish("FAILED explosion"); return; }
            Next=Level.TimeSeconds+0.26;
            break;
        case 20: Capture("Redeemer"); break;
        default: Finish("complete"); return;
    }
    ++Step;
}
