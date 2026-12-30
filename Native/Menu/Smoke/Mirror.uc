// SPDX-License-Identifier: MPL-2.0
// The isolated smoke test compiles this file as HammRoute.Stills.
class Stills extends Mutator;

var PlayerController PC;
var Eye Mount;
var LinkProjectile Bolt;
var Weapon Gun;
var RocketProj Rocket;
var float LaunchTime, ImpactTime;
var float NextBullet;
var int Bullets;
var string SavedModes;
var int Shot, Frames;
var float Hold;

function PostBeginPlay()
{
    Super.PostBeginPlay();
    Disable('Tick');
    if (Level.NetMode == NM_Standalone && string(Level.Outer.Name) ~= "DM-VulkanLab")
        Enable('Tick');
}

function Finish(string Result)
{
    if (SavedModes != "")
        PC.ConsoleCommand("VULKANMENU APPLY 2" @ SavedModes);
    Log("MIRROR_TEST" @ Result);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function bool Equip(class<Weapon> Type, vector Pos, rotator Aim)
{
    local Pawn Shooter;
    Shooter = PC.Pawn;
    if (Shooter == None || !Shooter.SetLocation(Pos)) return false;
    Shooter.bHidden = False;
    Shooter.SetPhysics(PHYS_Flying);
    Shooter.Velocity = vect(0,0,0);
    Shooter.Acceleration = vect(0,0,0);
    Shooter.SetRotation(Aim);
    PC.SetRotation(Aim);
    Shooter.GiveWeapon(string(Type));
    Gun = Weapon(Shooter.FindInventoryType(Type));
    if (Gun == None) return false;
    Shooter.PendingWeapon = None;
    if (Shooter.Weapon != None && Shooter.Weapon != Gun)
        Shooter.Weapon.DetachFromPawn(Shooter);
    Shooter.Weapon = Gun;
    Gun.Instigator = Shooter;
    if (Gun.ThirdPersonActor == None)
        Gun.AttachToPawn(Shooter);
    Gun.BringUp();
    return true;
}

function SetPose()
{
    local vector A,B;
    local xPawn Body;
    local RocketProj R;
    local Actor Wall;
    local vector H,N;
    local string StateLine, Modes;
    switch (Shot)
    {
        // The posts and test chart are completely behind each of these
        // viewpoints. Keep the angles constant to measure their parallax.
        case 0: A=vect(0,1540,294); break;
        case 1: A=vect(-144,1540,294); break;
        case 2: A=vect(144,1540,294); break;
        case 3: A=vect(0,1720,294); break;
        // Original benchmark viewpoint, followed by two oblique views.
        case 4: A=vect(0,707.5,166); B=vect(0,1780,225); break;
        case 5: A=vect(-405,991,262); B=vect(0,1780,294); break;
        case 6: A=vect(405,991,262); B=vect(0,1780,294); break;
        case 7: A=vect(123,1752,94); B=vect(92,1780,100); break;
        case 8:
        case 9:
            if (PC.Pawn == None || !PC.Pawn.SetLocation(vect(0,1620,70)))
            {
                Finish("FAILED pawn");
                return;
            }
            PC.Pawn.bHidden = False;
            PC.Pawn.SetRotation(rot(0,16384,0));
            PC.SetRotation(rot(0,16384,0));
            PC.SetViewTarget(PC.Pawn);
            return;
        case 10:
        case 11:
            PC.Pawn.bHidden = True;
            A=vect(-2351,-1390,148); B=vect(-2351,-1633,148); break;
        case 12:
            PC.Pawn.bHidden = False;
            PC.Pawn.SetLocation(vect(0,1718,70));
            PC.SetViewTarget(PC.Pawn);
            PC.SetRotation(rot(0,16384,0));
            return;
        case 13:
            PC.Pawn.bHidden = True;
            PC.Pawn.SetLocation(vect(380,1510,70));
            Body = Spawn(class'xPawn',,,vect(0,1550,70));
            if (Body == None)
            {
                Finish("FAILED ragdoll");
                return;
            }
            Body.Health = 0;
            Body.Died(None,class'Suicided',Body.Location);
            A=vect(170,1370,171); B=vect(0,1780,63); break;
        case 14:
        case 15:
            StateLine = PC.ConsoleCommand("VULKANMENU STATUS 2");
            Modes = Left(Right(StateLine,9),7) @ string(Shot-14);
            if (PC.ConsoleCommand("VULKANMENU APPLY 2" @ Modes) != "VKM2 OK"
                || Right(PC.ConsoleCommand("VULKANMENU STATUS 2"),9) != Modes)
            {
                Finish("FAILED reflections");
                return;
            }
            A=vect(0,1540,294); B=vect(0,1780,294); break;
        case 16:
        case 17:
            // Same camera as MirrorOn. The live bolt and its particle trail
            // cross the room behind it, above the posts and colour bars.
            if (Shot == 16)
            {
                Instigator = PC.Pawn;
                Bolt = Spawn(class'LinkProjectile',PC.Pawn,,vect(190,1330,426),rot(0,32768,0));
                if (Bolt == None)
                {
                    Finish("FAILED projectile");
                    return;
                }
                Bolt.Velocity = vect(-188,0,0);
                Bolt.Acceleration = vect(0,0,0);
                Bolt.LifeSpan = 6;
            }
            A=vect(0,1540,294); B=vect(0,1780,294); break;
        case 18:
            // Equip a real Link Gun. The shot travels along X entirely
            // behind the stationary eye, below the chart and rotor.
            if (Bolt != None) Bolt.Destroy();
            if (!Equip(class'LinkGun',vect(-208,1185,192),rot(0,0,0)))
                Finish("FAILED shooter");
            return;
        case 19:
            PC.bAltFire = 1;
            if (!Gun.StartFire(1)) { Finish("FAILED alt fire"); return; }
            Gun.GetFireMode(1).ModeDoFire();
            return;
        case 20:
            PC.bAltFire = 0;
            Gun.StopFire(1);
            PC.SetViewTarget(PC.Pawn);
            if (!Equip(class'RocketLauncher',vect(-85,1170,128),rot(0,16384,0)))
            {
                Finish("FAILED launcher");
                return;
            }
            A = PC.Pawn.Location;
            A.Z += PC.Pawn.BaseEyeHeight;
            Wall = Gun.Trace(H,N,A+vect(0,1024,0),A,true);
            Log("MIRROR_TEST aim" @ Gun @ Wall @ H @ N);
            if (Wall == None || Abs(H.Y-1780) > 4)
                Finish("FAILED aim");
            return;
        case 21:
            if (!Gun.GetFireMode(0).AllowFire()) { Finish("FAILED primary"); return; }
            Gun.GetFireMode(0).ModeDoFire();
            foreach DynamicActors(class'RocketProj',R)
                if (R.Instigator == PC.Pawn) Rocket = R;
            if (Rocket == None) { Finish("FAILED rocket"); return; }
            Log("MIRROR_TEST rocket" @ Rocket @ Rocket.Location @ Rocket.Velocity @ Rocket.ExplosionDecal @ "drop" @ Level.bDropDetail @ "stay" @ Level.DecalStayScale);
            LaunchTime = Level.TimeSeconds;
            return;
        case 22: return;
        case 23:
            // Fresh part of the panel, away from the previous rocket mark.
            if (!Equip(class'AssaultRifle',vect(115,1410,164),rot(0,16384,0)))
                Finish("FAILED rifle");
            return;
        case 24:
            NextBullet = Level.TimeSeconds;
            return;
        case 25:
        case 26:
            // Reuse pose 10. Disable GI and keep reflections constant.
            if (Shot == 25)
                SavedModes = Right(PC.ConsoleCommand("VULKANMENU STATUS 2"),9);
            // VKM2 order is SR, frame generation, RTGI, RTAO, reflections.
            Modes = Left(SavedModes,3) @ "0" @ string(Shot-25) @ Right(SavedModes,1);
            if (PC.ConsoleCommand("VULKANMENU APPLY 2" @ Modes) != "VKM2 OK"
                || Right(PC.ConsoleCommand("VULKANMENU STATUS 2"),9) != Modes)
            {
                Finish("FAILED AO toggle");
                return;
            }
            Log("MIRROR_TEST AO" @ Modes);
            PC.Pawn.bHidden = True;
            A=vect(-2351,-1390,148); B=vect(-2351,-1633,148); break;
        case 27:
            // The body and shield are behind the eye. A foreground weapon
            // overlay cannot produce a positive result in this view.
            if (!Equip(class'ShieldGun',vect(208,1510,244),rot(0,16384,0)))
            {
                Finish("FAILED shield equip");
                return;
            }
            A=vect(208,1670,266); B=vect(208,1780,266); break;
        case 28:
            PC.bAltFire = 1;
            if (!Gun.StartFire(1)) { Finish("FAILED shield fire"); return; }
            Gun.GetFireMode(1).ModeDoFire();
            return;
        case 29:
            PC.SetViewTarget(PC.Pawn);
            PC.SetRotation(rot(0,16384,0));
            return;
        case 30:
        case 31:
            if (Shot == 30)
            {
                PC.bAltFire = 0;
                Gun.StopFire(1);
                PC.Pawn.bHidden = True;
            }
            // The right-hand block in Surface is JunkShiny2.
            Modes = Left(SavedModes,3) @ "0 0" @ string(Shot-30) @ "2";
            if (!ApplyLighting("metal",Modes)) return;
            A=vect(-1543,-1390,148); B=vect(-1543,-1633,148); break;
        case 32:
        case 33:
            // The two-colour alcove is static. Isolate indirect light.
            Modes = Left(SavedModes,3) @ string(Shot-32) @ "0 0 2";
            if (!ApplyLighting("GI",Modes)) return;
            A=vect(-2048,1020,190); B=vect(-2048,1920,182); break;
        case 34:
        case 35:
            // The water reflects the vertical panel behind the two posts.
            // Higher bounce counts can reveal the chart in that second hit.
            Modes = Left(SavedModes,3) @ "0 0 1" @ string(1+3*(Shot-34));
            if (!ApplyLighting("bounces",Modes)) return;
            A=vect(-135,1005,149); B=vect(0,1420,30); break;
        case 36:
            // Same pose and reflection settings as SurfaceAOOff. Keep AO
            // disabled so changes beside the molten block are due to GI.
            Modes = Left(SavedModes,3) @ "1 0" @ Right(SavedModes,1) @ "2";
            if (!ApplyLighting("surfaceGI",Modes)) return;
            A=vect(-2351,-1390,148); B=vect(-2351,-1633,148); break;
        default: Finish("END" @ Shot); return;
    }
    if (Mount == None)
        Mount = Spawn(class'Eye',,,A);
    if (Mount == None || !Mount.SetLocation(A))
    {
        Finish("FAILED mount");
        return;
    }
    if (Shot < 4) Mount.SetRotation(rot(0,16384,0));
    else Mount.SetRotation(rotator(B-A));
    PC.SetViewTarget(Mount);
    PC.SetFOV(90);
}

function bool ApplyLighting(string TestName, string Modes)
{
    if (PC.ConsoleCommand("VULKANMENU APPLY 3" @ Modes) != "VKM3 OK"
        || Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11) != Modes)
    {
        Finish("FAILED" @ TestName @ Modes);
        return false;
    }
    Log("MIRROR_TEST" @ TestName @ Modes);
    return true;
}

