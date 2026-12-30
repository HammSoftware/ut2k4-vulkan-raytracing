// Only copied to the private offline package as Stills.uc.
class Stills extends Mutator;

var PlayerController PC;
var Pawn Shooter;
var Weapon Gun;
var RocketProj Rocket;
var ShadowProjector FloorShadow;
var Eye Mount;
var float NextAction, RocketTime;
var int Step, RifleRounds;

function Finish(string Result)
{
    Log("FX_TEST" @ Result);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function Capture(string Label)
{
    Log("FX_TEST shot" @ Label @ Level.TimeSeconds @ Shooter.Location @ PC.Rotation @ "drop" @ Level.bDropDetail);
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
    PC.SetRotation(rot(0,0,0));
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
    Wall = Gun.Trace(H,N,Pos+vect(1024,0,0),Pos,true);
    Log("FX_TEST aim" @ Gun @ Wall @ H @ N);
    return Wall != None && Abs(H.X-3072) < 1;
}

function Tick(float DT)
{
    local LinkBeamEffect Beam;
    local RocketFire FireMode;
    local RocketProj R;
    if (Level.NetMode!=NM_Standalone || !(string(Level.Outer.Name) ~= "DM-VulkanLab")) return;
    if (Level.TimeSeconds<1.6 || Level.TimeSeconds<NextAction) return;
    if (PC == None) PC = Level.GetLocalPlayerController();
    if (PC == None) return;
    if (Step==0)
    {
        Level.Game.StartMatch();
        Log("FX_TEST version" @ PC.ConsoleCommand("VULKANVERSION"));
        Log("FX_TEST status" @ PC.ConsoleCommand("VULKANMENU STATUS 1"));
        Log("FX_TEST decals" @ PC.ConsoleCommand("get WinDrv.WindowsClient Decals") @ "projectors" @ PC.ConsoleCommand("get WinDrv.WindowsClient Projectors"));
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
            if (!Equip(class'LinkGun',vect(2672,-115,158))) { Finish("FAILED link"); return; }
            NextAction = Level.TimeSeconds + 1.0;
            break;
        case 2:
            Capture("LinkBefore");
            break;
        case 3:
            PC.bAltFire = 1;
            if (!Gun.StartFire(1)) { Finish("FAILED alt fire"); return; }
            Gun.GetFireMode(1).ModeDoFire();
            break;
        case 4:
        case 5:
            Beam = LinkFire(Gun.GetFireMode(1)).Beam;
            Log("FX_TEST live" @ Shooter.Weapon @ Gun.Instigator @ PC.bAltFire @ Gun.GetFireMode(1).bIsFiring @ LinkFire(Gun.GetFireMode(1)).UpTime @ Beam);
            if (Beam==None || !Beam.bHitSomething) { Finish("FAILED beam"); return; }
            Log("FX_TEST beam" @ Beam @ Beam.StartEffect @ Beam.EndEffect);
            Log("FX_TEST material" @ Beam.Skins[0] @ "last" @ Beam.LastRenderTime @ "hidden" @ Beam.bHidden @ "child count" @ Beam.NumChildren @ "drop" @ Level.bDropDetail);
            Capture("LinkBeam" $ (Step-3));
            break;
        case 6:
            PC.bAltFire = 0;
            Gun.StopFire(1);
            if (!Equip(class'RocketLauncher',vect(2672,115,158))) { Finish("FAILED launcher"); return; }
            NextAction = Level.TimeSeconds + 1.25;
            break;
        case 7:
            Capture("RocketBefore");
            break;
        case 8:
            FireMode = RocketFire(Gun.GetFireMode(0));
            if (FireMode==None || !FireMode.AllowFire()) { Finish("FAILED primary"); return; }
            FireMode.ModeDoFire();
            foreach DynamicActors(class'RocketProj',R)
                if (R.Instigator==Shooter) Rocket=R;
            if (Rocket==None) { Finish("FAILED projectile"); return; }
            Log("FX_TEST rocket" @ Rocket @ Rocket.Location @ Rocket.Velocity @ Rocket.ExplosionDecal @ Level.DecalStayScale);
            RocketTime = Level.TimeSeconds;
            NextAction = RocketTime + 0.25;
            break;
        case 9:
            if (Rocket!=None && !Rocket.bDeleteMe)
            {
                if (Level.TimeSeconds-RocketTime > 1.0) Finish("FAILED impact");
                NextAction = Level.TimeSeconds;
                return;
            }
            NextAction = Level.TimeSeconds + 0.06;
            break;
        case 10:
            Capture("Impact");
            NextAction = Level.TimeSeconds + 1.55;
            break;
        case 11:
            Capture("Decal");
            break;
        case 12:
            if (!Equip(class'AssaultRifle',vect(2672,-115,158))) { Finish("FAILED rifle"); return; }
            PC.myHUD.bHideHUD = false;
            PC.myHUD.bCrosshairShow = true;
            HudBase(PC.myHUD).bUseCustomWeaponCrosshairs = true;
            Gun.CustomCrosshair = 11;
            Gun.CustomCrosshairColor = class'Canvas'.Static.MakeColor(255,255,255);
            Gun.CustomCrosshairScale = 0.6667;
            Gun.CustomCrosshairTextureName = "Crosshairs.HUD.Crosshair_Cross5";
            Gun.CustomCrosshairTexture = None;
            NextAction = Level.TimeSeconds + 1.25;
            break;
        case 13:
            Log("FX_TEST HUD" @ Gun @ Gun.CustomCrosshairTexture @ Gun.CustomCrosshairScale);
            Capture("RifleHUD");
            break;
        case 14:
            PC.myHUD.bHideHUD = true;
            PC.myHUD.bCrosshairShow = false;
            break;
        case 15:
            Capture("RifleBefore");
            break;
        case 16:
            // Stock impact effects can skip or shorten a single decal.
            // Fire a short burst before measuring the wall.
            Gun.GetFireMode(0).ModeDoFire();
            ++RifleRounds;
            if (RifleRounds < 3) return;
            NextAction = Level.TimeSeconds + 0.75;
            break;
        case 17:
            Capture("RifleAfter");
            break;
        case 18:
            // End the firing test before using the pawn as the caster.
            Gun.DetachFromPawn(Shooter);
            Mount=Spawn(class'Eye',,,vect(2590,0,215));
            if (Mount==None || !Shooter.SetLocation(vect(2820,0,51))) {Finish("FAILED shadow setup"); return;}
            Shooter.SetPhysics(PHYS_Falling);
            Mount.SetRotation(rot(-6196,0,0));
            PC.SetViewTarget(Mount);
            FloorShadow=Spawn(class'ShadowProjector',Shooter,,Shooter.Location);
            if (FloorShadow==None) {Finish("FAILED projector"); return;}
            FloorShadow.ShadowActor=Shooter;
            FloorShadow.LightDirection=vect(-0.74,0.56,0.65);
            FloorShadow.LightDistance=240;
            FloorShadow.MaxTraceDistance=180;
            FloorShadow.CullDistance=1600;
            FloorShadow.bBlobShadow=False;
            FloorShadow.InitShadow();
            NextAction = Level.TimeSeconds + 0.8;
            break;
        case 19:
            Capture("Shadow");
            NextAction = Level.TimeSeconds + 2.0;
            break;
        case 20:
            Finish("END");
            return;
    }
    ++Step;
}
