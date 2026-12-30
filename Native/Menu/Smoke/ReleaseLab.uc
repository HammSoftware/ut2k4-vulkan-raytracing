// Isolated DM-VulkanLab stills. Compiled as HammRoute.Paydor with Eye.
class Paydor extends Mutator;

var PlayerController PC;
var Eye Mount;
var xPawn Gunner, Heavy;
var ShockProjectile Orb;
var int Shot, Frames;
var float Next;
var string Profile, LabelText;

function Finish(string Result)
{
    Log("RELEASELAB_TEST" @ Result);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function xPawn PlayerModel(string Character, class<Weapon> Type, vector Pos)
{
    local xPawn P;
    local Weapon Gun;
    P=Spawn(class'xPawn',,,Pos);
    if (P==None) return None;
    P.SetPhysics(PHYS_None);
    P.SetCollision(false,false,false);
    P.bAlreadySetup=false;
    P.Setup(class'xUtil'.static.FindPlayerRecord(Character),true);
    P.DeactivateSpawnProtection();
    P.bPhysicsAnimUpdate=false;
    Gun=Spawn(Type,P);
    if (Gun==None || P.Mesh==None) return None;
    P.Weapon=Gun;
    Gun.Instigator=P;
    Gun.AttachToPawn(P);
    if (Gun.ThirdPersonActor==None) return None;
    Log("RELEASELAB_TEST cast" @ Character @ P.Mesh @ Gun.ThirdPersonActor);
    return P;
}

function bool Pose(xPawn P, vector Pos, rotator Angles, name Sequence, float Phase)
{
    if (P==None || !P.SetLocation(Pos)) return false;
    P.SetRotation(Angles);
    P.bHidden=false;
    P.Weapon.ThirdPersonActor.bHidden=false;
    if (!P.PlayAnim(Sequence,0.01,0.0)) return false;
    P.SetAnimFrame(Phase);
    return true;
}

function HideModel(xPawn P)
{
    P.bHidden=true;
    P.Weapon.ThirdPersonActor.bHidden=true;
}

function bool Pulse(vector Pos)
{
    Instigator=Gunner;
    Orb=Spawn(class'ShockProjectile',Gunner,,Pos,rot(0,32768,0));
    if (Orb==None) return false;
    Orb.SetPhysics(PHYS_None);
    Orb.Velocity=vect(0,0,0);
    Orb.Acceleration=vect(0,0,0);
    return true;
}

function bool Compose()
{
    local vector A,B;
    local float Angle;
    if (Orb!=None) Orb.Destroy();
    HideModel(Gunner);
    HideModel(Heavy);

    // The real panel lies at Y=1780. Keep the action inside the centre
    // 1920x960 of a 1920x1200 capture, including the reflected bodies.
    switch (Shot)
    {
        case 0:
            LabelText="Duel";
            if (!Pose(Gunner,vect(112,1574,64),rot(0,32768,0),'Rifle_Burst',0.26) ||
                !Pose(Heavy,vect(-112,1574,101),rot(0,0,0),'JumpF_Mid',0.47) ||
                !Pulse(vect(14,1574,85))) return false;
            A=vect(0,1260,92); B=vect(0,1779,78); Angle=58; break;
        case 1:
            LabelText="Xan";
            if (!Pose(Gunner,vect(0,1615,64),rot(0,-28300,0),'RunF',0.18)) return false;
            A=vect(-260,1465,67); B=vect(0,1764,66); Angle=59; break;
        case 2:
            LabelText="Gorge";
            if (!Pose(Heavy,vect(0,1622,64),rot(0,3800,0),'Biggun_Burst',0.22)) return false;
            A=vect(258,1510,91); B=vect(8,1744,62); Angle=63; break;
        case 3:
            LabelText="Crossfire";
            if (!Pose(Gunner,vect(146,1665,125),rot(0,-29800,0),'JumpR_Mid',0.32) ||
                !Pose(Heavy,vect(-102,1574,64),rot(0,3700,0),'Crouch_Aimed',0.28) ||
                !Pulse(vect(24,1620,112))) return false;
            A=vect(-14,1150,81); B=vect(14,1780,93); Angle=52; break;
        case 4:
            // Both players are behind the camera. All action seen here
            // reaches the camera via a ray reflected by the lab mirror.
            LabelText="BehindEye";
            if (!Pose(Gunner,vect(72,1470,64),rot(0,25300,0),'Rifle_Burst',0.23) ||
                !Pose(Heavy,vect(-72,1470,64),rot(0,6800,0),'RunF',0.52)) return false;
            A=vect(0,1590,82); B=vect(0,1780,76); Angle=30; break;
        case 5:
            LabelText="MirrorHall";
            if (!Pose(Gunner,vect(107,1160,65),rot(0,29100,0),'RunF',0.27) ||
                !Pose(Heavy,vect(-107,1160,121),rot(0,3900,0),'JumpF_Mid',0.55) ||
                !Pulse(vect(-7,1192,99))) return false;
            A=vect(0,836,91); B=vect(0,1760,200); Angle=83; break;
        case 6:
            LabelText="Motion";
            A=vect(-218,-788,108); B=vect(40,-1610,145); Angle=78; break;
        case 7:
            LabelText="Shadow";
            A=vect(-2048,535,115); B=vect(-2048,1700,154); Angle=78; break;
        default: return false;
    }
    if (Mount==None) Mount=Spawn(class'Eye',,,A);
    if (Mount==None || !Mount.SetLocation(A)) return false;
    Mount.SetRotation(rotator(B-A));
    PC.SetViewTarget(Mount);
    PC.SetFOV(Angle);
    return true;
}

function Tick(float DT)
{
    local string Status;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6) return;
    if (PC==None) PC=Level.GetLocalPlayerController();
    if (PC==None) return;
    if (!(string(Level.Outer.Name) ~= "DM-VulkanLab")) { Finish("FAILED map"); return; }
    if (Level.TimeSeconds>45.) { Finish("FAILED timeout" @ Shot); return; }
    if (Profile=="")
    {
        if (!Level.Game.GameReplicationInfo.bMatchHasBegun) Level.Game.StartMatch();
        if (PC.Pawn==None || PC.myHUD==None) return;
        PC.Pawn.bHidden=true;
        PC.Pawn.SetPhysics(PHYS_Flying);
        PC.Pawn.Velocity=vect(0,0,0);
        if (!PC.bTogglescreenshotmodeOn) PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        PC.myHUD.bHideHUD=true;
        PC.myHUD.bCrosshairShow=false;
        Profile="5 2 1 1 1 4";
        if (PC.ConsoleCommand("VULKANMENU APPLY 3" @ Profile)!="VKM3 OK")
        {
            Profile="1 2 1 1 1 4";
            if (PC.ConsoleCommand("VULKANMENU APPLY 3" @ Profile)!="VKM3 OK")
            { Finish("FAILED profile"); return; }
        }
        Next=Level.TimeSeconds+1.6;
        return;
    }
    if (Frames==0)
    {
        if (Level.TimeSeconds<Next) return;
        if (Shot==8) { Finish("complete"); return; }
        if (Shot==0)
        {
            if (Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!=Profile) return;
            Gunner=PlayerModel("Xan",class'ShockRifle',vect(112,1574,73));
            Heavy=PlayerModel("Gorge",class'RocketLauncher',vect(-112,1574,101));
            if (Gunner==None || Heavy==None) { Finish("FAILED cast"); return; }
        }
        if (!Compose()) { Finish("FAILED scene" @ Shot @ LabelText); return; }
        Next=Level.TimeSeconds+0.78;
    }
    ++Frames;
    if (Frames<18 || Level.TimeSeconds<Next) return;
    Status=PC.ConsoleCommand("VULKANMENU STATUS 3");
    if (PC.ViewTarget!=Mount || !PC.bTogglescreenshotmodeOn ||
        Right(Status,11)!=Profile || !(PC.ConsoleCommand("GETCURRENTRES") ~= "1920x1200"))
    { Finish("FAILED capture" @ Shot @ PC.ViewTarget @ Status); return; }
    ++Shot;
    Log("RELEASELAB_TEST shot" @ Shot @ LabelText @ Mount.Location @ Mount.Rotation @ Status);
    PC.ConsoleCommand("SHOT");
    Frames=0;
    Next=Level.TimeSeconds+0.42;
}
