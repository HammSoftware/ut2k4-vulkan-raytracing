// Simulate the saved Quality profile. The first shot precedes any menu
// request. Travel stays in the same standalone, isolated process.
class Paydor extends Mutator;

var PlayerController PC;
var Eye Viewpoint;
var int Step;
var float Delay;
var bool bShield;

function Finish(string Reason)
{
    Log("START_TEST" @ Reason);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function Tick(float DT)
{
    local string Status;
    local Pickup Item;
    local vector A;
    if (Level.NetMode != NM_Standalone) return;
    if (Level.TimeSeconds < 0.6 || Level.TimeDilation <= 0.) return;
    PC=Level.GetLocalPlayerController();
    if (PC == None) return;
    Delay-=DT/Level.TimeDilation;
    if (Delay>0.) return;
    Delay=0.25;
    if (string(Level.Outer.Name) ~= "CTF-Paydor-Alpha-2")
    {
        switch (Step)
        {
            case 0:
                Level.Game.StartMatch();
                Viewpoint=Spawn(class'Eye',,,vect(-2040,955,133),rot(-3900,0,0));
                if (Viewpoint == None) { Finish("FAILED camera"); return; }
                PC.SetViewTarget(Viewpoint);
                break;
            case 1:
                PC.ConsoleCommand("SHOT");
                break;
            case 2:
                Status=PC.ConsoleCommand("VULKANMENU STATUS 3");
                if (InStr(Status," 1 0 1 1 1 4")==-1)
                {
                    if (Level.TimeSeconds>28.) Finish("FAILED profile" @ Status);
                    return;
                }
                Log("START_TEST restored" @ Status @ Level.TimeSeconds);
                Delay=0.75;
                break;
            case 3: PC.ConsoleCommand("SHOT"); break;
            default:
                if (!bShield) { Finish("complete"); return; }
                Disable('Tick');
                PC.ConsoleCommand("open CTF-Magma?Game=XGame.xCTFGame?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False");
                return;
        }
    }
    else if (bShield && (string(Level.Outer.Name) ~= "CTF-Magma"))
    {
        switch (Step)
        {
            case 0:
                Level.Game.StartMatch();
                PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
                Delay=0.65;
                break;
            case 1:
                foreach DynamicActors(class'Pickup',Item)
                {
                    if (InStr(Caps(string(Item.Class.Name)),"SUPERSHIELD")<0) continue;
                    Log("START_TEST shield" @ Item @ Item.Location);
                    // This pickup normally waits up to 30 seconds to spawn.
                    Item.GotoState('Pickup');
                    if (Item.bHidden) { Finish("FAILED hidden shield"); return; }
                    A=Item.Location;
                    Item.SetPhysics(PHYS_None);
                    Item.RotationRate=rot(0,0,0);
                    Item.SetRotation(rot(0,0,0));
                    Viewpoint=Spawn(class'Eye',,,A-vect(0,108,0),rot(0,16384,0));
                    break;
                }
                if (Viewpoint == None) { Finish("FAILED shield"); return; }
                PC.SetViewTarget(Viewpoint);
                PC.SetFOV(90);
                Delay=0.75;
                break;
            case 2: PC.ConsoleCommand("SHOT"); break;
            case 3:
                A=Viewpoint.Location;
                Viewpoint.SetLocation(A+vect(48,12,16));
                Viewpoint.SetRotation(rotator(A+vect(0,108,0)-Viewpoint.Location));
                Delay=0.6;
                break;
            case 4: PC.ConsoleCommand("SHOT"); break;
            default: Finish("complete"); return;
        }
    }
    ++Step;
}

defaultproperties
{
    bShield=False
}
