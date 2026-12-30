// Copied to HammRoute.Paydor for test_menu.ps1 -SceneCheck Water.
class Paydor extends Mutator;

const ReflectionsOn="1 0 1 1 1 4";
const ReflectionsOff="1 0 1 1 0 4";

var PlayerController PC;
var Eye Mount;
var float Next;
var int Shot, Frames;
var string Label, Profile;

function Finish(string Result)
{
    Log("WATER_TEST" @ Result);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function bool SetReflections(bool Enabled)
{
    Profile=ReflectionsOn;
    if (!Enabled) Profile=ReflectionsOff;
    if (Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)==Profile) return true;
    return PC.ConsoleCommand("VULKANMENU APPLY 3" @ Profile)=="VKM3 OK"
        && Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)==Profile;
}

function TravelTo(string MapName)
{
    Disable('Tick');
    PC.ConsoleCommand("open "$MapName$"?Game=XGame.xCTFGame?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False");
}

function Look(string Title, vector P, vector Target, bool Reflections)
{
    if (!SetReflections(Reflections)) { Finish("FAILED settings" @ Title); return; }
    if (Mount==None) Mount=Spawn(class'Eye',,,P);
    if (Mount==None || !Mount.SetLocation(P)) { Finish("FAILED camera" @ Title); return; }
    Mount.SetRotation(rotator(Target-P));
    PC.SetViewTarget(Mount);
    Label=Title;
    Frames=0;
    Next=Level.TimeSeconds+0.7;
}

function Tick(float DT)
{
    local string MapName;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6) return;
    if (PC==None) PC=Level.GetLocalPlayerController();
    if (PC==None) return;
    MapName=string(Level.Outer.Name);
    if (MapName ~= "CTF-Paydor-Alpha-2") { TravelTo("CTF-Avaris"); return; }
    if (Level.TimeSeconds>45.) { Finish("FAILED timeout" @ MapName @ Shot); return; }
    if (Mount==None)
    {
        if (Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!=ReflectionsOn) return;
        if (!Level.Game.GameReplicationInfo.bMatchHasBegun) Level.Game.StartMatch();
        if (!PC.bTogglescreenshotmodeOn) PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        PC.SetFOV(90);
    }
    if (PC.Pawn!=None) PC.Pawn.bHidden=true;
    if (Label!="")
    {
        // Let the renderer rebuild history after a camera or profile change.
        ++Frames;
        if (Frames<20 || Level.TimeSeconds<Next) return;
        if (PC.ViewTarget!=Mount || Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!=Profile)
        {
            Finish("FAILED changed view or profile" @ MapName @ Label);
            return;
        }
        Log("WATER_TEST shot" @ MapName @ Label @ Mount.Location @ Mount.Rotation @ Profile);
        PC.ConsoleCommand("SHOT");
        Label="";
        ++Shot;
        Next=Level.TimeSeconds+0.6;
        return;
    }
    if (Level.TimeSeconds<Next) return;
    if (MapName ~= "CTF-Avaris")
    {
        // Red base pool, FluidSurfaceInfo2 at (9249,-4864,-944).
        if (Shot<2) Look("Pool",vect(9138,-4864,-708),vect(9450,-4864,-918),Shot==0);
        else if (Shot<4) Look("PoolSide",vect(9410,-4920,-783),vect(9192,-4778,-923),Shot==2);
        // Keep HealthCharger23 in the foreground and turn towards the banners.
        else if (Shot==4) Look("Hall",vect(9350,-5992,-551),vect(9750,-5110,-705),true);
        else if (Shot==5) Look("HallTurn",vect(9350,-5992,-551),vect(10150,-5500,-703),true);
        // Offset from the centreline so the obelisk between the two
        // sphinxes leaves a clear sightline to the red flag behind it.
        else if (Shot==6) Look("Flag",vect(10870,-4995,-612),vect(11808,-4864,-810),true);
        else TravelTo("CTF-Lostfaith");
    }
    else if (MapName ~= "CTF-Lostfaith")
    {
        // BioAmmoPickup0/1 above the red base, then the red crystal
        // StaticMeshActor175 on the edge of FluidSurfaceInfo1.
        if (Shot<2) Look("BioAmmo",vect(3010,-6490,1084),vect(2600,-6080,960),Shot==0);
        else if (Shot<4) Look("Crystal",vect(2240,-3920,285),vect(2584,-3682,258),Shot==2);
        // Look back at the rock face and both pickups from above the base.
        else if (Shot==4) Look("BioFromBase",vect(2350,-5964,1034),vect(2750,-6225,926),true);
        else TravelTo("CTF-AbsoluteZero");
    }
    else if (MapName ~= "CTF-AbsoluteZero")
    {
        // Same eye on the eastern bridge, overlapping views of its sunlit deck.
        if (Shot==0) Look("Bridge",vect(1278,830,1104),vect(1070,220,975),true);
        else if (Shot==1) Look("BridgeTurn",vect(1278,830,1104),vect(1398,230,975),true);
        else if (Shot<4) Look("Ice",vect(230,260,-960),vect(-300,-320,-1280),Shot==2);
        // The flag room is lit by narrow static spots above the floor.
        // Each pair shares one eye. A turn takes the fixture off screen.
        else if (Shot==4) Look("Base",vect(1024,-5056,1630),vect(300,-5250,1490),true);
        else if (Shot==5) Look("BaseTurn",vect(1024,-5056,1630),vect(450,-5690,1490),true);
        else if (Shot==6) Look("Upper",vect(2240,-5184,2140),vect(1900,-5780,2000),true);
        else if (Shot==7) Look("UpperTurn",vect(2240,-5184,2140),vect(2250,-5780,2000),true);
        else TravelTo("CTF-1on1-Joust");
    }
    else if (MapName ~= "CTF-1on1-Joust")
    {
        // Shallow tiled basin between the sphinxes in front of the red flag.
        if (Shot<2) Look("Sphinx",vect(201,10976,-3172),vect(-120,10976,-3238),Shot==0);
        else if (Shot<4) Look("SphinxSide",vect(307,10796,-3140),vect(0,11012,-3228),Shot==2);
        else Finish("complete");
    }
    else Finish("FAILED map" @ MapName);
}
