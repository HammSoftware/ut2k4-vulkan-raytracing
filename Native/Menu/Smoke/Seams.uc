// Isolated Alpha-2 ground transitions and rounded facade, compiled as HammRoute.Paydor.
class Paydor extends Mutator;
var PlayerController PC;
var Eye Viewpoint;
var int Step;
var float Next;

function Finish(string Reason)
{
    Log("SEAMS_TEST" @ Reason);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function Look(vector P, vector Target)
{
    if (!Viewpoint.SetLocation(P)) { Finish("FAILED camera"); return; }
    Viewpoint.SetRotation(rotator(Target-P));
    PC.SetViewTarget(Viewpoint);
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
    if (Step==24) { Finish("complete"); return; }
    if ((Step%2)==0)
    {
        switch(Step/2)
        {
            case 0: Look(vect(-92,1350,79),vect(327,1805,38)); break;
            case 1: Look(vect(-102,1560,92),vect(146,1830,0)); break;
            case 2: Look(vect(182,1400,74),vect(-32,1695,0)); break;
            case 3: Look(vect(617,2112,152),vect(184,1975,2)); break;
            case 4: Look(vect(-180,1280,96),vect(-154,933,16)); break;
            case 5: Look(vect(8,1147,94),vect(-154,955,12)); break;
            case 6: Look(vect(1290,748,61),vect(858,639,17)); break;
            case 7: Look(vect(1214,750,50),vect(1080,702,2)); break;
            case 8: Look(vect(690,358,97),vect(659,53,8)); break;
            case 9: Look(vect(908,240,94),vect(653,52,5)); break;
            case 10: Look(vect(1030,1070,98),vect(277,2080,272)); break;
            case 11: Look(vect(1090,1760,109),vect(308,2130,260)); break;
        }
        Next=Level.TimeSeconds+0.9;
    }
    else
    {
        if (PC.ViewTarget!=Viewpoint) { Finish("FAILED view");return; }
        Log("SEAMS_TEST shot" @ Step @ Viewpoint.Location);
        PC.ConsoleCommand("SHOT");
        Next=Level.TimeSeconds+0.25;
    }
    ++Step;
}
