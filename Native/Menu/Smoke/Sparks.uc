// Only copied to the private offline package as Paydor.uc.
class Paydor extends Mutator;

var Eye Mount;

var PlayerController PC;
var Pawn Shooter;
var Weapon Gun;
var float NextAction;
var int Step;

function Finish(string Result)
{
    Log("SPARKS_TEST" @ Result);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function Capture(string Label)
{
    Log("SPARKS_TEST shot" @ Label @ Level.TimeSeconds @ Shooter.Location @ PC.Rotation @ "drop" @ Level.bDropDetail);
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
    PC.SetRotation(rot(-1950,0,0));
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
    Log("SPARKS_TEST aim" @ Gun @ Wall @ H @ N);
    return true;
}

function Look(vector P, vector Target)
{
    if (Mount==None) Mount=Spawn(class'Eye',,,P);
    if (Mount==None || !Mount.SetLocation(P)) { Finish("FAILED camera"); return; }
    Mount.SetRotation(rotator(Target-P));
    PC.SetViewTarget(Mount);
    NextAction=Level.TimeSeconds+0.65;
}

function Tick(float DT)
{
    local vector Pos;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6 || Level.TimeSeconds<NextAction) return;
    if (PC==None) PC=Level.GetLocalPlayerController();
    if (PC==None) return;
    if (string(Level.Outer.Name) ~= "CTF-Paydor-Alpha-2")
    {
        Disable('Tick');
        PC.ConsoleCommand("open DM-VulkanLab?Game=XGame.xDeathMatch?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False");
        return;
    }
    if (Step==0)
    {
        if (!Level.Game.GameReplicationInfo.bMatchHasBegun) Level.Game.StartMatch();
        Log("SPARKS_TEST status" @ PC.ConsoleCommand("VULKANMENU STATUS 3"));
        Step=1;
        return;
    }
    if (PC.Pawn==None)
    {
        if (Level.TimeSeconds>7) Finish("FAILED no pawn");
        return;
    }
    Pos=vect(-2400,0,100);
    NextAction=Level.TimeSeconds+1.05;
    switch(Step)
    {
        case 1:
            Shooter=PC.Pawn;
            Shooter.DeactivateSpawnProtection();
            Shooter.BaseEyeHeight=38;
            Shooter.EyeHeight=38;
            Shooter.SetPhysics(PHYS_Flying);
            PC.myHUD.bHideHUD=true;
            PC.myHUD.bCrosshairShow=false;
            PC.SetViewTarget(Shooter);
            if(!Equip(class'SniperRifle',Pos)) {Finish("FAILED lightning");return;}
            break;
        case 2: Capture("Lightning");break;
        case 3:
            Level.Game.SetGameSpeed(0.25);
            Gun.GetFireMode(0).ModeDoFire();
            NextAction=Level.TimeSeconds+0.045;break;
        case 4: Capture("Bolt");Level.Game.SetGameSpeed(1.0);break;
        case 5: if(!Equip(class'ShieldGun',Pos)) {Finish("FAILED shield");return;}break;
        case 6: Capture("Shield");break;
        case 7:
            PC.bAltFire=1;
            if(!Gun.StartFire(1)) {Finish("FAILED shield alt");return;}
            NextAction=Level.TimeSeconds+0.6;break;
        case 8: Capture("ShieldActive");break;
        case 9:
            PC.bAltFire=0;
            Gun.StopFire(1);
            if(!Equip(class'BioRifle',Pos)) {Finish("FAILED bio");return;}break;
        case 10: Capture("Bio");break;
        case 11:
            PC.bAltFire=1;
            if(!Gun.StartFire(1)) {Finish("FAILED charge");return;}
            NextAction=Level.TimeSeconds+1.4;break;
        case 12: Capture("Charged");break;
        case 13: PC.bAltFire=0;Gun.StopFire(1);NextAction=Level.TimeSeconds+0.12;break;
        case 14: Capture("Flying");break;
        case 15: if(!Equip(class'ShockRifle',Pos)) {Finish("FAILED shock");return;}break;
        case 16: Capture("Shock");break;
        case 17: PC.ConsoleCommand("BEHINDVIEW 1");break;
        case 18: Capture("Third");break;
        case 19:
            PC.ConsoleCommand("BEHINDVIEW 0");
            Shooter.bHidden=true;
            Look(vect(-1496,416,102),vect(-1344,500,46));break;
        case 20: Capture("BioPickup");break;
        case 21: Look(vect(-2904,720,102),vect(-2752,804,46));break;
        case 22: Capture("ShieldPickup");break;
        case 23: Look(vect(552,416,102),vect(704,500,46));break;
        case 24: Capture("ShockPickup");break;
        case 25: Look(vect(1192,416,102),vect(1344,500,46));break;
        case 26: Capture("RocketPickup");break;
        case 27: Look(vect(-1454,636,78),vect(-1344,636,21));break;
        case 28: Capture("Ammo");break;
        case 29: Look(vect(-1454,636,78),vect(-1344,732,21));break;
        case 30: Capture("Edge");break;
        case 31: Look(vect(-1454,636,78),vect(-1344,808,21));break;
        case 32: Capture("Outside");break;
        case 33: Look(vect(-1454,636,78),vect(-1344,890,21));break;
        case 34: Capture("Offscreen");break;
        case 35: Finish("complete");return;
    }
    ++Step;
}
