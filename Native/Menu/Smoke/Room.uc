// Compiled as HammRoute.Paydor only for the isolated Room scene check.
class Paydor extends Mutator;

var Eye Camera;
var PlayerController PC;
var string MapName, Label;
var int Shot, Repeats;
var float Next;
var Vehicle Car;

function Finish(string Result)
{
    Log("ROOM_TEST" @ Result);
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
    local Actor Panel, Table, Hit;
    local vector Contact, Axis;
    if (MapName ~= "CTF-Paydor-Alpha-2")
    {
        switch (Shot)
        {
            case 0: Look("Roof",vect(-28,565,825),vect(-28,910,773));return;
            case 1: Look("Park",vect(-2560,475,190),vect(-2230,481,147));return;
            case 2: Look("Fence",vect(-1500,130,113),vect(-1840,172,90));return;
            case 3: Look("Rear",vect(-1250,-2570,120),vect(-1320,-2934,97));return;
            case 4: Look("Lane",vect(65,1440,84),vect(180,1803,47));return;
            case 5: Look("East",vect(3490,145,128),vect(3500,380,110));return;
            case 6: Look("Sofa",vect(1920,-1230,275),vect(1737,-1405,169));return;
            case 7: Look("Glass",vect(2080,-734,279),vect(1937,-566,209));return;
            case 8: Look("GlassTop",vect(2048,-555,253),vect(1937,-600,209));return;
            case 9: Look("Street",vect(152,1208,112),vect(-277,1005,25));return;
            case 10: Look("StreetReverse",vect(-331,1110,92),vect(420,1340,22));return;
            case 11:
                foreach AllActors(class'Actor', Panel, 'Kommodenglas')
                {
                    if (Panel.Name!='PDKommodenglas') continue;
                    Hit=PC.Trace(Contact,Axis,Panel.Location-vect(0,0,20),Panel.Location+vect(0,0,45),true);
                    Log("ROOM_TEST middle" @ Hit @ Contact);
                    if (Hit!=Panel) { Finish("FAILED top centre");return; }
                    Hit=PC.Trace(Contact,Axis,Panel.Location+vect(5,-35,-20),Panel.Location+vect(5,-35,45),true);
                    Log("ROOM_TEST contact" @ Hit @ Contact @ Panel.Location @ Panel.bCollideActors @ Panel.bProjTarget @ Panel.bBlockZeroExtentTraces);
                    if (Hit!=Panel)
                    {
                        Hit=PC.Trace(Contact,Axis,Panel.Location+vect(5,-35,-0.2),Panel.Location+vect(5,-35,45),true);
                        Log("ROOM_TEST short" @ Hit @ Contact);
                        Finish("FAILED top collision");return;
                    }
                    Panel.TakeDamage(1,None,Contact,vect(0,0,-1),class'DamageType');
                    Log("ROOM_TEST broken" @ Panel @ Panel.bHidden @ Panel.bCollideActors @ Panel.GetPropertyText("AnzahlEffekte"));
                    if (!Panel.bHidden || Panel.bCollideActors || Panel.bProjTarget)
                    {
                        Finish("FAILED break");return;
                    }
                    Look("Broken",vect(2048,-555,253),vect(1937,-600,209));
                    Next=Level.TimeSeconds+0.12;
                    return;
                }
                Finish("FAILED panel");return;
            case 12:
                foreach AllActors(class'Actor', Table)
                    if (Table.IsA('Bruchobjekt') && Table.GetPropertyText("Art")=="1")
                        Table.TakeDamage(1,None,Table.Location,vect(0,0,-1),class'DamageType');
                Look("Floor",vect(1920,-1230,275),vect(1737,-1405,169));
                Next=Level.TimeSeconds+2.;
                return;
        }
        TravelTo("ONS-Adara");
    }
    else if (MapName ~= "ONS-Adara")
    {
        switch (Shot)
        {
            case 0:
                CarClass=class<Vehicle>(DynamicLoadObject("Onslaught.ONSRV",class'Class'));
                if (CarClass!=None)
                    Car=Spawn(CarClass,,,vect(4670,-1090,-6450),rot(0,6100,0));
                if (Car==None) { Finish("FAILED spawn");return; }
                Look("Pool",vect(4930,-948,-6360),vect(5323,-670,-6620));
                Next=Level.TimeSeconds+2.;
                return;
            case 1:
                Driver=PC.Pawn;
                if (Car==None || Driver==None) { Finish("FAILED car");return; }
                Car.KDriverEnter(Driver);
                Look("Lights",vect(4930,-948,-6360),vect(5323,-670,-6620));
                PC.SetRotation(Camera.Rotation);
                Next=Level.TimeSeconds+2.;
                return;
            case 2:
                Car.KDriverLeave(true);
                Look("Parked",vect(4930,-948,-6360),vect(5323,-670,-6620));
                Next=Level.TimeSeconds+2.;
                return;
            case 3:
                Car.Destroy();
                CarClass=class<Vehicle>(DynamicLoadObject("Onslaught.ONSPRV",class'Class'));
                if (CarClass!=None)
                    Car=Spawn(CarClass,,,vect(4670,-1090,-6450),rot(0,6100,0));
                if (Car==None || PC.Pawn==None) { Finish("FAILED truck");return; }
                Look("Truck",vect(5220,-1260,-6350),vect(5020,-813,-6570));
                Next=Level.TimeSeconds+2.;
                return;
            case 4:
                Car.KDriverEnter(PC.Pawn);
                Look("TruckOn",vect(5220,-1260,-6350),vect(5020,-813,-6570));
                PC.SetRotation(Camera.Rotation);
                Next=Level.TimeSeconds+2.;
                return;
        }
        TravelTo("DM-VulkanLab");
    }
    else if (MapName ~= "DM-VulkanLab")
    {
        if (Shot==0) Look("PoolTop",vect(105,-790,115),vect(0,-1410,15));
        else if (Shot==1) Look("Basin",vect(-260,-1060,85),vect(65,-1570,60));
        else if (Shot==2) Look("Translocator",vect(-499,726,98),vect(-704,804,43),6);
        else Finish("complete");
    }
    else Finish("FAILED level" @ MapName);
}

