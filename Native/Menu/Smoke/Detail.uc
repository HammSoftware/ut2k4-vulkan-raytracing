// Compiled as HammRoute.Paydor only for the isolated -SceneCheck Detail run.
class Paydor extends Mutator config(HammDetail);

var config string Profile;
var config bool bReference, bEarlySpawn;
var PlayerController PC;
var Eye Mount;
var Vehicle Subject;
var vector Origin;
var string MapName, Label;
var int ViewIndex, SampleIndex;
var float Next;

function Finish(string Result)
{
    Log("DETAIL_TEST" @ Result);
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

function Look(string Title, vector P, vector Target)
{
    if (Mount==None) Mount=Spawn(class'Eye',,,P);
    if (Mount==None || !Mount.SetLocation(P)) { Finish("FAILED camera" @ Title); return; }
    Mount.SetRotation(rotator(Target-P));
    PC.SetViewTarget(Mount);
    Label=Title;
    SampleIndex=0;
    Next=Level.TimeSeconds+0.8;
    // Sample animated surfaces at matching level times in both renderers.
    if (MapName ~= "DM-Icetomb") Next=FMax(Next,3.+1.4*ViewIndex);
}

// Keep the factory's actual vehicle and the stock turret. No artificial
// freeze, repositioning or spawning that could hide a pose update.
function LookAtVehicle(name Kind, string Title, vector P, vector Target)
{
    local Vehicle V;
    foreach AllActors(class'Vehicle',V)
        if (V.IsA(Kind) && V.Driver==None && !V.bDeleteMe && VSize(V.Location-Target)<250.)
        {
            Subject=V;
            Look(Title,P,Target);
            // Let the factory's blue materialization effect expire.
            if (Kind=='ONSArtillery' && !bEarlySpawn) Next=Level.TimeSeconds+8.;
            return;
        }
    if (Level.TimeSeconds>20.) Finish("FAILED missing" @ Kind);
    else Next=Level.TimeSeconds+0.2;
}

function NextView()
{
    if (MapName ~= "DM-Icetomb")
    {
        switch (ViewIndex)
        {
            case 0: Look("UpperStart",vect(1900,-3148,1270),vect(908,-2855,1132)); return;
            case 1: Look("UpperFar",vect(1900,-3148,2010),vect(908,-2855,1132)); return;
            case 2: Look("UpperNear",vect(1004,-2688,1330),vect(908,-2855,1132)); return;
            case 3: Look("LowerNear",vect(-560,916,154),vect(-262,1200,-40)); return;
            case 4: Look("LowerFar",vect(-839,939,300),vect(-262,1020,-40)); return;
            case 5: Look("PoolStart",vect(744,496,990),vect(1516,-523,778)); return;
            case 6: Look("PoolFar",vect(744,480,1080),vect(1516,-523,778)); return;
            case 7: Look("Weapon",vect(1738,2014,940),vect(2060,1956,698)); return;
            case 8: Look("Arch",vect(-1000,-1610,876),vect(-1010,-944,720)); return;
            case 9: Look("ArchBelow",vect(-1000,-170,960),vect(-1010,-944,1250)); return;
        }
        if (bReference) Finish("complete");
        else TravelTo("ONS-Adara");
    }
    else if (MapName ~= "ONS-Adara")
    {
        if (ViewIndex==0)
            LookAtVehicle('ONSArtillery',"Truck",vect(-21750,6620,-6500),vect(-22052,6452,-6560));
        else if (ViewIndex==1)
            LookAtVehicle('ONSManualGunPawn',"Turret",vect(-21217,8279,-6004),vect(-21475,8602,-6165));
        else TravelTo("DM-DE-Osiris2");
    }
    else if (MapName ~= "DM-DE-Osiris2")
    {
        if (ViewIndex==0) Look("Obelisk",vect(820,510,480),vect(0,-96,-235));
        else if (ViewIndex==1) Look("Foot",vect(696,200,50),vect(0,-96,-440));
        else Finish("complete");
    }
    else Finish("FAILED map" @ MapName);
}

function Tick(float DT)
{
    local FluidSurfaceInfo W;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6) return;
    if (PC==None) PC=Level.GetLocalPlayerController();
    if (PC==None) return;
    if (Level.TimeSeconds>45.) { Finish("FAILED timeout" @ Level.Outer.Name); return; }
    if (MapName=="")
    {
        if (string(Level.Outer.Name) ~= "CTF-Paydor-Alpha-2") { TravelTo("DM-Icetomb"); return; }
        if (!bReference && Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!=Profile)
            if (PC.ConsoleCommand("VULKANMENU APPLY 3" @ Profile)!="VKM3 OK") return;
        MapName=string(Level.Outer.Name);
        Log("DETAIL_TEST start" @ MapName @ bReference @ bEarlySpawn @ Profile);
        if (!Level.Game.GameReplicationInfo.bMatchHasBegun) Level.Game.StartMatch();
        // The player carries the flag across travel, but the new HUD starts visible.
        if (PC.bTogglescreenshotmodeOn) PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        PC.SetFOV(90);
    }
    if (PC.Pawn!=None) PC.Pawn.bHidden=true;
    if (Level.TimeSeconds<Next) return;
    if (Label=="") { NextView(); return; }
    if (Mount==None || PC.ViewTarget!=Mount) { Finish("FAILED view" @ Label); return; }
    if (!bReference && Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!=Profile)
    { Finish("FAILED profile" @ Label); return; }
    if (ViewIndex==0 && (MapName ~= "DM-Icetomb"))
        foreach AllActors(class'FluidSurfaceInfo',W)
            if (W.Skins.Length>0) Log("DETAIL_TEST water" @ W @ W.CullDistance @ W.Skins[0]);
            else Log("DETAIL_TEST water" @ W @ W.CullDistance);
    if (MapName ~= "ONS-Adara")
    {
        if (Subject==None || Subject.bDeleteMe || Subject.Driver!=None)
        { Finish("FAILED vehicle" @ Label); return; }
        if (SampleIndex==0) Origin=Subject.Location;
        if (VSize(Subject.Location-Origin)>3.) { Finish("FAILED moving" @ Subject); return; }
        Log("DETAIL_TEST subject" @ Subject @ Subject.Location @ Subject.Rotation);
    }
    Log("DETAIL_TEST shot" @ MapName @ Label @ Mount.Location @ Mount.Rotation @ Level.TimeSeconds);
    PC.ConsoleCommand("SHOT");
    ++SampleIndex;
    if (Subject!=None && SampleIndex<8)
    {
        Next=Level.TimeSeconds+0.15;
        return;
    }
    ++ViewIndex;
    Subject=None;
    Label="";
    Next=Level.TimeSeconds+0.45;
}
