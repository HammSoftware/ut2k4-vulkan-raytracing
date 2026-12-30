// Local comparison cameras, built only in the isolated test copy.
class Paydor extends Mutator;

var PlayerController PC;
var Eye Mount;
var string Label, Profile;
var float Next;
var int Shot;

function Finish(string Result)
{
    Log("SHOWCASE_TEST" @ Result);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function TravelTo(string MapName)
{
    local string Game;
    Game="XGame.xDeathMatch";
    if (Left(MapName,3) ~= "CTF") Game="XGame.xCTFGame";
    Disable('Tick');
    PC.ConsoleCommand("open "$MapName$"?Game="$Game$"?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False");
}

function Look(string Title, vector P, vector Target, optional bool UseStock)
{
    Profile="1 0 1 1 1 4";
    if (UseStock) Profile="1 0 1 1 0 4";
    if (Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!=Profile &&
        PC.ConsoleCommand("VULKANMENU APPLY 3" @ Profile)!="VKM3 OK")
    {
        Finish("FAILED settings" @ Title);
        return;
    }
    if (Mount==None) Mount=Spawn(class'Eye',,,P);
    if (Mount==None || !Mount.SetLocation(P)) { Finish("FAILED camera" @ Title); return; }
    Mount.SetRotation(rotator(Target-P));
    PC.SetViewTarget(Mount);
    Label=Title;
    Next=Level.TimeSeconds+0.9;
}

function Tick(float DT)
{
    local string MapName;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6 || Level.TimeSeconds<Next) return;
    if (PC==None) PC=Level.GetLocalPlayerController();
    if (PC==None) return;
    MapName=string(Level.Outer.Name);
    if (MapName ~= "CTF-Paydor-Alpha-2") { TravelTo("CTF-Face3"); return; }
    if (Level.TimeSeconds>45.) { Finish("FAILED timeout" @ MapName @ Shot); return; }
    if (Mount==None)
    {
        if (Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!="1 0 1 1 1 4") return;
        if (!Level.Game.GameReplicationInfo.bMatchHasBegun) Level.Game.StartMatch();
        if (!PC.bTogglescreenshotmodeOn) PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        PC.SetFOV(90);
    }
    if (Label!="")
    {
        if (PC.ViewTarget!=Mount || Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!=Profile)
        {
            Finish("FAILED changed view or profile" @ MapName @ Label);
            return;
        }
        Log("SHOWCASE_TEST shot" @ MapName @ Label @ Mount.Location @ Mount.Rotation @ Profile);
        PC.ConsoleCommand("SHOT");
        Label="";
        ++Shot;
        Next=Level.TimeSeconds+0.5;
        return;
    }
    if (MapName ~= "CTF-Face3")
    {
        switch (Shot)
        {
            case 0: Look("Sand",vect(1300,-300,390),vect(13200,0,290)); break;
            case 1: Look("SandReverse",vect(11800,200,470),vect(0,0,100)); break;
            default: TravelTo("DM-1on1-Albatross");
        }
    }
    else if (MapName ~= "DM-1on1-Albatross")
    {
        switch (Shot)
        {
            case 0: Look("Stream",vect(-2576,-1216,-1820),vect(-2493,-2090,-1928)); break;
            case 1: Look("Reverse",vect(-2493,-2182,-1810),vect(-2576,-1200,-1928)); break;
            case 2: Look("NoRT",vect(-2493,-2182,-1810),vect(-2576,-1200,-1928),true); break;
            case 3: Look("Low",vect(-2576,-1216,-1870),vect(-2493,-2090,-1928)); break;
            default: TravelTo("CTF-Grendelkeep");
        }
    }
    else if (MapName ~= "CTF-Grendelkeep")
    {
        switch (Shot)
        {
            case 0: Look("Shock",vect(-1372,76,-417),vect(-65,125,-552)); break;
            case 1: Look("Minigun",vect(-372,1020,-36),vect(-55,1170,-155)); break;
            case 2: Look("Lamps",vect(2360,1000,-301),vect(2571,1125,-91)); break;
            default: TravelTo("DM-1on1-Crash");
        }
    }
    else if (MapName ~= "DM-1on1-Crash")
    {
        if (Shot==0) Look("Jump",vect(-912,224,-209),vect(-897,-3,-262));
        else TravelTo("DM-Asbestos");
    }
    else if (MapName ~= "DM-Asbestos")
    {
        switch (Shot)
        {
            case 0: Look("CRT",vect(-670,1360,-250),vect(-980,1360,-150)); break;
            case 1: Look("CRTNative",vect(-670,1360,-250),vect(-980,1360,-150),true); break;
            case 2: Look("Arcs",vect(982,300,1024),vect(982,1060,1140)); break;
            case 3: Look("Housing",vect(1024,630,875),vect(1410,1050,1160)); break;
            default: Finish("complete");
        }
    }
    else Finish("FAILED unexpected map" @ MapName);
}
