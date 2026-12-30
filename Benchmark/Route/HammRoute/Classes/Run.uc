// Untimed still image, warm-up, then a 3.2 s timed travelling shot per hall.
// Observation requires a single-player game on DM-VulkanLab with no bots.
class Run extends Mutator;

const Developer = "Hamm Software";
const Homepage = "https://www.hamm-software.com";

const NumHalls = 6;
const MaxFrames = 16384;
const TravelTime = 3.2;

var PlayerController PC;
var Eye CameraEye;
var Actor Turbine;
var int Stage, Hall, Samples, StartMS, ShortRun;
var float Elapsed;
var array<int> FrameUS;

function PostBeginPlay()
{
    Super.PostBeginPlay();
    if (Level.NetMode != NM_Standalone ||
        (!(string(Level.Outer.Name) ~= "DM-VulkanLab") && !(string(Level.Outer.Name) ~= "DM-HammLab")))
    {
        Disable('Tick');
        Log("HAMM DISABLED expected standalone DM-VulkanLab");
        return;
    }
    FrameUS.Length = MaxFrames;
    Enable('Tick');
}

// A short, separate clock for comparing engine deltas with elapsed real time.
function int WallMS()
{
    return 1000 * Level.Second + Level.Millisecond;
}

function ViewAt(float T)
{
    local vector A,B;
    local float D;
    D = 1.0;
    if (Hall >= 3)
        D = -1.0;
    switch(Hall)
    {
        case 0:
        case 5: B.X = -2048; break;
        case 2:
        case 3: B.X = 2048; break;
        default: B.X = 0; break;
    }
    B.Y = D * 1780;
    B.Z = 225;
    A.X = B.X + (T-0.5) * 560;
    A.Y = D * (585 + T * 245);
    A.Z = 142 + T * 48;
    if (CameraEye == None)
        CameraEye = Spawn(class'Eye',,,A);
    if (CameraEye == None)
    {
        AbortRun("camera spawn");
        return;
    }
    CameraEye.SetLocation(A);
    CameraEye.SetRotation(rotator(B-A));
    if (PC.ViewTarget != CameraEye)
        PC.SetViewTarget(CameraEye);
    if (PC.FovAngle != 90)
        PC.SetFOV(90);
}

function AbortRun(string Reason)
{
    Log("HAMM ABORT" @ Reason);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function SaveSample()
{
    local int RowStart, I, Duration;
    local string Row;
    Duration = WallMS() - StartMS;
    if (Duration < 0)
        Duration += 60000;
    // Flush only OUTSIDE the measured shot, even with -forcelogflush.
    Log("HAMM SAMPLE" @ Hall @ Samples @ Duration);
    for (RowStart = 0; RowStart < Samples; RowStart += 32)
    {
        Row = "HAMM US" @ Hall @ RowStart;
        for (I=RowStart; I < Min(RowStart+32, Samples); I++)
            Row = Row @ FrameUS[I];
        Log(Row);
    }
}

function Tick(float DT)
{
    local float Seconds, T;
    if (Stage == 0)
    {
        if (Level.TimeSeconds < 1.6)
            return;
        PC = Level.GetLocalPlayerController();
        if (PC == None)
            return;
        // GetLocalURL can be incomplete in PostBeginPlay and includes the map
        // prefix, so do not feed it to GameInfo.ParseOption as an option list.
        if (InStr(Caps(Level.GetLocalURL()) $ "?", "?HAMMSHOTSONLY=1?") >= 0)
            ShortRun = 1;
        Level.Game.StartMatch();
        PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        if (PC.Pawn != None)
            PC.Pawn.bHidden = True;
        PC.SetFOV(90);
        foreach AllActors(class'Actor', Turbine, 'HammRotor')
        {
            Turbine.SetPhysics(PHYS_None);
            Turbine.SetRotation(rot(0,0,0));
            break;
        }
        Log("HAMM BEGIN 1" @ NumHalls @ ShortRun);
        Stage = 1;
    }
    if (Level.TimeDilation <= 0.0 || DT <= 0.0)
        return;
    Seconds = DT / Level.TimeDilation;
    Elapsed += Seconds;
    switch(Stage)
    {
        case 1:
            if (Hall >= NumHalls)
            {
                Disable('Tick');
                Log("HAMM END" @ Hall);
                PC.ConsoleCommand("QUIT");
                return;
            }
            ViewAt(0.5);
            Elapsed = 0;
            Stage = 2;
            break;
        case 2:
            if (Elapsed < 0.75)
                return;
            Log("HAMM SHOT" @ Hall @ CameraEye.Location @ CameraEye.Rotation);
            PC.ConsoleCommand("SHOT");
            Elapsed = 0;
            Stage = 3;
            break;
        case 3:
            // Remain stationary for the capture and filesystem work.
            // UT2004 queues PNG encoding. Leave time before a short run exits.
            if (Elapsed < 0.38 || (ShortRun != 0 && Hall == NumHalls-1 && Elapsed < 1.65))
                return;
            if (ShortRun != 0)
            {
                Hall++;
                Stage = 1;
                return;
            }
            ViewAt(0.0);
            Elapsed = 0;
            Stage = 4;
            break;
        case 4:
            if (Elapsed < 0.65)
                return;
            Samples = 0;
            Elapsed = 0;
            if (Hall == 4 && Turbine != None)
            {
                Turbine.SetRotation(rot(0,0,0));
                Turbine.SetPhysics(PHYS_Rotating);
                Log("HAMM ROTOR" @ Turbine.RotationRate);
            }
            StartMS = WallMS();
            Stage = 5;
            break;
        case 5:
            if (Samples >= MaxFrames)
            {
                AbortRun("frame buffer full");
                return;
            }
            FrameUS[Samples++] = Max(1, int(Seconds * 1000000.0 + 0.5));
            T = FMin(Elapsed/TravelTime, 1.0);
            ViewAt(T*T*(3.0 - 2.0*T));
            if (T >= 1.0)
            {
                SaveSample();
                Hall++;
                Stage = 1;
            }
            break;
    }
}

defaultproperties
{
    FriendlyName="Vulkan Lab | Camera Run"
    Description="Automatic single-player benchmark on DM-VulkanLab. Closes the test client on completion."
}
