// Isolated stock-map stills. Compiled as HammRoute.Paydor with Eye.
class Paydor extends Mutator;

var PlayerController PC;
var Eye Mount;
var ShockProjectile Orb;
var string MapName, Profile, Label;
var int Shot, Frames;
var float Next;

function Finish(string Result)
{
    Log("RELEASEMAPS_TEST" @ Result);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function TravelTo(string Dest)
{
    local string GameType;
    Disable('Tick');
    GameType="XGame.xDeathMatch";
    if (Left(Dest,4) ~= "CTF-") GameType="XGame.xCTFGame";
    PC.ConsoleCommand("open "$Dest$"?Game="$GameType$"?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False");
}

function Look(string Title, vector P, vector Target, float Angle)
{
    if (Mount==None) Mount=Spawn(class'Eye',,,P);
    if (Mount==None || !Mount.SetLocation(P)) { Finish("FAILED camera" @ Title); return; }
    Mount.SetRotation(rotator(Target-P));
    PC.SetViewTarget(Mount);
    PC.SetFOV(Angle);
    Label=Title;
    Frames=0;
    // Let the history settle after each cut, and hide match-start messages.
    Next=Level.TimeSeconds+1.1;
    if (Shot==0) Next=Level.TimeSeconds+3.4;
}

function NextView()
{
    local xPawn Fighter;
    local Weapon Rifle;
    if (MapName ~= "DM-Icetomb")
    {
        if (Shot==0) Look("IceHall",vect(744,480,1080),vect(1516,-523,778),90);
        else if (Shot==1) Look("FrozenVault",vect(744,496,990),vect(1516,-523,872),82);
        else if (Shot==2) Look("Arch",vect(-1000,-1610,876),vect(-1010,-944,783),86);
        else TravelTo("DM-Rankin");
    }
    else if (MapName ~= "DM-Rankin")
    {
        // Light a stock player model near the glass with a Shock secondary.
        // The camera looks towards the glass, away from the shooter.
        if (Shot==0)
        {
            Fighter=Spawn(class'xPawn',,,vect(-689,38,-166),rot(0,26100,0));
            if (Fighter!=None)
            {
                Fighter.SetPhysics(PHYS_None);
                Fighter.SetCollision(false,false,false);
                Fighter.bAlreadySetup=false;
                Fighter.Setup(class'xUtil'.static.FindPlayerRecord("Xan"),true);
                Fighter.DeactivateSpawnProtection();
                Fighter.bPhysicsAnimUpdate=false;
                Rifle=Spawn(class'ShockRifle',Fighter);
                if (Rifle!=None)
                {
                    Fighter.Weapon=Rifle;
                    Rifle.Instigator=Fighter;
                    Rifle.AttachToPawn(Fighter);
                }
                Fighter.PlayAnim('JumpF_Mid',0.01,0.0);
                Fighter.SetAnimFrame(0.26);
                Log("RELEASEMAPS_TEST player" @ Fighter.Mesh @ Fighter.Location);
            }
            Instigator=PC.Pawn;
            Orb=Spawn(class'ShockProjectile',PC.Pawn,,vect(-758,108,-147),rot(0,32768,0));
            if (Orb!=None)
            {
                Orb.SetPhysics(PHYS_None);
                Orb.Velocity=vect(0,0,0);
                Orb.Acceleration=vect(0,0,0);
                Orb.LifeSpan=24;
            }
            Log("RELEASEMAPS_TEST projectile" @ Orb);
            Look("Factory",vect(-504,312,-203),vect(-810,63,-157),76);
        }
        else if (Shot==1) Look("HighWindows",vect(-678,334,-187),vect(-843,63,-158),76);
        else if (Shot==2) Look("Glazing",vect(-741,192,-190),vect(-843,126,-153),64);
        else TravelTo("DM-Corrugation");
    }
    else if (MapName ~= "DM-Corrugation")
    {
        if (Shot==0) Look("Tunnel",vect(2524,4020,-615),vect(2498,2896,-760),90);
        else if (Shot==1) Look("Waterline",vect(2524,4020,-641),vect(2518,2896,-704),82);
        else if (Shot==2) Look("Outlet",vect(2445,3887,-610),vect(2536,2896,-701),76);
        else TravelTo("DM-1on1-Albatross");
    }
    else if (MapName ~= "DM-1on1-Albatross")
    {
        if (Shot==0) Look("Stream",vect(-2576,-1216,-1870),vect(-2493,-2090,-1928),90);
        else if (Shot==1) Look("Ruins",vect(-2576,-1216,-1820),vect(-2640,-1924,-1860),84);
        else if (Shot==2) Look("Gorge",vect(-2493,-2182,-1810),vect(-2576,-1200,-1928),90);
        else TravelTo("CTF-1on1-Joust");
    }
    else if (MapName ~= "CTF-1on1-Joust")
    {
        if (Shot==0) Look("Sphinxes",vect(201,10976,-3172),vect(-120,10976,-3193),90);
        else if (Shot==1) Look("SunDisc",vect(307,10796,-3140),vect(-102,11062,-3196),90);
        else if (Shot==2) Look("Temple",vect(140,10976,-3197),vect(-120,10976,-3190),84);
        else Finish("complete");
    }
    else Finish("FAILED map" @ MapName);
}

function Tick(float DT)
{
    local string Status;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6) return;
    if (PC==None) PC=Level.GetLocalPlayerController();
    if (PC==None) return;
    if (Level.TimeSeconds>30.) { Finish("FAILED timeout" @ Level.Outer.Name @ Shot); return; }
    if (MapName=="")
    {
        if (!Level.Game.GameReplicationInfo.bMatchHasBegun) Level.Game.StartMatch();
        if (PC.myHUD==None) return;
        MapName=string(Level.Outer.Name);
        // The controller can carry the flag across travel, but the HUD is new.
        if (PC.bTogglescreenshotmodeOn) PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        PC.myHUD.bHideHUD=true;
        PC.myHUD.bCrosshairShow=false;
        Profile="5 2 1 1 1 4";
        Status=PC.ConsoleCommand("VULKANMENU STATUS 3");
        if (Right(Status,11)!=Profile && PC.ConsoleCommand("VULKANMENU APPLY 3" @ Profile)!="VKM3 OK")
        {
            Profile="1 2 1 1 1 4";
            if (Right(Status,11)!=Profile && PC.ConsoleCommand("VULKANMENU APPLY 3" @ Profile)!="VKM3 OK")
            { Finish("FAILED profile" @ MapName); return; }
            Log("RELEASEMAPS_TEST Quality fallback" @ MapName);
        }
    }
    if (PC.Pawn!=None) PC.Pawn.bHidden=true;
    if (Label=="")
    {
        if (Level.TimeSeconds<Next) return;
        if (Shot==0 && Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!=Profile) return;
        NextView();
        return;
    }
    ++Frames;
    if (Frames<32 || Level.TimeSeconds<Next) return;
    Status=PC.ConsoleCommand("VULKANMENU STATUS 3");
    if (Mount==None || PC.ViewTarget!=Mount || !PC.bTogglescreenshotmodeOn ||
        PC.myHUD==None || !PC.myHUD.bHideHUD || PC.myHUD.bCrosshairShow ||
        Right(Status,11)!=Profile || !(PC.ConsoleCommand("GETCURRENTRES") ~= "1920x1200"))
    { Finish("FAILED capture" @ MapName @ Label @ PC.ViewTarget @ Status); return; }
    Log("RELEASEMAPS_TEST shot" @ MapName @ Label @ Mount.Location @ Mount.Rotation @ Profile);
    PC.ConsoleCommand("SHOT");
    ++Shot;
    Label="";
    Next=Level.TimeSeconds+0.5;
}
