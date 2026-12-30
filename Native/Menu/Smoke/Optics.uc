// Isolated Alpha-2 material and geometry views, compiled as HammRoute.Paydor.
class Paydor extends Mutator;
var PlayerController PC;
var Eye Viewpoint;
var int Step;
var float Next, WalkStart;
var int Walk;

function Finish(string Reason)
{
    Log("OPTICS_TEST" @ Reason);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function Look(vector P, vector Target)
{
    if (!Viewpoint.SetLocation(P)) { Finish("FAILED camera"); return; }
    Viewpoint.SetRotation(rotator(Target-P));
    PC.SetViewTarget(Viewpoint);
}

function Probe(vector A,vector B)
{
    local Actor Obstacle;
    local vector P,N;
    Obstacle=PC.Trace(P,N,B,A,true);
    Log("OPTICS_TEST probe" @ A @ Obstacle @ P);
}

function CheckPassage()
{
    local Pawn P;
    local vector A;
    if (Walk==0 && WalkStart==0.)
    {
    Probe(vect(-2105,-260,78),vect(-2105,-130,78));
    Probe(vect(-2030,-260,78),vect(-2030,-130,78));
    Probe(vect(-3981,-2144,-150),vect(-3981,-2144,-241));
    Probe(vect(-4290,-2281,75),vect(-4290,-2281,-50));
    Probe(vect(1869,-592,254),vect(1869,-592,140));
    }
    P=PC.Pawn;
    if (P==None) { Finish("FAILED no pawn"); return; }
    A=vect(1967,-1115,204)+(Walk-1)*vect(0,20,0);
    if (WalkStart==0.)
    {
        if (!P.SetLocation(A)) { Finish("FAILED spawn" @ A); return; }
        P.SetPhysics(PHYS_Walking);
        P.SetRotation(rot(0,0,0));
        P.Velocity=vect(0,0,0);
        WalkStart=Level.TimeSeconds;
    }
    if (P.Location.X>2250 || Level.TimeSeconds>WalkStart+1.6)
    {
        Log("OPTICS_TEST walk" @ A @ P.Location @ (P.Location.X>2250));
        WalkStart=0.;
        ++Walk;
        if (Walk==3) Finish("complete");
        return;
    }
    P.Velocity.X=300.;
    P.Acceleration.X=P.AccelRate;
}

function Tick(float DT)
{
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6 || Level.TimeSeconds<Next) return;
    if (PC==None)
    {
        PC=Level.GetLocalPlayerController();
        if (PC==None) return;
        if (!Level.Game.GameReplicationInfo.bMatchHasBegun) Level.Game.StartMatch();
        if (!PC.bTogglescreenshotmodeOn) PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        PC.SetFOV(90);
        Viewpoint=Spawn(class'Eye',,,vect(840,2260,510));
        if (Viewpoint==None) { Finish("FAILED spawn"); return; }
    }
    if (PC.Pawn!=None) PC.Pawn.bHidden=True;
    if (Step==0 && Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!="1 0 1 1 1 4")
    {
        if (Level.TimeSeconds>20.) Finish("FAILED lighting startup");
        return;
    }
    if (Step==26) { CheckPassage(); return; }
    if ((Step%2)==0)
    {
        switch(Step/2)
        {
            case 0: Look(vect(1701,-680,239),vect(1868,-592,191)); break;
            case 1: Look(vect(1690,-566,224),vect(1880,-668,194)); break;
            case 2: Look(vect(1741,-846,237),vect(1626,-767,218)); break;
            case 3: Look(vect(1926,-1114,230),vect(2160,-1115,210)); break;
            case 4: Look(vect(-2248,76,138),vect(-2070,-214,104)); break;
            case 5: Look(vect(-2041,-339,117),vect(-2070,-203,99)); break;
            case 6: Look(vect(-3650,-1571,-136),vect(-4050,-2040,-161)); break;
            case 7: Look(vect(-3675,-2258,-126),vect(-4050,-1834,-165)); break;
            case 8: Look(vect(3300,-2555,224),vect(3380,-2971,196)); break;
            case 9: Look(vect(-3790,2750,143),vect(-3660,2508,71)); break;
            case 10: Look(vect(115,-381,103),vect(735,-309,47)); break;
            case 11: Look(vect(1580,-315,115),vect(997,-306,71)); break;
            case 12: Look(vect(-430,-392,102),vect(-883,-228,54)); break;
        }
        Next=Level.TimeSeconds+0.9;
    }
    else
    {
        if (PC.ViewTarget!=Viewpoint) { Finish("FAILED view");return; }
        Log("OPTICS_TEST shot" @ Step @ Viewpoint.Location);
        PC.ConsoleCommand("SHOT");
        Next=Level.TimeSeconds+0.25;
    }
    ++Step;
}