function Tick(float DT)
{
    local Actor A;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6 || Level.TimeSeconds<Next) return;
    if (PC==None) PC=Level.GetLocalPlayerController();
    if (PC==None) return;
    if (Level.TimeSeconds>45.) { Finish("FAILED timeout");return; }
    if (MapName=="")
    {
        if (Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!="1 0 1 1 1 4")
            if (PC.ConsoleCommand("VULKANMENU APPLY 3 1 0 1 1 1 4")!="VKM3 OK") return;
        MapName=string(Level.Outer.Name);
        Log("ROOM_TEST start" @ MapName @ PC.ConsoleCommand("VULKANMENU STATUS 3"));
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
    if (Car!=None)
        foreach DynamicActors(class'Actor', A)
            if (A.Owner==Car && (A.bCorona || InStr(Caps(string(A.Class)),"HEADLIGHT")>=0))
                Log("ROOM_TEST beam" @ A @ A.Location @ A.Rotation @ A.bHidden @ A.bCorona @ A.DrawType @ A.GetPropertyText("bActive") @ A.GetPropertyText("bEnabled") @ A.GetPropertyText("FOV") @ Car.GetPropertyText("bDriving") @ Car.GetPropertyText("bUseHeadlights") @ Car.GetPropertyText("HeadlightScaling"));
    if (Car!=None) Log("ROOM_TEST car" @ Car.Location @ Car.Rotation @ PC.Rotation @ Car.GetPropertyText("HeadlightProjectorMaterial") @ Car.GetPropertyText("HeadlightProjectorRotation"));
    Log("ROOM_TEST shot" @ MapName @ Label @ Camera.Location @ Camera.Rotation @ Level.TimeSeconds);
    PC.ConsoleCommand("SHOT");
    if (Repeats>1) { --Repeats; Next=Level.TimeSeconds+0.18;return; }
    Label="";
    ++Shot;
    Next=Level.TimeSeconds+0.4;
}
