// Isolated Alpha-2 bay yard, street and rooftop boundary, compiled as HammRoute.Paydor.
class Paydor extends Mutator;
var PlayerController PC;
var Eye Viewpoint;
var int Step;
var float Next;

function Finish(string Reason)
{
    Log("EDGES_TEST" @ Reason);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function Look(vector P, vector Target)
{
    if (!Viewpoint.SetLocation(P)) { Finish("FAILED camera"); return; }
    Viewpoint.SetRotation(rotator(Target-P));
    PC.SetViewTarget(Viewpoint);
}

// Start on the roof and run east beyond the old stop. An early stop
// in the roof, an unblocked fall and a stop at the old grid all fail.
function bool RoofRun(xPawn P, int Y)
{
    local int I;
    local vector A;
    A=vect(3780,0,842);
    A.Y=Y;
    P.SetBase(None);
    P.SetPhysics(PHYS_None);
    P.Velocity=vect(0,0,0);
    P.Acceleration=vect(0,0,0);
    P.ShouldCrouch(false);
    if (!P.SetLocation(A) || VSize(P.Location-A)>1.5) { Log("EDGES_TEST start" @ P.Location); return false; }
    PC.SetRotation(rot(0,0,0));
    P.SetRotation(rot(0,0,0));
    P.SetPhysics(PHYS_Falling);
    for (I=0; I<90 && P.Physics!=PHYS_Walking; ++I)
        PC.MoveAutonomous(0.0125,false,false,false,false,DCLICK_None,vect(0,0,0),rot(0,0,0));
    Log("EDGES_TEST roof" @ Y @ "start" @ P.Location @ P.Physics @ P.Base);
    if (P.Physics!=PHYS_Walking) return false;
    for (I=0; I<80; ++I)
        PC.MoveAutonomous(0.0125,false,false,false,false,DCLICK_None,vect(1,0,0)*P.AccelRate,rot(0,0,0));
    Log("EDGES_TEST east" @ Y @ P.Location @ P.CollisionRadius @ P.Physics @ P.Base);
    // xPawn stops short of contact by the collision skin. Allow at most
    // one 12.5 ms movement step of clearance and no overrun of the eave.
    return P.Physics==PHYS_Walking && P.Location.X+P.CollisionRadius<=3889.36
           && P.Location.X+P.CollisionRadius>=3889.36-0.0125*P.GroundSpeed
           && Abs(P.Location.Y-Y)<3. && P.Location.Z>780.;
}

function TestEdge()
{
    local xPawn P;
    P=xPawn(PC.Pawn);
    if (P==None || P.Health<=0 || !P.bCollideWorld || !P.bCollideActors)
    { Finish("FAILED pawn"); return; }
    P.bHidden=false;
    PC.SetViewTarget(P);
    if (!RoofRun(P,1110) || !RoofRun(P,1650)) { Finish("FAILED east limit"); return; }
    Finish("complete");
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
    if (Step==18) { TestEdge(); return; }
    if ((Step%2)==0)
    {
        switch(Step/2)
        {
            case 0: Look(vect(617,2112,152),vect(184,1975,2)); break;
            case 1: Look(vect(412,1984,75),vect(115,1889,0)); break;
            case 2: Look(vect(2010,2404,78),vect(1060,2424,30)); break;
            case 3: Look(vect(1565,2326,78),vect(1040,2440,10)); break;
            case 4: Look(vect(826,2404,78),vect(1640,2440,10)); break;
            case 5: Look(vect(3758,1550,858),vect(3891,770,763)); break;
            case 6: Look(vect(3780,1110,876),vect(3956,695,800)); break;
            case 7: Look(vect(3705,594,1032),vect(3890,-47,885)); break;
            case 8: Look(vect(3750,1734,970),vect(3915,1610,747)); break;
        }
        Next=Level.TimeSeconds+0.9;
    }
    else
    {
        if (PC.ViewTarget!=Viewpoint) { Finish("FAILED view");return; }
        Log("EDGES_TEST shot" @ Step @ Viewpoint.Location);
        PC.ConsoleCommand("SHOT");
        Next=Level.TimeSeconds+0.25;
    }
    ++Step;
}
