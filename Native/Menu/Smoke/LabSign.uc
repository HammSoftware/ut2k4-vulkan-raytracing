// Copied to HammRoute.Paydor for test_menu.ps1 -SceneCheck LabSign.
class Paydor extends Mutator;

const Profile="1 0 1 1 1 4";

var PlayerController PC;
var Eye Mount;
var xPawn Guest;
var Pickup TestWeapon, TestDamage, TestHealth;
var int Shot, Frames;
var float Next;

function Finish(string Result)
{
    Log("LABSIGN_TEST" @ Result);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function bool Aim()
{
    local vector A,B;
    switch (Shot)
    {
        case 0: A=vect(-2300,0,124); B=vect(-3040,0,226); break;
        case 1: A=vect(2470,0,186); B=vect(3040,0,218); break;
        case 2: A=vect(0,674,212); B=vect(0,1760,375); break;
        case 3: A=vect(-417,1090,330); B=vect(46,1740,530); break;
        case 4: A=vect(2048,-1740,145); B=vect(2048,-630,40); break;
        case 5: A=vect(2048,1080,132); B=vect(1344,674,64); break;
        case 6: A=vect(2450,820,128); B=vect(2752,770,67); break;
        case 7: A=vect(-2420,530,114); B=vect(-2752,620,43); break;
        case 8: A=vect(-1620,682,114); B=vect(-1344,670,52); break;
        case 9:
            // Both bodies are behind the camera. Neither can reach the
            // panel through an ordinary camera-visible geometry pass.
            if (PC.Pawn==None || !PC.Pawn.SetLocation(vect(-53,1460,87))) return false;
            PC.Pawn.bHidden=false;
            PC.Pawn.SetRotation(rot(0,16384,0));
            Guest=Spawn(class'xPawn',,,vect(66,1460,87),rot(0,16384,0));
            if (Guest==None) return false;
            Guest.bHidden=false;
            Guest.SetPhysics(PHYS_Falling);
            Log("LABSIGN_TEST pair" @ PC.Pawn @ Guest);
            A=vect(0,1540,91); B=vect(0,1780,82); break;
        case 10:
        case 12:
        case 13:
            // Reflect the real Link pickup across Y=1780. Aim from the
            // opposite side so the ray misses both decorative columns.
            if (TestWeapon==None) return false;
            TestWeapon.bHidden=(Shot==12);
            TestWeapon.SetPhysics(PHYS_None);
            if (Shot==13) TestWeapon.SetRotation(rot(0,24576,0));
            else TestWeapon.SetRotation(rot(0,8192,0));
            Log("LABSIGN_TEST link" @ Shot @ TestWeapon.bHidden);
            A=vect(401,1590,286); B=vect(-704,3000,54); break;
        case 11:
            A=vect(-401,1590,286); B=vect(704,2880,54); break;
        case 14:
            A=vect(-180,1570,132); B=vect(0,1780,110); break;
        case 15:
            // These spawn beyond solid room dividers. Relocate them
            // in this standalone test to exercise cache invalidation.
            if (TestHealth==None || TestDamage==None ||
                !TestHealth.SetLocation(vect(-100,680,74)) ||
                !TestDamage.SetLocation(vect(100,680,74))) return false;
            TestHealth.SetPhysics(PHYS_None);
            TestHealth.SetRotation(rot(0,0,0));
            A=vect(0,1590,282); B=vect(0,2880,70); break;
        case 16:
            A=vect(-40,1590,286); B=vect(100,2880,74); break;
        case 17:
            A=vect(-434,1590,372); B=vect(704,4364,58); break;
        default: return false;
    }
    if (Mount==None) Mount=Spawn(class'Eye',,,A);
    if (Mount==None || !Mount.SetLocation(A)) return false;
    Mount.SetRotation(rotator(B-A));
    PC.SetViewTarget(Mount);
    if (Shot==15) PC.SetFOV(21);
    else if (Shot>=16) PC.SetFOV(11);
    else if (Shot>=10 && Shot<14) PC.SetFOV(17);
    else PC.SetFOV(90);
    return true;
}

function Tick(float DT)
{
    local string MapName;
    local Pickup Item;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6) return;
    if (PC==None) PC=Level.GetLocalPlayerController();
    if (PC==None) return;
    MapName=string(Level.Outer.Name);
    if (MapName ~= "CTF-Paydor-Alpha-2")
    {
        Disable('Tick');
        PC.ConsoleCommand("open DM-VulkanLab?Game=XGame.xDeathMatch?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False");
        return;
    }
    if (!(MapName ~= "DM-VulkanLab")) { Finish("FAILED map" @ MapName); return; }
    if (Level.TimeSeconds>45.) { Finish("FAILED timeout" @ Shot); return; }
    if (Mount==None)
    {
        if (Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!=Profile) return;
        if (!Level.Game.GameReplicationInfo.bMatchHasBegun) Level.Game.StartMatch();
        if (!PC.bTogglescreenshotmodeOn) PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        PC.SetFOV(90);
    }
    if (PC.Pawn!=None && Shot!=9) PC.Pawn.bHidden=true;
    if (Guest!=None && Shot>9) Guest.bHidden=true;
    if (Frames==0)
    {
        // Keep the last camera still until SHOT has completed.
        if (Level.TimeSeconds<Next) return;
        if (Shot==4)
        {
            foreach AllActors(class'Pickup',Item)
                if (!Item.bDeleteMe)
                {
                    if (Item.IsA('LinkGunPickup')) TestWeapon=Item;
                    if (Item.IsA('UDamagePack')) TestDamage=Item;
                    if (Item.Class==class'HealthPack') TestHealth=Item;
                    Log("LABSIGN_TEST supply" @ Item.Class @ Item.Location @ Item.GetStateName() @ Item.bHidden);
                }
        }
        if (Shot==18) { Finish("complete"); return; }
        if (!Aim()) { Finish("FAILED camera" @ Shot); return; }
        Next=Level.TimeSeconds+0.8;
    }
    ++Frames;
    if (Frames<24 || Level.TimeSeconds<Next) return;
    if (PC.ViewTarget!=Mount || !PC.bTogglescreenshotmodeOn ||
        Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!=Profile)
    {
        Finish("FAILED view or profile" @ Shot);
        return;
    }
    Log("LABSIGN_TEST shot" @ MapName @ Shot @ Mount.Location @ Mount.Rotation @ Profile);
    PC.ConsoleCommand("SHOT");
    ++Shot;
    Frames=0;
    Next=Level.TimeSeconds+0.6;
}
