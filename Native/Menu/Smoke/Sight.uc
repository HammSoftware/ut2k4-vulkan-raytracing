// Standalone first-person FG2 sequence, compiled as HammRoute.Paydor.
class Paydor extends Mutator;

var PlayerController PC;
var Weapon Rifle;
var bool Applied;
var float Next, Phase;
var int Shot;

function Finish(string Reason)
{
    Log("SIGHT_TEST" @ Reason);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function bool Equip(Pawn P)
{
    local class<Weapon> Type;
    Type=class<Weapon>(DynamicLoadObject("UTClassic.ClassicSniperRifle",class'Class'));
    if (Type==None || PC.myHUD==None) return false;
    P.DeactivateSpawnProtection();
    P.SetPhysics(PHYS_Flying);
    P.Velocity=vect(0,0,0);
    if (!P.SetLocation(vect(2048,-1190,70))) return false;
    PC.myHUD.bHideHUD=true;
    PC.myHUD.bCrosshairShow=false;
    PC.SetFOV(90);
    P.bHidden=false;
    P.SetRotation(rot(286,-16384,0));
    PC.SetRotation(rot(286,-16384,0));
    PC.SetViewTarget(P);
    P.GiveWeapon(string(Type));
    Rifle=Weapon(P.FindInventoryType(Type));
    if (Rifle==None) return false;
    P.PendingWeapon=None;
    if (P.Weapon!=None && P.Weapon!=Rifle) P.Weapon.DetachFromPawn(P);
    P.Weapon=Rifle;
    Rifle.Instigator=P;
    if (Rifle.ThirdPersonActor==None) Rifle.AttachToPawn(P);
    Rifle.BringUp();
    return true;
}

function Tick(float DT)
{
    local Pawn P;
    local string Status, Resolution;
    local rotator Aim;
    local vector Pos;
    local float Offset;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6 || Level.TimeSeconds<Next) return;
    if (PC==None)
    {
        PC=Level.GetLocalPlayerController();
        if (PC==None) return;
        if (string(Level.Outer.Name) ~= "CTF-Paydor-Alpha-2")
        {
            Disable('Tick');
            PC.ConsoleCommand("open DM-VulkanLab?Game=XGame.xDeathMatch?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False");
            return;
        }
        if (!(string(Level.Outer.Name) ~= "DM-VulkanLab")) { Finish("FAILED map"); return; }
        if (!Level.Game.GameReplicationInfo.bMatchHasBegun) Level.Game.StartMatch();
    }
    if (Level.TimeSeconds>35.) { Finish("FAILED timeout" @ Shot); return; }
    if (Shot==10) { Finish("complete"); return; }
    P=PC.Pawn;
    if (!Applied)
    {
        if (P==None) return;
        if (PC.ConsoleCommand("VULKANMENU APPLY 3 1 2 1 1 1 4")!="VKM3 OK")
        { Finish("FAILED FG2"); return; }
        Applied=true;
        Next=Level.TimeSeconds+1.6;
        return;
    }
    if (Rifle==None)
    {
        if (P==None || Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!="1 2 1 1 1 4") return;
        if (!Equip(P)) { Finish("FAILED classic sniper"); return; }
        Next=Level.TimeSeconds+1.25;
        return;
    }
    if (P==None || P.Weapon!=Rifle || PC.ViewTarget!=P || PC.bBehindView)
    { Finish("FAILED first person" @ Shot); return; }

    // Follow the colour chart at the far end of 04 RANGE.
    // Keep the pawn and weapon moving between captures. Limit the effect
    // of a slow screenshot write on the next angular step.
    if (Shot>0 && Phase<1.)
    {
        Phase=FMin(1.,Phase+FMin(DT,0.055)/1.8);
        Offset=Sin(6.2831853*Phase);
        Pos=vect(2048,-1190,70)+Offset*vect(58,0,0);
        P.Move(Pos-P.Location);
        if (VSize(P.Location-Pos)>1.) { Finish("FAILED strafe" @ P.Location); return; }
        Aim=rot(286,-16384,0);
        Aim.Yaw+=int(650.*Offset);
        Aim.Pitch-=int(36.*Offset);
        P.SetRotation(Aim);
        PC.SetRotation(Aim);
        if (Phase>=1.) { Next=Level.TimeSeconds+0.6; return; }
        if (Phase<(Shot-0.5)/8.) return;
    }
    Status=PC.ConsoleCommand("VULKANMENU STATUS 3");
    Resolution=PC.ConsoleCommand("GETCURRENTRES");
    if (Right(Status,11)!="1 2 1 1 1 4" || !(Resolution ~= "1920x1200"))
    { Finish("FAILED profile" @ Status @ Resolution); return; }
    ++Shot;
    Log("SIGHT_TEST shot" @ Shot @ P.Location @ PC.Rotation @ Level.TimeSeconds @ Resolution @ Status);
    PC.ConsoleCommand("SHOT");
    if (Shot==10) Next=Level.TimeSeconds+0.45;
}
