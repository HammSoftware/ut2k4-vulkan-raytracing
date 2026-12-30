// Isolated Alpha-2 desk and east passages, compiled as HammRoute.Paydor.
class Paydor extends Mutator;

var PlayerController PC;
var Eye Viewpoint;
var int Step, Trial, Passed;
var float Next;
const StepTime=0.0125;

function Finish(string Reason)
{
    Log("JOINERY_TEST" @ Reason);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function Look(vector P, vector Target)
{
    if (!Viewpoint.SetLocation(P)) { Finish("FAILED camera" @ P); return; }
    Viewpoint.SetRotation(rotator(Target-P));
    PC.SetViewTarget(Viewpoint);
}

// Use the player's own collision cylinder and step-up physics. Only move
// directly to the start. The guides can steer the pawn inward at the jamb.
function WalkLane(xPawn P, string Door, vector A, vector B, int Side, int Offset,
                  float LeftJamb, float RightJamb)
{
    local int I;
    local vector D, Temp;
    local string Prefix, Result;
    if (Side<0) { Temp=A; A=B; B=Temp; }
    A.X+=Offset;
    B.X+=Offset;
    D.Y=Side;
    Prefix="JOINERY_TEST walk" @ Door @ Side @ Offset;
    P.SetBase(None);
    P.SetPhysics(PHYS_None);
    P.Velocity=vect(0,0,0);
    P.Acceleration=vect(0,0,0);
    P.ShouldCrouch(false);
    if (!P.SetLocation(A) || VSize(P.Location-A)>1.5)
    {
        Log(Prefix @ "START_BLOCKED" @ A @ B @ P.Location);
        return;
    }
    PC.SetRotation(rotator(D));
    P.SetRotation(rotator(D));
    P.SetPhysics(PHYS_Falling);
    for (I=0; I<90 && P.Physics!=PHYS_Walking; ++I)
        PC.MoveAutonomous(StepTime,false,false,false,false,DCLICK_None,vect(0,0,0),rot(0,0,0));
    if (P.Physics!=PHYS_Walking || P.bIsCrouched || VSize(P.Location-A)>8.)
    {
        Log(Prefix @ "NO_GROUND" @ A @ B @ P.Location @ P.Base);
        return;
    }
    Result="BLOCK";
    for (I=0; I<160; ++I)
    {
        PC.MoveAutonomous(StepTime,false,false,false,false,DCLICK_None,D*P.AccelRate,rot(0,0,0));
        if (Side*(P.Location.Y-B.Y)>=0.)
        {
            // A guide may turn an off-centre approach towards the other
            // side. The entire cylinder must finish within the opening.
            if (P.Physics==PHYS_Walking && !P.bIsCrouched &&
                Abs(P.Location.X-(LeftJamb+RightJamb)*0.5)+P.CollisionRadius <= (RightJamb-LeftJamb)*0.5 &&
                Abs(P.Location.Z-B.Z)<8.)
            {
                Result="PASS";
                ++Passed;
            }
            break;
        }
    }
    Log(Prefix @ Result @ A @ B @ P.Location @ P.Base @ I);
}

function CheckPassage()
{
    local xPawn P;
    local int Lane, Side, Offset;
    P=xPawn(PC.Pawn);
    if (P==None || P.Health<=0 || !P.bCollideWorld || !P.bCollideActors)
    { Finish("FAILED pawn" @ Trial); return; }
    if (Trial==0)
    {
        P.bHidden=false;
        PC.SetViewTarget(P);
        Log("JOINERY_TEST pawn" @ P @ P.CollisionRadius @ P.CollisionHeight @ P.MaxStepHeight);
    }
    // Both directions use the same lane. Keep the 25 UU player cylinder
    // outside the approach walls at X=2435.12 (front) and X=2576.64 (rear).
    Lane=Trial/2;
    Side=1-2*(Trial%2);
    switch (Lane)
    {
        case 0: case 6: Offset=0; break;
        case 1: case 7: Offset=-20; break;
        case 2: Offset=20; break;
        case 3: case 8: Offset=-12; break;
        case 4: case 9: Offset=12; break;
        case 5: Offset=25; break;
        case 10: Offset=-25; break;
        case 11: Offset=19; break;
        case 12: Offset=8; break;
    }
    if (Lane<6)
        WalkLane(P,"EGFrontEast",vect(2484,-1260,203),vect(2484,-948,222),Side,Offset,2444.88,2522.96);
    else
        // Start between the two side-door guides at Y=-898 and -795.
        // The rear jamb ends at -766.16. Stop fully through the doorway
        // before the opposite wall blocks the player's centre at -697.
        WalkLane(P,"EGRearEast",vect(2530,-850,222),vect(2530,-716,217),Side,Offset,2488.80,2571.76);
    ++Trial;
    // Report blocked lanes without losing the before images on the old map.
    if (Trial==26) Finish("complete" @ Passed $ "/" $ Trial);
}

function Tick(float DT)
{
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6 || Level.TimeSeconds<Next) return;
    if (PC==None)
    {
        PC=Level.GetLocalPlayerController();
        if (PC==None) return;
        if (!(string(Level.Outer.Name) ~= "CTF-Paydor-Alpha-2")) { Finish("FAILED map"); return; }
        if (!Level.Game.GameReplicationInfo.bMatchHasBegun) Level.Game.StartMatch();
        if (!PC.bTogglescreenshotmodeOn) PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        PC.SetFOV(90);
        Viewpoint=Spawn(class'Eye',,,vect(1701,-680,239));
        if (Viewpoint==None) { Finish("FAILED spawn"); return; }
    }
    if (Step==16) { CheckPassage(); return; }
    if (PC.Pawn!=None) PC.Pawn.bHidden=true;
    if (Right(PC.ConsoleCommand("VULKANMENU STATUS 3"),11)!="1 0 1 1 1 4")
    {
        if (Step>0 || Level.TimeSeconds>20.) Finish("FAILED lighting" @ Step);
        return;
    }
    if ((Step%2)==0)
    {
        switch (Step/2)
        {
            case 0: Look(vect(1701,-680,239),vect(1868,-592,191)); break;
            case 1: Look(vect(1690,-566,224),vect(1880,-668,194)); break;
            case 2: Look(vect(1778,-620,263),vect(1869,-592,197)); break;
            case 3: Look(vect(1762,-592,194),vect(1869,-592,189)); break;
            case 4: Look(vect(2484,-1295,219),vect(2484,-1082,205)); break;
            case 5: Look(vect(2462,-1242,214),vect(2486,-1070,190)); break;
            case 6: Look(vect(2484,-918,239),vect(2484,-1082,205)); break;
            case 7: Look(vect(2530,-970,239),vect(2530,-775,207)); break;
        }
        Next=Level.TimeSeconds+0.9;
    }
    else
    {
        if (PC.ViewTarget!=Viewpoint) { Finish("FAILED view" @ Step); return; }
        Log("JOINERY_TEST shot" @ (1+Step/2) @ Viewpoint.Location);
        PC.ConsoleCommand("SHOT");
        Next=Level.TimeSeconds+0.25;
    }
    ++Step;
}
