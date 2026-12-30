// Copied to HammRoute.Paydor for test_menu.ps1 -SceneCheck Foundry.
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
    Log("FOUNDRY_TEST" @ Result);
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
    PC.ConsoleCommand("open "$MapName$"?Game=XGame.xDeathMatch?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False");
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
    if (MapName ~= "CTF-Paydor-Alpha-2") { TravelTo("DM-Inferno"); return; }
    if (Level.TimeSeconds>45.) { Finish("FAILED timeout" @ MapName @ Shot); return; }
    if (Mount==None)
    {
        if (!SetReflections(true)) return;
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
        Log("FOUNDRY_TEST shot" @ MapName @ Label @ Mount.Location @ Mount.Rotation @ Profile);
        PC.ConsoleCommand("SHOT");
        Label="";
        ++Shot;
        Next=Level.TimeSeconds+0.6;
        return;
    }
    if (Level.TimeSeconds<Next) return;
    if (MapName ~= "DM-Inferno")
    {
        if (Shot==0) Look("Arena",vect(804,-2976,1656),vect(1500,-2976,1736),true);
        else if (Shot==1) Look("Sky",vect(6651,7684,-2268),vect(7350,7684,-2180),true);
        else TravelTo("DM-Compressed");
    }
    else if (MapName ~= "DM-Compressed")
    {
        if (Shot<2) Look("Green",vect(-2197,1498,-128),vect(-2182,1791,-260),Shot==0);
        else if (Shot<4) Look("Tank",vect(2053,1998,36),vect(2048,1792,-80),Shot==2);
        else if (Shot<6) Look("Duct",vect(403,1761,-189),vect(615,1650,-31),Shot==4);
        else TravelTo("DM-Corrugation");
    }
    else if (MapName ~= "DM-Corrugation")
    {
        if (Shot<2) Look("Sewer",vect(1120,3820,-604),vect(1120,2907,-720),Shot==0);
        else if (Shot<4) Look("Bend",vect(2524,4020,-615),vect(2498,2896,-760),Shot==2);
        else if (Shot<6) Look("Metal",vect(2548,888,-174),vect(2284,916,-20),Shot==4);
        else if (Shot<8) Look("Wall",vect(2544,4192,-174),vect(2920,3900,-185),Shot==6);
        else TravelTo("DM-DE-Ironic");
    }
    else if (MapName ~= "DM-DE-Ironic")
    {
        if (Shot<5) Look("Hall",vect(244,-252,-423)+vect(-7,80,0)*Shot,vect(222,470,-394),true);
        else if (Shot==5) Look("Return",vect(244,-252,-423),vect(222,470,-394),true);
        else Finish("complete");
    }
    else Finish("FAILED map" @ MapName);
}
