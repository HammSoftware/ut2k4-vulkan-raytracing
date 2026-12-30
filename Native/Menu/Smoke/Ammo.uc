// Standalone DM-VulkanLab comparison. Only compiled in the isolated copy.
class Paydor extends Mutator;

const Profile="1 0 1 1 1 4";
var PlayerController PC;
var Eye Mount;
var Pickup Cell;
var vector Home;
var int Shot;
var float Next, Aimed;

function Finish(string Result)
{
    Log("AMMO_TEST" @ Result);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function name SampleType()
{
    switch (Shot)
    {
        case 1:
        case 14: return 'RocketAmmoPickup';
        case 2: return 'AssaultAmmoPickup';
        case 3: return 'BioAmmoPickup';
        case 4: return 'FlakAmmoPickup';
        case 5: return 'LinkAmmoPickup';
        case 6: return 'MinigunAmmoPickup';
        case 7: return 'ShockAmmoPickup';
        case 8: return 'SniperAmmoPickup';
        case 9: return 'ClassicSniperAmmoPickup';
        case 10: return 'ONSGrenadeAmmoPickup';
        case 11: return 'ONSMineAmmoPickup';
        case 12: return 'ONSAVRiLAmmoPickup';
    }
    return 'None';
}

function bool Prepare()
{
    local Pickup Item;
    local vector P;
    local name Kind;

    // Keep an empty floor reference at each angle. All twelve real map
    // pickups use the same camera, followed by a low side view of the box.
    P=vect(764,-166,62);
    if (Shot>=13) P=vect(885,-229,32);
    if (Mount==None) Mount=Spawn(class'Eye',,,P);
    if (Mount==None || !Mount.SetLocation(P)) return false;
    Mount.SetRotation(rotator(vect(800,-246,18)-P));
    PC.SetViewTarget(Mount);

    if (Cell!=None)
    {
        Cell.bHidden=true;
        if (!Cell.SetLocation(Home)) {Log("AMMO_TEST restore" @ Cell @ Home); return false;}
        Cell=None;
    }
    Kind=SampleType();
    if (Kind=='None') return true;
    foreach AllActors(class'Pickup',Item)
        if (Item.Class.Name==Kind) { Cell=Item; break; }
    if (Cell==None)
    {
        foreach AllActors(class'Pickup',Item) Log("AMMO_TEST found" @ Item);
        return false;
    }
    Home=Cell.Location;
    Cell.SetCollision(false,false,false);
    Cell.bCollideWorld=false;
    Cell.SetPhysics(PHYS_None);
    Cell.SetRotation(rot(0,0,0));
    // The original supply aisles are eight units above the grey floor.
    P=vect(800,-246,0);
    P.Z=Home.Z-8;
    if (!Cell.SetLocation(P) || VSize(Cell.Location-P)>0.1)
    { Log("AMMO_TEST move" @ Cell @ P @ Cell.Location); return false; }
    Cell.bHidden=false;
    return true;
}

function Tick(float DT)
{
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
    if (Level.TimeSeconds>45.) { Finish("FAILED timeout" @ Shot); return; }
    if (Mount==None)
    {
        if (PC.Pawn==None || Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!=Profile) return;
        PC.Pawn.DeactivateSpawnProtection();
        PC.Pawn.SetPhysics(PHYS_Flying);
        PC.Pawn.Velocity=vect(0,0,0);
        PC.Pawn.bHidden=true;
        PC.myHUD.bHideHUD=true;
        PC.myHUD.bCrosshairShow=false;
    }
    if (Shot==15) { Finish("complete"); return; }
    if (Aimed==0.)
    {
        if (!Prepare()) { Finish("FAILED placement" @ Shot @ SampleType()); return; }
        Aimed=Level.TimeSeconds;
        Next=Aimed+0.8;
        return;
    }
    if (PC.ViewTarget!=Mount || Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!=Profile ||
        (SampleType()!='None' && (Cell==None || Cell.bHidden || Cell.LastRenderTime<=Aimed)))
    { Finish("FAILED view" @ Shot @ SampleType()); return; }
    Log("AMMO_TEST shot" @ SampleType() @ Mount.Location @ Mount.Rotation);
    PC.ConsoleCommand("SHOT");
    ++Shot;
    Aimed=0.;
    Next=Level.TimeSeconds+0.55;
}
