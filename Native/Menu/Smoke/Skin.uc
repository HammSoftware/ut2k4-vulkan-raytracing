// Isolated first-person bathroom mirror check. Compiled as HammRoute.Paydor.
class Paydor extends Mutator;

var PlayerController PC;
var int Step;
var float Next;
var string Label;
var Eye Side;

function Finish(string Reason)
{
    Log("SKIN_TEST" @ Reason);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function bool Hat(Pawn P)
{
    local string TeamSuffix;
    if (PC.PlayerReplicationInfo==None || PC.PlayerReplicationInfo.Team==None ||
        P.Skins.Length<2) return false;
    TeamSuffix="_"$PC.PlayerReplicationInfo.Team.TeamIndex;
    return (PC.PlayerReplicationInfo.CharacterName ~= "Paydor mit Hut") &&
           (string(P.Mesh) ~= "LanDudes.PDTerroristenpeter") &&
           (string(P.Skins[0]) ~= ("LanDudes.TerroristenpeterSkin"$TeamSuffix)) &&
           (string(P.Skins[1]) ~= ("LanDudes.TerroristenpeterFace"$TeamSuffix));
}

function Tick(float DT)
{
    local Pawn P;
    local Weapon Rifle;
    local vector Pos;
    local rotator Aim;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6 || Level.TimeSeconds<Next) return;
    if (PC==None)
    {
        PC=Level.GetLocalPlayerController();
        if (PC==None) return;
        if (!(string(Level.Outer.Name) ~= "CTF-Paydor-Alpha-2")) { Finish("FAILED map"); return; }
        if (!Level.Game.GameReplicationInfo.bMatchHasBegun) Level.Game.StartMatch();
        if (!PC.bTogglescreenshotmodeOn) PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        PC.SetFOV(90);
    }
    if (Step==0 && Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!="1 0 1 1 1 4")
    {
        if (Level.TimeSeconds>20.) Finish("FAILED lighting startup");
        return;
    }
    if (Step==8) { Finish("complete"); return; }
    P=PC.Pawn;
    if (P==None) { if (Level.TimeSeconds>8.) Finish("FAILED pawn"); return; }
    if ((Step%2)==0)
    {
        // The visible plane is at X=2208.68. Use the local pawn for
        // first-person capture, then inspect the grip from the other side.
        Aim=rot(0,32768,0);
        switch (Step)
        {
            case 0:
                Label="Front"; Pos=vect(2288,-516,216);
                P.DeactivateSpawnProtection();
                P.GiveWeapon("UTClassic.ClassicSniperRifle");
                Rifle=Weapon(P.FindInventoryType(class<Weapon>(DynamicLoadObject("UTClassic.ClassicSniperRifle",class'Class'))));
                if (Rifle==None) { Finish("FAILED rifle"); return; }
                P.PendingWeapon=None;
                if (P.Weapon!=None && P.Weapon!=Rifle) P.Weapon.DetachFromPawn(P);
                P.Weapon=Rifle;
                Rifle.Instigator=P;
                if (Rifle.ThirdPersonActor==None) Rifle.AttachToPawn(P);
                Rifle.BringUp();
                break;
            case 2: Label="Close"; Pos=vect(2240,-516,216); break;
            case 6: Label="Grip"; Pos=vect(2252,-508,216); Aim=rot(0,25836,0); break;
            case 4: Label="Angle"; Pos=vect(2248,-532,216); Aim=rot(0,30208,0); break;
        }
        if (!P.SetLocation(Pos)) { Finish("FAILED position" @ Label); return; }
        P.bHidden=False;
        P.Velocity=vect(0,0,0);
        P.SetRotation(Aim);
        PC.SetRotation(Aim);
        if (Step==6)
        {
            Side=Spawn(class'Eye',,,vect(2246,-553,245));
            if (Side==None) { Finish("FAILED side camera"); return; }
            Side.SetRotation(rotator(vect(2180,-497,237)-Side.Location));
            PC.SetViewTarget(Side);
        }
        else PC.SetViewTarget(P);
        Next=Level.TimeSeconds+1.;
    }
    else
    {
        if (!Hat(P))
        {
            if (P.Skins.Length>=2) Log("SKIN_TEST skins" @ P.Skins[0] @ P.Skins[1]);
            Finish("FAILED model" @ P.Mesh);
            return;
        }
        if ((PC.ViewTarget!=P && PC.ViewTarget!=Side) || P.bHidden || PC.bBehindView ||
            Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!="1 0 1 1 1 4")
        { Finish("FAILED view or lighting" @ Label @ PC.ViewTarget @ P.bHidden @ PC.bBehindView @ PC.ConsoleCommand("VULKANMENU STATUS 3")); return; }
        Log("SKIN_TEST shot" @ Label @ P.Mesh @ P.Skins[0] @ P.Skins[1] @
            P.Location @ (P.Location+P.EyePosition()) @ PC.Rotation);
        PC.ConsoleCommand("SHOT");
        Next=Level.TimeSeconds+0.4;
    }
    ++Step;
}
