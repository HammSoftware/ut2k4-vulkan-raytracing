// Compiled once as HammRoute.Paydor in the isolated test copy.
class Paydor extends Mutator config(HammTour);

const Profile="1 0 1 1 1 4";
var config string Itinerary[12];
var PlayerController PC;
var Eye Mount;
var vector Position[2];
var rotator Heading[2];
var float Next, Score[2];
var int Step, Slot, Frames, StartMS, TurnFrames;
var string MapName;

// NoIntro normally switches to the main menu on its first tick. Keep
// the loading room alive for the two views in the isolated copy only.
function PreBeginPlay()
{
    local ScriptedTrigger T;
    local Action_WAITFORTIMER Wait;
    Super.PreBeginPlay();
    if (Level.NetMode!=NM_Standalone || Level.Outer.Name!='NoIntro') return;
    foreach AllActors(class'ScriptedTrigger',T)
        if (T.Actions.Length==2 && T.Actions[1]!=None && T.Actions[1].IsA('ACTION_GotoMenu'))
        {
            Wait=Action_WAITFORTIMER(T.Actions[0]);
            if (Wait!=None) Wait.PauseTime=60.;
        }
}

function Finish(string Result)
{
    Log("TOUR_TEST" @ Result);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function TravelTo(string Dest)
{
    local string GameType;
    if (Dest=="") { Finish("complete"); return; }
    Disable('Tick');
    GameType="XGame.xDeathMatch";
    if (Left(Dest,4) ~= "CTF-") GameType="XGame.xCTFGame";
    if (Left(Dest,4) ~= "ONS-") GameType="Onslaught.ONSOnslaughtGame";
    // Two movie/example maps lack a PlayerStart. The old DM-Paydor
    // package can reject the pawn at PlayerStart14 and force a death cam.
    if ((Dest ~= "MOV-UT2004-Intro") || (Dest ~= "ParticleExamples") || (Dest ~= "DM-Paydor"))
        GameType=GameType$"?SpectatorOnly=1";
    Log("TOUR_TEST load" @ Dest);
    if (Dest ~= "Entry") Dest="TourEntryCopy";
    PC.ConsoleCommand("open "$Dest$"?Game="$GameType$"?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False");
}

// Score the clear distance across the field of view. A single long
// centre trace could point straight through a narrow gap in a wall.
function Consider(vector Origin)
{
    local vector Hit, Normal;
    local float D[8], S, Best;
    local rotator View, Aim;
    local int I;
    View.Pitch=-700;
    for (I=0; I<8; ++I)
    {
        View.Yaw=I*8192;
        if (Trace(Hit,Normal,Origin+vector(View)*3200,Origin,false)==None)
            D[I]=3200;
        else D[I]=VSize(Hit-Origin);
    }
    for (I=0; I<8; ++I)
    {
        S=D[I]+0.6*FMin(D[(I+7)%8],D[(I+1)%8]);
        if (S>Best)
        {
            Best=S;
            Aim.Pitch=View.Pitch;
            Aim.Yaw=I*8192;
        }
    }
    if (Best<125.) return;
    if (Best>Score[0])
    {
        if (VSize(Position[0]-Origin)>275.)
        {
            Score[1]=Score[0]; Position[1]=Position[0]; Heading[1]=Heading[0];
        }
        Score[0]=Best; Position[0]=Origin; Heading[0]=Aim;
    }
    else if (Best>Score[1] && VSize(Position[0]-Origin)>275.)
    {
        Score[1]=Best; Position[1]=Origin; Heading[1]=Aim;
    }
}

function bool SelectViews()
{
    local PlayerStart S;
    local NavigationPoint N;
    local Actor A;
    local int Count;
    if (MapName ~= "ONS-Adara")
    {
        Position[0]=vect(17290,2250,-6290);
        Heading[0]=rotator(vect(18250,1990,-6570)-Position[0]);
        Position[1]=vect(18560,1760,-6470);
        Heading[1]=rotator(vect(19852,1391,-6820)-Position[1]);
        return true;
    }
    if ((MapName ~= "Entry") || (MapName ~= "NoIntro"))
    {
        // Intentionally empty loading rooms, too small for the clearance test.
        Position[0]=vect(0,0,10);
        Position[1]=vect(0,0,10);
        Heading[1].Yaw=16384;
        return true;
    }
    if (MapName ~= "ParticleExamples")
    {
        Position[0]=vect(0,-860,245);
        Heading[0]=rotator(vect(0,-215,155)-Position[0]);
        Position[1]=vect(0,480,215);
        Heading[1]=rotator(vect(30,-335,165)-Position[1]);
        return true;
    }
    if ((MapName ~= "CTF-TwinTombs") || (MapName ~= "CTF-FaceClassic") || (MapName ~= "CTF-DE-ElecFields"))
    {
        // A wide clearance test favours sky portals on these outdoor
        // maps. Use each team's base as the origin of the turn instead.
        foreach AllActors(class'Actor',A)
        {
            if (!A.IsA('xBlueFlagBase') && !A.IsA('xRedFlagBase')) continue;
            Consider(A.Location+vect(0,0,62));
        }
        if (Score[1]>0.) return true;
    }
    if ((Left(MapName,4) ~= "MOV-") || (MapName ~= "endgame") || (MapName ~= "NvidiaLogo") || (MapName ~= "DM-Phobos2"))
    {
        // Some movies park the player in a separate black box. Use two
        // original camera keyframes from the actual set instead.
        foreach AllActors(class'Actor',A)
        {
            if (!A.IsA('InterpolationPoint') || SkyZoneInfo(A.Region.Zone)!=None) continue;
            if (Count==1 && VSize(Position[0]-A.Location)<450.) continue;
            Position[Count]=A.Location;
            Heading[Count]=A.Rotation;
            ++Count;
            if (Count==2) return true;
        }
        Count=0;
    }
    foreach AllActors(class'PlayerStart',S)
    {
        if (SkyZoneInfo(S.Region.Zone)!=None) continue;
        Consider(S.Location+vect(0,0,26));
        ++Count;
        if (Count==16) break;
    }
    if (Score[0]==0. || Score[1]==0.)
    {
        Count=0;
        foreach AllActors(class'NavigationPoint',N)
        {
            if (SkyZoneInfo(N.Region.Zone)!=None) continue;
            Consider(N.Location+vect(0,0,26));
            ++Count;
            if (Count==24) break;
        }
    }
    if (Score[0]==0.)
    {
        // Cinematic and example packages can lack navigation entirely.
        Count=0;
        foreach AllActors(class'Actor',A)
        {
            if (!(A.IsA('InterpolationPoint') || A.IsA('CameraSpot') ||
                A.IsA('Light') || A.IsA('Emitter')) || SkyZoneInfo(A.Region.Zone)!=None) continue;
            Consider(A.Location-vect(0,0,40));
            ++Count;
            if (Count==16) break;
        }
    }
    if (Score[0]==0.) return false;
    if (Score[1]==0.)
    {
        Position[1]=Position[0];
        Heading[1]=Heading[0];
        Heading[1].Yaw+=5000;
    }
    return true;
}

function Look(int I)
{
    if (Mount==None) Mount=Spawn(class'Eye',,,Position[I]);
    if (Mount==None || !Mount.SetLocation(Position[I])) { Finish("FAILED camera" @ MapName); return; }
    Mount.SetRotation(Heading[I]);
    PC.SetViewTarget(Mount);
    Next=Level.TimeSeconds+0.25;
    Frames=0;
}

function Tick(float DT)
{
    local int Now, Elapsed;
    local rotator View;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<0.45) return;
    if (PC==None) PC=Level.GetLocalPlayerController();
    if (PC==None) return;
    if (Level.TimeSeconds>40.) { Finish("FAILED timeout" @ Level.Outer.Name); return; }
    if (PC.Pawn!=None) PC.Pawn.bHidden=true;
    ++Frames;
    if (Level.TimeSeconds<Next) return;
    if (Step==0)
    {
        MapName=string(Level.Outer.Name);
        if (MapName ~= "TourEntryCopy") MapName="Entry";
        if (Itinerary[0]=="") { Finish("FAILED itinerary"); return; }
        for (Slot=0; Slot<ArrayCount(Itinerary); ++Slot)
            if (Itinerary[Slot] ~= MapName) break;
        if (Slot==ArrayCount(Itinerary))
        {
            if (MapName ~= "CTF-Paydor-Alpha-2") TravelTo(Itinerary[0]);
            else Finish("FAILED unexpected" @ MapName);
            return;
        }
        if (Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!=Profile)
        {
            if (Level.TimeSeconds>25.) { Finish("FAILED graphics" @ MapName); return; }
            PC.ConsoleCommand("VULKANMENU APPLY 3" @ Profile);
            Next=Level.TimeSeconds+0.35;
            return;
        }
        Log("TOUR_TEST start" @ MapName @ Profile);
        if (!Level.Game.GameReplicationInfo.bMatchHasBegun) Level.Game.StartMatch();
        if (!PC.bTogglescreenshotmodeOn) PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        PC.SetFOV(90);
        if (!SelectViews()) { Finish("FAILED viewpoint" @ MapName); return; }
        Look(0);
        Step=1;
        return;
    }
    if (Step==1 || Step==3)
    {
        if (Frames<8) return;
        if (PC.ViewTarget!=Mount) { Finish("FAILED view" @ MapName); return; }
        if (Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!=Profile)
        {
            Finish("FAILED graphics" @ MapName);
            return;
        }
        Log("TOUR_TEST shot" @ MapName @ ((Step+1)/2) @ Mount.Location @ Mount.Rotation);
        PC.ConsoleCommand("SHOT");
        ++Step;
        // Let the screenshot write complete before travelling or quitting.
        Next=Level.TimeSeconds+0.45;
        return;
    }
    if (Step==2)
    {
        Now=Level.Second*1000+Level.Millisecond;
        if (TurnFrames==0) StartMS=Now;
        Elapsed=(60000+Now-StartMS)%60000;
        if (Elapsed<1300)
        {
            View=Heading[0];
            View.Yaw+=Elapsed*65536/1300;
            Mount.SetRotation(View);
            ++TurnFrames;
            return;
        }
        Log("TOUR_TEST turn" @ MapName @ Elapsed @ TurnFrames @ Level.bDropDetail);
        Step=3;
        Look(1);
        return;
    }
    Log("TOUR_TEST done" @ MapName);
    if (Slot+1>=ArrayCount(Itinerary)) Finish("complete");
    else TravelTo(Itinerary[Slot+1]);
}
