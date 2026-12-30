// Test only on an isolated copy with test_menu.ps1 -SceneCheck Contact.
class Paydor extends Mutator;
var PlayerController PC;
var Eye Viewpoint;
var int Step;
var float Next;

// Verify the dynamic contact sheet disappears with each pot. A direct
// trace avoids unrelated changes to ammunition, pickups or level geometry.
function bool CheckPots()
{
    local Actor Pot, Hit;
    local vector Point, Axis, Start, End;
    local int Found;
    foreach AllActors(class'Actor', Pot)
    {
        if (!Pot.IsA('Bruchobjekt') || Pot.GetPropertyText("Art")!="2") continue;
        Start=Pot.Location+vect(0,20,6);
        End=Pot.Location+vect(0,-20,6);
        Hit=PC.Trace(Point,Axis,End,Start,true);
        Log("CONTACT_TEST pot" @ Pot @ Pot.Location @ Hit @ Pot.GetPropertyText("Kontakt"));
        if (Hit!=Pot || !Pot.bProjTarget || Pot.bHidden || Pot.GetPropertyText("Kontakt")=="None") return false;
        Pot.TakeDamage(1,None,Point,vect(0,-1,0),class'DamageType');
        Hit=PC.Trace(Point,Axis,End,Start,true);
        Log("CONTACT_TEST broken" @ Pot @ Hit @ Pot.GetPropertyText("AnzahlEffekte") @ Pot.GetPropertyText("Kontakt"));
        if (Hit==Pot || !Pot.bHidden || Pot.bCollideActors || Pot.bProjTarget ||
            Pot.GetPropertyText("AnzahlEffekte")!="3" || Pot.GetPropertyText("Kontakt")!="None") return false;
        ++Found;
    }
    return Found==4;
}

function Finish(string Reason)
{
    Log("CONTACT_TEST" @ Reason);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function Tick(float DT)
{
    local string Mode;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6 || Level.TimeSeconds<Next) return;
    if (PC==None)
    {
        PC=Level.GetLocalPlayerController();
        if (PC==None) return;
        if (!Level.Game.GameReplicationInfo.bMatchHasBegun) Level.Game.StartMatch();
        if (!PC.bTogglescreenshotmodeOn) PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        PC.SetFOV(90);
        Viewpoint=Spawn(class'Eye',,,vect(1920,-1230,275));
        if (Viewpoint==None) { Finish("FAILED camera"); return; }
        Viewpoint.SetRotation(rotator(vect(1737,-1405,169)-Viewpoint.Location));
        PC.SetViewTarget(Viewpoint);
    }
    if (PC.Pawn!=None) PC.Pawn.bHidden=True;
    if (Step==10)
    {
        if (!CheckPots()) Finish("FAILED pots");
        else Finish("complete");
        return;
    }
    switch(Step/2)
    {
        case 0: Mode="1 1 1"; break;
        case 1: Mode="1 0 0"; break;
        case 2: Mode="0 1 0"; break;
        case 3: Mode="0 0 1"; break;
        default: Mode="0 0 0"; break;
    }
    if ((Step%2)==0)
    {
        if (PC.ConsoleCommand("VULKANMENU APPLY 3 1 0 "$Mode$" 4")!="VKM3 OK")
        { Finish("FAILED settings"); return; }
        Next=Level.TimeSeconds+0.9;
    }
    else
    {
        if (PC.ViewTarget!=Viewpoint || Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!=("1 0 "$Mode$" 4"))
        { Finish("FAILED view"); return; }
        Log("CONTACT_TEST shot" @ Mode);
        PC.ConsoleCommand("SHOT");
        Next=Level.TimeSeconds+0.25;
    }
    ++Step;
}
