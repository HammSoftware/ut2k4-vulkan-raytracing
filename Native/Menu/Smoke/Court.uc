// Isolated Alpha-2 courtyard views, compiled as HammRoute.Paydor.
class Paydor extends Mutator;
var PlayerController PC;
var Eye Viewpoint;
var int Step;
var float Next;

function Finish(string Reason)
{
    Log("COURT_TEST" @ Reason);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function Look(vector P, vector Target)
{
    if (!Viewpoint.SetLocation(P)) { Finish("FAILED camera"); return; }
    Viewpoint.SetRotation(rotator(Target-P));
    PC.SetViewTarget(Viewpoint);
}

function bool Surface(vector Goal, vector Delta)
{
    local Actor A;
    local vector Point, Normal;
    A=PC.Trace(Point,Normal,Goal-Delta,Goal+Delta,true);
    Log("COURT_TEST surface" @ Goal @ Point @ A);
    // UE2 backs the hit away from a static mesh along the trace by 4 UU.
    // The exported triangles are checked separately without this margin.
    return A!=None && A.Name=='PDHofanschluss' && VSize(Point-Goal-4*(Delta/VSize(Delta)))<1.;
}

function bool CheckCourt()
{
    local vector Down, Front;
    local Actor A;
    Down=vect(0,0,45);
    Front=vect(0,62,0);
    // The older package has no fill, so still allow baseline shots.
    foreach AllActors(class'Actor', A)
        if (A.Name=='PDHofanschluss') break;
    if (A==None || A.Name!='PDHofanschluss') { Log("COURT_TEST baseline"); return true; }
    return Surface(vect(-62,1942,-14.2),Down) && Surface(vect(70,2010,-14.2),Down) &&
           Surface(vect(277,2083,-14.2),Down) && Surface(vect(306,2068,-14.2),Down) &&
           Surface(vect(365,2390,-8.399),Down) && Surface(vect(349,2427,-8.399),Down) &&
           Surface(vect(544,1913.59,40),Front) && Surface(vect(544,1913.59,81),Front) &&
           Surface(vect(673,1902,123.8),Down) && Surface(vect(698,1899,123.8),Down) &&
           Surface(vect(714,1903,123.8),Down);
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
    if (Step==12)
    {
        if (CheckCourt()) Finish("complete");
        else Finish("FAILED courtyard collision");
        return;
    }
    if ((Step%2)==0)
    {
        switch(Step/2)
        {
            case 0: Look(vect(840,2260,510),vect(392,1810,20)); break;
            case 1: Look(vect(732,2148,219),vect(470,1889,61)); break;
            case 2: Look(vect(617,2112,152),vect(184,1975,2)); break;
            case 3: Look(vect(938,1929,247),vect(601,1779,61)); break;
            case 4: Look(vect(349,1744,1104),vect(347,1743,0)); break;
            case 5: Look(vect(140,1980,100),vect(527,1854,54)); break;
        }
        Next=Level.TimeSeconds+0.9;
    }
    else
    {
        if (PC.ViewTarget!=Viewpoint) { Finish("FAILED view");return; }
        Log("COURT_TEST shot" @ Step @ Viewpoint.Location);
        PC.ConsoleCommand("SHOT");
        Next=Level.TimeSeconds+0.25;
    }
    ++Step;
}
