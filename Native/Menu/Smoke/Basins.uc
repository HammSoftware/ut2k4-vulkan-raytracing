// Compiled as HammRoute.Paydor only for the isolated -SceneCheck Basins run.
class Paydor extends Mutator;

const Profile="1 0 1 1 1 4";

var PlayerController PC;
var Eye Mount;
var float Next;
var int Shot, Frames;
var int StartedMS, TurnFrames;
var rotator InitialView;
var string Label;

function Finish(string Result)
{
    Log("BASINS_TEST" @ Result);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function TravelTo(string MapName)
{
    local string GameType;
    Disable('Tick');
    GameType="XGame.xDeathMatch";
    if (Left(MapName,4) ~= "CTF-") GameType="XGame.xCTFGame";
    if (MapName ~= "ONS-Adara") GameType="Onslaught.ONSOnslaughtGame";
    PC.ConsoleCommand("open "$MapName$"?Game="$GameType$"?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False");
}

// Two complete turns over ten wall-clock seconds, independent of FPS.
// No console polling or screenshot requests during the profile interval.
function bool Turning()
{
    local int Now, Elapsed;
    local rotator View;
    Now=Level.Second*1000+Level.Millisecond;
    if (TurnFrames==0)
    {
        InitialView=Mount.Rotation;
        StartedMS=Now;
        Log("BASINS_TEST begin turn ONS-Adara" @ Level.TimeSeconds);
    }
    Elapsed=(60000+Now-StartedMS)%60000;
    if (Elapsed>=10000)
    {
        Log("BASINS_TEST turn ONS-Adara" @ Elapsed @ TurnFrames);
        return false;
    }
    View=InitialView;
    View.Yaw+=Elapsed*65536/5000;
    Mount.SetRotation(View);
    ++TurnFrames;
    return true;
}

// Read the logo selected by xMonitor.UpdateForTeam without replacing it.
// Some matches use the original combiner's default symbol.
function CheckScreens()
{
    local xMonitor Screen;
    local Shader Display;
    local Combiner Artwork;
    local int Found;
    foreach AllActors(class'xMonitor',Screen)
    {
        if (Screen.Team>1 || Screen.Skins.Length<3) continue;
        if ((Found & (1 << Screen.Team))!=0) continue;
        Display=Shader(Screen.Skins[2]);
        if (Display==None) continue;
        Artwork=Combiner(Display.SelfIllumination);
        if (Artwork==None || Artwork.Material2==None) continue;
        Log("BASINS_TEST symbol" @ Screen.Team @ Display @ Artwork.Material2);
        Found=Found | (1 << Screen.Team);
        if (Found==3) return;
    }
}

function Look(string Title, vector P, vector Target)
{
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
    local Vehicle V;
    local class<Vehicle> Manta;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6) return;
    if (PC==None) PC=Level.GetLocalPlayerController();
    if (PC==None) return;
    MapName=string(Level.Outer.Name);
    if (MapName ~= "CTF-Paydor-Alpha-2") { TravelTo("DM-Corrugation"); return; }
    if (Level.TimeSeconds>45.) { Finish("FAILED timeout" @ MapName @ Shot); return; }
    if (Mount==None)
    {
        if (Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!=Profile)
        {
            if (PC.ConsoleCommand("VULKANMENU APPLY 3" @ Profile)!="VKM3 OK") return;
        }
        if (!Level.Game.GameReplicationInfo.bMatchHasBegun) Level.Game.StartMatch();
        if (!PC.bTogglescreenshotmodeOn) PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        PC.SetFOV(90);
    }
    if (PC.Pawn!=None) PC.Pawn.bHidden=true;
    if (Label!="")
    {
        ++Frames;
        if (Frames<20 || Level.TimeSeconds<Next) return;
        if (PC.ViewTarget!=Mount || Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!=Profile)
        {
            Finish("FAILED changed view or profile" @ MapName @ Label);
            return;
        }
        if (Shot==0 && (MapName ~= "CTF-Orbital2")) CheckScreens();
        if (Shot==0 && (MapName ~= "ONS-Adara"))
        {
            foreach DynamicActors(class'Vehicle',V)
                if (VSize(V.Location-Mount.Location)<1800.)
                    Log("BASINS_TEST vehicle" @ V @ V.Location);
        }
        Log("BASINS_TEST shot" @ MapName @ Label @ Mount.Location @ Mount.Rotation @ Profile);
        PC.ConsoleCommand("SHOT");
        Label="";
        ++Shot;
        Next=Level.TimeSeconds+0.6;
        return;
    }
    if (Level.TimeSeconds<Next) return;
    if (MapName ~= "DM-Corrugation")
    {
        if (Shot==0) Look("Turn",vect(2524,3792,-620),vect(2800,5072,-741));
        else if (Shot==1) Look("Bend",vect(2524,4020,-615),vect(2498,2896,-760));
        else TravelTo("DM-Icetomb");
    }
    else if (MapName ~= "DM-Icetomb")
    {
        if (Shot==0) Look("Lower",vect(-560,916,154),vect(-262,1200,-40));
        else if (Shot==1) Look("Upper",vect(1004,-2688,1330),vect(908,-2855,1132));
        else TravelTo("CTF-Orbital2");
    }
    else if (MapName ~= "CTF-Orbital2")
    {
        if (Shot==0) Look("Blue",vect(0,11750,-790),vect(0,12290,-790));
        else if (Shot==1) Look("Close",vect(306,12064,-787),vect(364,12294,-791));
        else if (Shot==2) Look("Red",vect(0,1336,-786),vect(0,795,-786));
        else TravelTo("CTF-Smote");
    }
    else if (MapName ~= "CTF-Smote")
    {
        // Put both views below the bridge deck at Z=1042.
        if (Shot==0) Look("Lava",vect(1110,-1650,880),vect(1080,-1934,420));
        else if (Shot==1) Look("Pulse",vect(1460,-1640,970),vect(1293,-2027,440));
        else TravelTo("DM-Gael");
    }
    else if (MapName ~= "DM-Gael")
    {
        if (Shot==0) Look("Pad",vect(0,-360,-225),vect(40,80,-520));
        else if (Shot==1) Look("Laser",vect(-244,-260,-296),vect(-215,36,-560));
        else TravelTo("DM-Insidious");
    }
    else if (MapName ~= "DM-Insidious")
    {
        if (Shot==0) Look("Tank",vect(300,-676,154),vect(836,-1215,105));
        else if (Shot==1) Look("Grate",vect(493,-1120,139),vect(608,-1280,8));
        else TravelTo("DM-HyperBlast2");
    }
    else if (MapName ~= "DM-HyperBlast2")
    {
        if (Shot==0) Look("Hull",vect(1730,1011,2930),vect(-550,1440,2250));
        else if (Shot==1) Look("Front",vect(-3065,1311,2200),vect(0,1150,1720));
        else TravelTo("DM-Rankin");
    }
    else if (MapName ~= "DM-Rankin")
    {
        if (Shot==0) Look("Hall",vect(-435,140,-225),vect(-843,98,-42));
        else if (Shot==1) Look("Glass",vect(-646,272,-196),vect(-843,200,-145));
        else TravelTo("AS-Glacier");
    }
    else if (MapName ~= "AS-Glacier")
    {
        if (Shot==0) Look("Bridge",vect(-750,4549,-2250),vect(-676,5017,-2723));
        else if (Shot==1) Look("Below",vect(-1400,4970,-2510),vect(-390,5190,-2723));
        else TravelTo("AS-Mothership");
    }
    else if (MapName ~= "AS-Mothership")
    {
        // View the Earth through the flight zone's lower sky portal.
        if (Shot==0) Look("Earth",vect(56000,23000,43000),vect(57000,23100,33000));
        else TravelTo("ONS-Adara");
    }
    else if (MapName ~= "ONS-Adara")
    {
        if (Shot==0) Look("Vehicle",vect(17290,2250,-6290),vect(18250,1990,-6570));
        else if (Shot==1)
        {
            if (Turning()) return;
            Look("Empty",vect(19020,1710,-6750),vect(19600,1510,-6820));
        }
        else if (Shot==2)
        {
            // Spawn only after the measured turns so profiling stays
            // independent of this extra vehicle and its physics.
            Manta=class<Vehicle>(DynamicLoadObject("Onslaught.ONSHoverBike",class'Class'));
            if (Manta!=None) V=Spawn(Manta,,,vect(19600,1510,-6640),rot(0,24576,0));
            if (V==None) { Finish("FAILED Manta"); return; }
            // Hold the empty Manta 180 units above FluidSurfaceInfo2.
            // Without a driver its hover physics settle on the pool bed.
            V.SetPhysics(PHYS_None);
            Log("BASINS_TEST shore vehicle" @ V @ V.Location);
            Look("Shore",vect(19020,1710,-6750),vect(19600,1510,-6820));
        }
        else Finish("complete");
    }
    else Finish("FAILED map" @ MapName);
}
