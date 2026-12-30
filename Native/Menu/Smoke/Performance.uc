// Standalone real-frame timings on a private desktop. No screenshots or
// console calls in the timed interval. Measure two passes per camera.
class Paydor extends Mutator;

const TurnTest=false;
const InteriorTest=false;
const RoadTest=false;
const GrassTest=false;
var PlayerController PC;
var Eye Viewpoint;
var int Section, Sample, StartMS, TotalMS;
var int Times[96];

function Finish(string Reason)
{
    Log("RENDER_BENCH" @ Reason);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function Aim()
{
    local vector A,B;
    local rotator R;
    switch(Section % 3)
    {
        case 0:
            A=vect(-3400,2787,110);
            B=vect(1800,410,180);
            break;
        case 1:
            A=vect(1990,-823,1210);
            B=vect(-2200,2310,-150);
            break;
        default:
            A=vect(-3400,2787,110)+vect(0,-6,0)*Max(0,Sample-32);
            B=A+vect(5200,-2377,70);
            break;
    }
    R=rotator(B-A);
    if (TurnTest)
    {
        switch(Section % 3)
        {
            case 0: A=vect(-2560,475,190); break;
            case 1: A=vect(152,1208,112); break;
            default: A=vect(-3400,2787,110); break;
        }
        R.Pitch=-1600;
        R.Yaw=(Max(Sample-32,0)*65536)/96;
        if (Section%3==2) R.Yaw=(Max(Sample-32,0)/24)*16384;
    }
    if (InteriorTest)
    {
        switch(Section % 3)
        {
            case 0: A=vect(1920,-1230,275); B=vect(1750,-960,205); break;
            case 1: A=vect(2080,-734,279); B=vect(1910,-530,180); break;
            default: A=vect(1970,-1740,135); B=vect(1880,-1185,230); break;
        }
        R=rotator(B-A);
        R.Yaw+=(Max(Sample-32,0)*65536)/96;
    }
    if (RoadTest || GrassTest)
    {
        switch(Section % 3)
        {
            case 0: A=vect(-36,-1715,214); B=vect(350,-1498,117); break;
            case 1: A=vect(-1260,-356,104); B=vect(-958,-454,10); break;
            default: A=vect(120,-1270,209); B=vect(365,-1498,117); break;
        }
        R=rotator(B-A);
        // Same initial view as ParkTurn, held through the measured interval.
        if (GrassTest && Section%3==2)
        {
            A=vect(-2560,475,190);
            R=rot(-1600,0,0);
        }
    }
    if (Viewpoint==None) Viewpoint=Spawn(class'Eye',,,A);
    if (Viewpoint==None || !Viewpoint.SetLocation(A)) {Finish("FAILED camera"); return;}
    Viewpoint.SetRotation(R);
    if (PC.ViewTarget!=Viewpoint) PC.SetViewTarget(Viewpoint);
    PC.SetFOV(90);
}

function Tick(float DT)
{
    local int Now,I;
    local string Samples;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6) return;
    if (PC==None)
    {
        PC=Level.GetLocalPlayerController();
        if (PC==None) return;
        Level.Game.StartMatch();
        if (!PC.bTogglescreenshotmodeOn) PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        if (PC.Pawn!=None) PC.Pawn.bHidden=True;
        PC.ConsoleCommand("VULKANMENU STATUS 1");
        Log("RENDER_BENCH profile" @ PC.ConsoleCommand("VULKANMENU STATUS 3"));
    }
    Now=Level.Second*1000+Level.Millisecond;
    if (Sample>32)
    {
        Times[Sample-33]=(60000+Now-StartMS)%60000;
        TotalMS+=Times[Sample-33];
    }
    StartMS=Now;
    if (Sample==128)
    {
        for (I=0;I<96;++I) Samples=Samples @ Times[I];
        Log("RENDER_BENCH section" @ Section @ TotalMS @ Level.bDropDetail @ Samples);
        if (Section<3) PC.ConsoleCommand("SHOT");
        TotalMS=0;
        Sample=0;
        ++Section;
        if (Section==6) {Finish("complete"); return;}
    }
    if (TurnTest || InteriorTest || Sample==0 || Section%3==2) Aim();
    ++Sample;
}
