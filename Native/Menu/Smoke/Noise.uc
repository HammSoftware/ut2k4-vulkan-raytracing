// Copied to the isolated test package as HammRoute.Paydor.
class Paydor extends Mutator;

const RaysOn="1 0 1 1 1 4";
const RaysOff="1 0 0 0 0 4";

var PlayerController PC;
var Eye Mount;
var int Series, SampleTick, ShotCount;
var float NextSeries;

function Finish(string Reason)
{
    Log("NOISE_TEST" @ Reason);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function bool ApplyProfile(string Modes)
{
    return PC.ConsoleCommand("VULKANMENU APPLY 3" @ Modes)=="VKM3 OK"
        && Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)==Modes;
}

function bool Aim(int OffsetTicks)
{
    local vector A,B;
    local rotator R;
    // Same two viewpoints as the last two captures in Lighting.uc.
    if (Series%2==0)
    {
        A=vect(-2448,40,65);
        B=vect(-2608,274,6);
    }
    else
    {
        A=vect(-2530,-1875,66);
        B=vect(-2351,-2200,60);
    }
    R=rotator(B-A);
    A+=vector(R)*(OffsetTicks*0.0625);
    R.Yaw+=3*OffsetTicks;
    if (Mount==None) Mount=Spawn(class'Eye',,,A);
    if (Mount==None || !Mount.SetLocation(A)) return false;
    Mount.SetRotation(R);
    if (PC.ViewTarget!=Mount) PC.SetViewTarget(Mount);
    return true;
}

function Tick(float DT)
{
    local string MapName,Status,Modes;
    local int OffsetTicks;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<0.6 || Level.TimeSeconds<NextSeries) return;
    if (PC==None) PC=Level.GetLocalPlayerController();
    if (PC==None) return;
    MapName=string(Level.Outer.Name);
    if (MapName ~= "CTF-Paydor-Alpha-2")
    {
        Disable('Tick');
        PC.ConsoleCommand("open DM-VulkanLab?Game=XGame.xDeathMatch?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False");
        return;
    }
    if (!(MapName ~= "DM-VulkanLab")) { Finish("FAILED map" @ MapName); return; }
    if (SampleTick==0)
    {
        if (Series==4)
        {
            if (!ApplyProfile(RaysOn)) Finish("FAILED restore");
            else Finish("complete");
            return;
        }
        Modes=RaysOn;
        if (Series>=2) Modes=RaysOff;
        if (Series==2 && !ApplyProfile(Modes)) { Finish("FAILED control"); return; }
        Status=PC.ConsoleCommand("VULKANMENU STATUS 3");
        if (Right(Status,11)!=Modes)
        {
            if (Series!=0 || Level.TimeSeconds>45.) Finish("FAILED profile" @ Status);
            return;
        }
        if (Series==0)
        {
            Level.Game.StartMatch();
            if (!PC.bTogglescreenshotmodeOn) PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
            if (PC.Pawn!=None) PC.Pawn.bHidden=True;
            PC.SetFOV(90);
        }
        Log("NOISE_TEST series" @ Series @ MapName @ Status);
    }
    // Fixed simulation steps keep the motion identical across driver builds.
    // After four stills, move back four units and pass through the same pose
    // in motion. Take the moving samples at -3, 0 and +3 units.
    ++SampleTick;
    if (SampleTick>191) OffsetTicks=Max(255-SampleTick,SampleTick-255)-64;
    if (SampleTick==1 || SampleTick>191)
        if (!Aim(OffsetTicks)) { Finish("FAILED camera"); return; }
    switch (SampleTick)
    {
        case 48: case 91: case 138: case 191:
        case 271: case 319: case 367:
            if (PC.ViewTarget!=Mount) { Finish("FAILED view"); return; }
            ++ShotCount;
            Log("NOISE_TEST shot" @ ShotCount @ Series @ SampleTick @ Level.TimeSeconds @ Mount.Location @ Mount.Rotation);
            PC.ConsoleCommand("SHOT");
            break;
    }
    if (SampleTick==367)
    {
        // Let the final readback finish before changing the view or profile.
        NextSeries=Level.TimeSeconds+0.5;
        SampleTick=0;
        ++Series;
    }
}
