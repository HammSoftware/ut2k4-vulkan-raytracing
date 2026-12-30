// Compiled as HammRoute.Paydor only for the isolated Pads scene check.
class Paydor extends Mutator;

var Eye Camera;
var PlayerController PC;
var string MapName, Label;
var int Shot, Repeats;
var float Next;
var Vehicle Car;

function Finish(string Result)
{
    Log("PADS_TEST" @ Result);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function TravelTo(string Dest)
{
    local string GameType;
    Disable('Tick');
    GameType="XGame.xDeathMatch";
    if (Dest ~= "ONS-Adara") GameType="Onslaught.ONSOnslaughtGame";
    PC.ConsoleCommand("open "$Dest$"?Game="$GameType$"?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False");
}

function Look(string Title, vector P, vector Target, optional int Count)
{
    if (Camera==None) Camera=Spawn(class'Eye',,,P);
    if (Camera==None || !Camera.SetLocation(P)) { Finish("FAILED camera" @ Title); return; }
    Camera.SetRotation(rotator(Target-P));
    PC.SetViewTarget(Camera);
    Label=Title;
    Repeats=Count;
    Next=Level.TimeSeconds+0.75;
}

function View()
{
    local class<Vehicle> CarClass;
    local Pawn Driver;
    if (MapName ~= "CTF-Paydor-Alpha-2")
    {
        if (Shot==0) Look("Park",vect(-2512,358,146),vect(-2285,480,64));
        else if (Shot==1) Look("Roof",vect(-168,688,817),vect(-28,863,725));
        else TravelTo("DM-Gael");
    }
    else if (MapName ~= "DM-Gael")
    {
        switch (Shot)
        {
            case 0: Look("Grid",vect(55,285,-292),vect(30,-100,-565));return;
            case 1: Look("Below",vect(5,16,-820),vect(120,-130,-550));return;
            case 2: Look("Side",vect(241,35,-451),vect(-244,-128,-583));return;
            case 3: Look("Lift",vect(4,1300,-300),vect(4,1850,-204),4);return;
            case 4: Look("Lamp",vect(142,1950,-290),vect(3,1806,-128),4);return;
            case 5: Look("High",vect(4,1440,62),vect(3,1850,148),4);return;
            case 6: Look("Top",vect(0,2185,68),vect(0,1800,28));return;
            case 7: Look("Back",vect(0,-1380,-300),vect(-5,-1810,-210));return;
        }
        TravelTo("ONS-Adara");
    }
    else if (MapName ~= "ONS-Adara")
    {
        switch (Shot)
        {
            case 0: Look("Pad",vect(-18200,6850,-6480),vect(-17998,6995,-6560));return;
            case 1: Look("Wide",vect(4474,-1313,-6415),vect(5570,-564,-6620));return;
            case 2: Look("Near",vect(-11510,1700,-6450),vect(-11311,1300,-6616));return;
            case 3:
                CarClass=class<Vehicle>(DynamicLoadObject("Onslaught.ONSRV",class'Class'));
                if (CarClass!=None)
                    Car=Spawn(CarClass,,,vect(4670,-1090,-6450),rot(0,6100,0));
                if (Car==None) { Finish("FAILED spawn");return; }
                Look("Pool",vect(4930,-948,-6360),vect(5323,-670,-6620));
                Next=Level.TimeSeconds+2.;
                return;
            case 4:
                Driver=PC.Pawn;
                if (Car==None || Driver==None) { Finish("FAILED car");return; }
                Car.KDriverEnter(Driver);
                Look("Lights",vect(4930,-948,-6360),vect(5323,-670,-6620));
                PC.SetRotation(Camera.Rotation);
                Next=Level.TimeSeconds+2.;
                return;
        }
        TravelTo("DM-VulkanLab");
    }
    else if (MapName ~= "DM-VulkanLab")
    {
        if (Shot==0) Look("Link",vect(-856,416,102),vect(-704,500,46));
        else if (Shot==1) Look("Bio",vect(-1496,416,102),vect(-1344,500,46));
        else Finish("complete");
    }
    else Finish("FAILED level" @ MapName);
}

function Tick(float DT)
{
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6 || Level.TimeSeconds<Next) return;
    if (PC==None) PC=Level.GetLocalPlayerController();
    if (PC==None) return;
    if (Level.TimeSeconds>45.) { Finish("FAILED timeout");return; }
    if (MapName=="")
    {
        if (Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!="1 0 1 1 1 4")
            if (PC.ConsoleCommand("VULKANMENU APPLY 3 1 0 1 1 1 4")!="VKM3 OK") return;
        MapName=string(Level.Outer.Name);
        Log("PADS_TEST start" @ MapName @ PC.ConsoleCommand("VULKANMENU STATUS 3"));
        if (!Level.Game.GameReplicationInfo.bMatchHasBegun) Level.Game.StartMatch();
        if (PC.bTogglescreenshotmodeOn) PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        PC.SetFOV(90);
        Next=Level.TimeSeconds+0.55;
        return;
    }
    if (PC.Pawn!=None && Car==None) PC.Pawn.bHidden=true;
    if (Label=="") { View(); return; }
    if (Camera==None || PC.ViewTarget!=Camera) { Finish("FAILED view" @ Label); return; }
    if (Car!=None) Log("PADS_TEST car" @ Car.Location @ Car.Rotation @ PC.Rotation);
    Log("PADS_TEST shot" @ MapName @ Label @ Camera.Location @ Camera.Rotation @ Level.TimeSeconds);
    PC.ConsoleCommand("SHOT");
    if (Repeats>1) { --Repeats; Next=Level.TimeSeconds+0.18;return; }
    Label="";
    ++Shot;
    Next=Level.TimeSeconds+0.4;
}
