// Copied to HammRoute.Paydor for test_menu.ps1 -SceneCheck Sweep.
class Paydor extends Mutator;

const ReflectionsOn="1 0 1 1 1 4";
const ReflectionsOff="1 0 1 1 0 4";

var PlayerController PC;
var Eye Mount;
var float Next;
var int Shot, Frames, Spin, LastMS;
var int Times[240];
var string Label, Profile;

function Finish(string Result)
{
    Log("SWEEP_TEST" @ Result);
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
    local string MapName, Samples;
    local int Now,I;
    local rotator View;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6) return;
    if (PC==None) PC=Level.GetLocalPlayerController();
    if (PC==None) return;
    MapName=string(Level.Outer.Name);
    if (MapName ~= "CTF-Paydor-Alpha-2") { TravelTo("DM-Compressed"); return; }
    if (Level.TimeSeconds>45.) { Finish("FAILED timeout" @ MapName @ Shot); return; }
    if (Mount==None)
    {
        if (!SetReflections(true)) return;
        if (!Level.Game.GameReplicationInfo.bMatchHasBegun) Level.Game.StartMatch();
        if (!PC.bTogglescreenshotmodeOn) PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        PC.SetFOV(90);
        Mount=Spawn(class'Eye',,,PC.ViewTarget.Location);
        if (Mount==None) { Finish("FAILED initial view"); return; }
        if (MapName ~= "DM-Compressed") Mount.SetLocation(vect(-2120,493,152));
        else if (MapName ~= "DM-Corrugation") Mount.SetLocation(vect(1120,3820,-604));
        else if (MapName ~= "CTF-December") Mount.SetLocation(vect(-643,5192,-266));
        else if (MapName ~= "CTF-Face3") Mount.SetLocation(vect(-3420,577,124));
        else if (MapName ~= "CTF-Lostfaith") Mount.SetLocation(vect(1488,868,714));
        else if (MapName ~= "CTF-Orbital2") Mount.SetLocation(vect(-1241,-1131,-658));
        else if (MapName ~= "CTF-Smote") Mount.SetLocation(vect(886,-1022,1334));
        PC.SetViewTarget(Mount);
        Next=Level.TimeSeconds+0.5;
        return;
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
        Log("SWEEP_TEST shot" @ MapName @ Label @ Mount.Location @ Mount.Rotation @ Profile);
        PC.ConsoleCommand("SHOT");
        Label="";
        ++Shot;
        Next=Level.TimeSeconds+0.6;
        return;
    }
    if (Level.TimeSeconds<Next) return;
    // Each turn includes the first appearance of materials outside the
    // initial view. No screenshots or status requests during measurement.
    if (Shot==0 && Spin<=240)
    {
        Now=Level.Second*1000+Level.Millisecond;
        if (Spin>0) Times[Spin-1]=(60000+Now-LastMS)%60000;
        LastMS=Now;
        if (Spin==240)
        {
            for (I=0;I<240;++I) Samples=Samples @ Times[I];
            Log("SWEEP_TEST turn" @ MapName @ Samples);
            ++Spin;
        }
        else
        {
            View.Yaw=Spin*65536/120;
            View.Pitch=-1600;
            Mount.SetRotation(View);
            ++Spin;
            return;
        }
    }
    if (MapName ~= "DM-Compressed")
    {
        if (Shot==0) Look("Far",vect(-2120,493,152),vect(-2182,1791,-260),true);
        else if (Shot==1) Look("Mid",vect(-2148,1122,-35),vect(-2182,1791,-260),true);
        else if (Shot==2) Look("Near",vect(-2197,1498,-128),vect(-2182,1791,-260),true);
        else if (Shot<5) Look("Duct",vect(403,1761,-189),vect(615,1650,-31),Shot==3);
        else TravelTo("DM-Corrugation");
    }
    else if (MapName ~= "DM-Corrugation")
    {
        if (Shot==0) Look("Sewer",vect(1120,3820,-604),vect(1120,2907,-720),true);
        else if (Shot==1) Look("Bend",vect(2524,4020,-615),vect(2498,2896,-760),true);
        else if (Shot==2) Look("Turn",vect(2524,3792,-620),vect(2800,5072,-741),true);
        else if (Shot<5) Look("Metal",vect(2548,888,-174),vect(2284,916,-20),Shot==3);
        else TravelTo("CTF-December");
    }
    else if (MapName ~= "CTF-December")
    {
        if (Shot==0) Look("Lights",vect(-643,5192,-266),vect(-1043,5165,-225),true);
        else if (Shot==1) Look("Cones",vect(-1828,5552,-350),vect(-2080,6136,-195),true);
        else TravelTo("CTF-Face3");
    }
    else if (MapName ~= "CTF-Face3")
    {
        if (Shot==0) Look("Oasis",vect(-3420,577,124),vect(-3440,-52,-2),true);
        else if (Shot==1) Look("Above",vect(-4006,125,179),vect(-3190,42,-5),true);
        else TravelTo("CTF-Lostfaith");
    }
    else if (MapName ~= "CTF-Lostfaith")
    {
        if (Shot==0) Look("Road",vect(1488,868,714),vect(1488,446,600),true);
        else if (Shot==1) Look("Other",vect(1488,100,710),vect(1488,446,600),true);
        else TravelTo("CTF-Orbital2");
    }
    else if (MapName ~= "CTF-Orbital2")
    {
        if (Shot==0) Look("Wall",vect(-1241,-1131,-658),vect(-1660,-520,-677),true);
        else if (Shot==1) Look("Lift",vect(-1480,-1000,-635),vect(-1700,-420,-680),true);
        else TravelTo("CTF-Smote");
    }
    else if (MapName ~= "CTF-Smote")
    {
        if (Shot==0) Look("Bridge",vect(886,-1022,1334),vect(838,-1900,1140),true);
        else if (Shot==1) Look("Tower",vect(587,-2502,1110),vect(920,-1800,1270),true);
        else Finish("complete");
    }
    else Finish("FAILED map" @ MapName);
}