function Tick(float DT)
{
    local LinkBeamEffect Beam;
    local Projector Mark;
    local Actor Wall;
    local ShieldAttachment Attachment;
    local ShieldEffect3rd Bubble;
    local vector A,H,N;
    if (Level.TimeSeconds < 1.6 || Level.TimeDilation <= 0.) return;
    // Let SHOT complete before changing the view or exiting the client.
    Hold -= DT / Level.TimeDilation;
    if (Hold > 0) return;
    if (PC == None)
    {
        PC = Level.GetLocalPlayerController();
        if (PC == None) return;
        Level.Game.StartMatch();
        PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        if (PC.Pawn != None) PC.Pawn.bHidden = True;
        Log("MIRROR_TEST status" @ PC.ConsoleCommand("VULKANMENU STATUS 1"));
    }
    if (Frames == 0) SetPose();
    ++Frames;
    if (Shot == 16 || Shot == 17)
    {
        if (Bolt == None || Bolt.bDeleteMe || Bolt.Location.Y >= Mount.Location.Y)
        {
            Finish("FAILED off-camera flight");
            return;
        }
        if (Bolt.Location.X > 116 - 232*(Shot-16)) return;
        Log("MIRROR_TEST projectile" @ Bolt @ Bolt.Location @ Bolt.Velocity @ Bolt.Trail);
    }
    else if (Shot == 21)
    {
        if (Level.TimeSeconds-LaunchTime > 2.0) { Finish("FAILED impact"); return; }
        if (Rocket != None && !Rocket.bDeleteMe)
        {
            Log("MIRROR_TEST trajectory" @ (Level.TimeSeconds-LaunchTime) @ Rocket.Location @ Rocket.Velocity @ "drop" @ Level.bDropDetail);
            return;
        }
        if (ImpactTime == 0.)
        {
            ImpactTime = Level.TimeSeconds;
            Log("MIRROR_TEST impact" @ (ImpactTime-LaunchTime) @ "drop" @ Level.bDropDetail);
            foreach DynamicActors(class'Projector',Mark)
                if (Mark.IsA('RocketMark'))
                    Log("MIRROR_TEST projector" @ Mark @ Mark.Location @ Mark.Rotation);
        }
        if (Level.TimeSeconds-ImpactTime < 0.06) return;
    }
    else if (Shot == 22)
    {
        if (Level.TimeSeconds-ImpactTime < 1.65) return;
    }
    else if (Shot == 24)
    {
        PC.SetRotation(rot(0,16384,0));
        if (Level.TimeSeconds < NextBullet) return;
        if (Bullets < 3)
        {
            A = PC.Pawn.Location;
            A.Z += PC.Pawn.BaseEyeHeight;
            Wall = Gun.Trace(H,N,A+vect(0,1024,0),A,true);
            if (Wall == None || Abs(H.Y-1780) > 4 || !Gun.GetFireMode(0).AllowFire())
            {
                Finish("FAILED rifle aim");
                return;
            }
            Gun.GetFireMode(0).ModeDoFire();
            ++Bullets;
            Log("MIRROR_TEST bullet" @ Bullets @ Gun @ "aim" @ Wall @ H @ N @ "drop" @ Level.bDropDetail);
            NextBullet = Level.TimeSeconds + 0.23;
            if (Bullets == 3) NextBullet += 0.62;
            return;
        }
    }
    else if (Frames < 24) return;
    if (Shot == 19)
    {
        Beam = LinkFire(Gun.GetFireMode(1)).Beam;
        if (Beam == None) { Finish("FAILED beam"); return; }
        Log("MIRROR_TEST beam" @ Beam @ Beam.StartEffect @ Beam.EndEffect);
    }
    if (Shot >= 27 && Shot <= 29)
    {
        Attachment = ShieldAttachment(Gun.ThirdPersonActor);
        if (Attachment != None) Bubble = Attachment.ShieldEffect3rd;
        if (Bubble == None) { Finish("FAILED missing shield attachment"); return; }
        Log("MIRROR_TEST shield" @ Shot @ Bubble @ Bubble.Location @ Bubble.Rotation @ "hidden" @ Bubble.bHidden @ "mesh" @ Bubble.DrawType @ "owner-only" @ Bubble.bOnlyOwnerSee @ "skin" @ Bubble.Skins[0]);
        if (Bubble.bHidden != (Shot == 27)) { Finish("FAILED shield visibility"); return; }
    }
    if (Mount == None || (PC.ViewTarget != Mount && PC.ViewTarget != PC.Pawn))
    {
        Finish("FAILED view");
        return;
    }
    Log("MIRROR_TEST shot" @ Shot @ PC.ViewTarget @ PC.ViewTarget.Location @ PC.ViewTarget.Rotation);
    PC.ConsoleCommand("SHOT");
    ++Shot;
    Frames = 0;
    Hold = 0.4;
}
