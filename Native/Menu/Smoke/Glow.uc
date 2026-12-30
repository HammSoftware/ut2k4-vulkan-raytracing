// Only copied to the private offline package as Paydor.uc.
class Paydor extends Mutator;

const HeldOnly=False;

var PlayerController PC;
var Pawn Shooter;
var Weapon Gun;
var float NextAction;
var int Step;

function Finish(string Result)
{
    Log("GLOW_TEST" @ Result);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function Capture(string Label)
{
    Log("GLOW_TEST shot" @ Label @ Level.TimeSeconds @ Shooter.Location @ PC.Rotation @ "drop" @ Level.bDropDetail);
    PC.ConsoleCommand("SHOT");
    // At 4K a PNG may still be encoding when another capture is requested.
    NextAction = Level.TimeSeconds + 0.6;
}

function bool Equip(class<Weapon> Type, vector Pos)
{
    local Actor Wall;
    local vector H, N;
    Shooter.GiveWeapon(string(Type));
    Gun = Weapon(Shooter.FindInventoryType(Type));
    if (Gun == None || !Shooter.SetLocation(Pos)) return false;
    Shooter.Velocity = vect(0,0,0);
    Shooter.Acceleration = vect(0,0,0);
    Shooter.SetRotation(rot(0,0,0));
    PC.SetRotation(rot(-7650,0,0));
    PC.SetFOV(90);
    Shooter.PendingWeapon = None;
    if (Shooter.Weapon != None && Shooter.Weapon != Gun)
        Shooter.Weapon.DetachFromPawn(Shooter);
    Shooter.Weapon = Gun;
    Gun.Instigator = Shooter;
    if (Gun.ThirdPersonActor == None)
        Gun.AttachToPawn(Shooter);
    Gun.BringUp();
    Pos.Z += Shooter.BaseEyeHeight;
    Wall = Gun.Trace(H,N,Pos+vector(PC.Rotation)*1024,Pos,true);
    Log("GLOW_TEST aim" @ Gun @ Wall @ H @ N);
    return Wall != None;
}

function Tick(float DT)
{
    if (Level.NetMode!=NM_Standalone || !(string(Level.Outer.Name) ~= "CTF-Paydor-Alpha-2")) return;
    if (Level.TimeSeconds<1.6 || Level.TimeSeconds<NextAction) return;
    if (PC == None) PC = Level.GetLocalPlayerController();
    if (PC == None) return;
    if (Step==0)
    {
        Level.Game.StartMatch();
        Log("GLOW_TEST version" @ PC.ConsoleCommand("VULKANVERSION"));
        Log("GLOW_TEST status" @ PC.ConsoleCommand("VULKANMENU STATUS 1"));
        Log("GLOW_TEST decals" @ PC.ConsoleCommand("get WinDrv.WindowsClient Decals") @ "projectors" @ PC.ConsoleCommand("get WinDrv.WindowsClient Projectors"));
        Step = 1;
        return;
    }
    if (PC.Pawn == None)
    {
        if (Level.TimeSeconds>7) Finish("FAILED no pawn");
        return;
    }
    NextAction = Level.TimeSeconds + 0.18;
    switch (Step)
    {
        case 1:
            Shooter = PC.Pawn;
            Shooter.DeactivateSpawnProtection();
            Shooter.BaseEyeHeight = 38;
            Shooter.EyeHeight = 38;
            Shooter.SetPhysics(PHYS_Flying);
            PC.myHUD.bHideHUD = true;
            PC.myHUD.bCrosshairShow = false;
            PC.SetViewTarget(Shooter);
            if (HeldOnly) { Step=7; return; }
            if (!Equip(class'LinkGun',vect(-2290,1200,240))) { Finish("FAILED link"); return; }
            NextAction = Level.TimeSeconds + 1.0;
            break;
        case 2: Capture("Link");break;
        case 3: Gun.GetFireMode(0).ModeDoFire();NextAction=Level.TimeSeconds+0.07;break;
        case 4: Capture("Plasma");break;
        case 5:
            PC.bAltFire=1;
            if(!Gun.StartFire(1)) { Finish("FAILED link");return; }
            Gun.GetFireMode(1).ModeDoFire();
            break;
        case 6:
            if(LinkFire(Gun.GetFireMode(1)).Beam==None){Finish("FAILED beam");return;}
            Capture("Beam");break;
        case 7:
            PC.bAltFire=0;
            if (Gun!=None) Gun.StopFire(1);
            if(!Equip(class'BioRifle',vect(-2290,1050,240))) {Finish("FAILED bio");return;}
            NextAction=Level.TimeSeconds+1.1;break;
        case 8: Capture("Bio");break;
        case 9:
            PC.bAltFire=1;
            if(!Gun.StartFire(1)) {Finish("FAILED charge");return;}
            NextAction=Level.TimeSeconds+1.4;break;
        case 10: Capture("Charged");break;
        case 11:
            PC.SetRotation(rot(-7650,0,0));
            PC.bAltFire=0;Gun.StopFire(1);NextAction=Level.TimeSeconds+0.12;break;
        case 12: Capture("Flying");break;
        case 13:
            Capture("Blob");
            if (HeldOnly) { Step=20; return; }
            NextAction=Level.TimeSeconds+4.0;break;
        case 14: Capture("Mark");break;
        case 15:
            if(!Equip(class'ShieldGun',vect(-2290,1200,180))) {Finish("FAILED shield");return;}
            NextAction=Level.TimeSeconds+1.0;break;
        case 16: Capture("Shield");break;
        case 17:
            PC.bAltFire=1;
            if(!Gun.StartFire(1)) {Finish("FAILED shield alt");return;}
            NextAction=Level.TimeSeconds+0.6;break;
        case 18: Capture("ShieldActive");break;
        case 19: Finish("complete");return;
        case 20:
            if(!Equip(class'RocketLauncher',vect(-2290,1200,240))) {Finish("FAILED rockets");return;}
            NextAction=Level.TimeSeconds+1.1;break;
        case 21: Capture("Rockets");break;
        case 22:
            if(!Equip(class'SniperRifle',vect(-2290,1200,240))) {Finish("FAILED lightning");return;}
            NextAction=Level.TimeSeconds+1.1;break;
        case 23: Capture("Lightning");break;
        case 24:
            PC.SetRotation(rot(-1500,32768,0));
            NextAction=Level.TimeSeconds+0.9;break;
        case 25: Capture("LightningTurn");break;
        case 26: Finish("complete");return;
    }
    ++Step;
}
