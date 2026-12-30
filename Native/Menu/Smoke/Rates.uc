// Exercise STAT FPS, both FPOS positions and live DLSS-G switching.
class Paydor extends Mutator;
var PlayerController PC;
var Eye Viewpoint;
var int Step;
var float Next;

function Finish(string Reason)
{
    Log("Rates_TEST" @ Reason);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function Tick(float DT)
{
    local string Info;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6 || Level.TimeSeconds<Next) return;
    if (PC==None)
    {
        PC=Level.GetLocalPlayerController();
        if (PC==None) return;
        if (!Level.Game.GameReplicationInfo.bMatchHasBegun) Level.Game.StartMatch();
        Viewpoint=Spawn(class'Eye',,,vect(1030,1070,98),rotator(vect(-753,1010,174)));
        if (Viewpoint==None) { Finish("FAILED spawn"); return; }
        PC.SetViewTarget(Viewpoint);
    }
    if (Step==0 && Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!="1 0 1 1 1 4")
    {
        if (Level.TimeSeconds>20.) Finish("FAILED lighting startup");
        return;
    }
    if (Step==12) { Finish("complete"); return; }
    if ((Step%2)==0)
    {
        switch(Step/2)
        {
            case 0:
            case 3:
            case 4:
                PC.ConsoleCommand("STAT FPS"); break;
            case 1:
                if (PC.ConsoleCommand("VULKANMENU APPLY 3 1 2 1 1 1 4")!="VKM3 OK")
                { Finish("FAILED FG2"); return; }
                break;
            case 2:
                PC.ConsoleCommand("STAT FPOS"); break;
            case 5:
                if (PC.ConsoleCommand("VULKANMENU APPLY 3 1 0 1 1 1 4")!="VKM3 OK")
                { Finish("FAILED native"); return; }
                break;
        }
        Next=Level.TimeSeconds+1.6;
    }
    else
    {
        Info=PC.ConsoleCommand("VULKANMENU FPS");
        Log("Rates_TEST shot" @ Step @ "[" $ Info $ "]" @ PC.ConsoleCommand("VULKANMENU STATUS 3"));
        PC.ConsoleCommand("SHOT");
        Next=Level.TimeSeconds+0.35;
    }
    ++Step;
}
