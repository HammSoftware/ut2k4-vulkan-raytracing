// Copied to the isolated package as HammRoute.Paydor. Use the actual hit
// recorded by the stock weapon attachment, including the rifle's spread.
class Paydor extends Mutator;

const ExtraHeight=0;
const LabFloor=False;
var PlayerController PC;
var Weapon Rifle;
var AssaultAttachment Attachment;
var int Step, ShotIndex;
var int BenchFrames, BenchStart;
var float NextAction;

function Finish(string Reason)
{
    Log("IMPACT_TEST" @ Reason);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function Tick(float DT)
{
    local Pawn P;
    local Actor Surface;
    local vector A,H,N;
    local int I,Frame,LastHit;

    if (Level.NetMode!=NM_Standalone) return;
    if (LabFloor) {
        if (string(Level.Outer.Name) ~= "CTF-Paydor-Alpha-2" && Level.TimeSeconds>0.6 && Level.GetLocalPlayerController()!=None)
        {
            Disable('Tick');
            Level.GetLocalPlayerController().ConsoleCommand("open DM-VulkanLab?Game=XGame.xDeathMatch?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False");
            return;
        }
        if (!(string(Level.Outer.Name) ~= "DM-VulkanLab")) return;
    } else if (!(string(Level.Outer.Name) ~= "CTF-Paydor-Alpha-2")) return;
    if (Level.TimeSeconds<1.6 || Level.TimeSeconds<NextAction) return;
    PC=Level.GetLocalPlayerController();
    if (PC==None) return;
    if (Step==0)
    {
        if (LabFloor && Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),7)!="1 1 1 4")
        {
            if (Level.TimeSeconds>45.) Finish("FAILED profile");
            return;
        }
        Level.Game.StartMatch();
        Log("IMPACT_TEST status" @ PC.ConsoleCommand("VULKANMENU STATUS 1"));
        // ToggleScreenShotMode persists this bit in the user profile.
        // A visible rifle would cover the lower right samples during recoil.
        if (!PC.bTogglescreenshotmodeOn) PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        Log("IMPACT_TEST camera" @ PC.bTogglescreenshotmodeOn @ PC.Handedness);
        NextAction=Level.TimeSeconds+0.25;
        ++Step;
        return;
    }
    P=PC.Pawn;
    if (P==None) { Finish("FAILED no pawn"); return; }
    if (Step==1)
    {
        A=vect(-2290,1200,240);
        if (LabFloor) A=vect(-512,0,210);
        if (!P.SetLocation(A+vect(0,0,1)*ExtraHeight)) { Finish("FAILED position"); return; }
        Log("IMPACT_TEST origin" @ P.Location);
        P.DeactivateSpawnProtection();
        P.SetPhysics(PHYS_Flying);
        P.Velocity=vect(0,0,0);
        P.Acceleration=vect(0,0,0);
        PC.SetViewTarget(P);
        PC.SetFOV(90);
        PC.SetRotation(rot(-12300,0,0));
        P.GiveWeapon("XWeapons.AssaultRifle");
        Rifle=Weapon(P.FindInventoryType(class'AssaultRifle'));
        if (Rifle==None) { Finish("FAILED rifle"); return; }
        if (P.Weapon!=None && P.Weapon!=Rifle) P.Weapon.DetachFromPawn(P);
        P.PendingWeapon=None;
        P.Weapon=Rifle;
        Rifle.Instigator=P;
        if (Rifle.ThirdPersonActor==None) Rifle.AttachToPawn(P);
        Attachment=AssaultAttachment(Rifle.ThirdPersonActor);
        if (Attachment==None) { Finish("FAILED attachment"); return; }
        Rifle.BringUp();
        NextAction=Level.TimeSeconds+1.25;
        ++Step;
        return;
    }

    // Measure a settled camera before enabling GPU readbacks. Log only
    // real game ticks, independently of the generated picture count.
    if (LabFloor && BenchFrames<=192)
    {
        I=Level.Second*1000+Level.Millisecond;
        if (BenchFrames==0) BenchStart=I;
        if (BenchFrames==192) Log("IMPACT_TEST timing 192" @ ((I+60000-BenchStart)%60000) @ Level.bDropDetail);
        ++BenchFrames;
        return;
    }
    Frame=int(PC.ConsoleCommand("VULKANMENU IMPACT"));
    if (Frame<=0) { Finish("FAILED frame trace"); return; }
    if (Step==2)
    {
        // Single rounds on a 4x4 grid, then an eight-round burst along
        // two outer strips. Keep the stock spread, recoil and fire rate.
        if (ShotIndex<16)
            A=P.Location+vect(35,-90,-205)+vect(40,0,0)*(ShotIndex/4)+vect(0,60,0)*(ShotIndex%4);
        else
        {
            I=ShotIndex-16;
            // The same angular spread covers more ground at the higher
            // camera. Separate the aim points without changing the rifle.
            if (ExtraHeight>0)
                A=P.Location+vect(520,-285,-205)+vect(-180,0,0)*(I/2)+vect(0,570,0)*(I%2);
            else
                A=P.Location+vect(280,-185,-205)+vect(-80,0,0)*(I/2)+vect(0,370,0)*(I%2);
        }
        A.Z-=ExtraHeight;
        PC.SetRotation(rotator(A-P.Location-P.EyePosition()));
        LastHit=Attachment.SpawnHitCount;
        Rifle.GetFireMode(0).ModeDoFire();
        PC.SetRotation(rot(-12300,0,0));
        if (LastHit==Attachment.SpawnHitCount || Attachment.mHitActor==None)
        { Finish("FAILED no rifle hit" @ ShotIndex); return; }
        ++ShotIndex;
        Log("IMPACT_TEST shot" @ ShotIndex @ Frame @ Level.TimeSeconds @ Level.bDropDetail @
            Attachment.mHitLocation @ Attachment.mHitNormal @ Attachment.mHitActor @
            Attachment.SpawnHitCount @ Attachment.OldSpawnHitCount @ Level.DecalStayScale);
        if (ShotIndex>16 && ShotIndex<24)
            NextAction=FMax(NextAction+Rifle.GetFireMode(0).FireRate,Level.TimeSeconds);
        else
            NextAction=Level.TimeSeconds+0.53;
        if (ShotIndex==24) ++Step;
        return;
    }
    if (Step==3)
    {
        // xScorch hands off the projected geometry and destroys its actor
        // immediately. Count the resulting stream, never the surviving actors.
        for (I=0; I<4; ++I)
        {
            A=P.Location+vect(195,-90,0)+vect(0,60,0)*I;
            Surface=Rifle.Trace(H,N,A-vect(0,0,1000),A,false);
            if (Surface==None) { Finish("FAILED control trace"); return; }
            Log("IMPACT_TEST control" @ (I+1) @ Frame @ Level.TimeSeconds @ Level.bDropDetail @ H @ N @ Surface);
            Spawn(class'BulletDecal',,,H,rotator(-N));
        }
        ++Step;
        NextAction=Level.TimeSeconds+1.6;
        return;
    }
    if (LabFloor && Step==4)
    {
        PC.ConsoleCommand("SHOT");
        NextAction=Level.TimeSeconds+0.6;
        ++Step;
        return;
    }
    Finish("END");
}
