// Offline comparison only. The scratch package also compiles the Vulkan Lab Eye.
class Paydor extends Mutator;

var PlayerController PC;
var Eye Viewpoint;
var int Shot, Step, Views, StartMS;
var float Delay;
var bool bSkyTest;
var bool bFrameOverlays;
var bool bFrameSurfaces;
var bool bMagmaTravel;
var int SurfaceStep;
var Weapon Rifle;

// Only run after the timed interval. Fire down at the park, then
// open the reflection list without switching off any rendering features.
function OverlayTick()
{
    local GUIController C;
    local OptionsPage Page;
    local VulkanPanel Tab;
    local Pawn P;
    local vector H, N;
    local Actor Surface;
    local int I;
    local vector A;
    P = PC.Pawn;
    C = GUIController(PC.Player.GUIController);
    Delay = 0.45;
    if (bFrameSurfaces && Step == 11 && SurfaceStep < 9)
    {
        switch (SurfaceStep)
        {
            case 0:
                // Include the first-person model at native output resolution.
                PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
                PC.SetRotation(rot(-2250,0,0));
                Delay = 0.8;
                break;
            case 1: PC.ConsoleCommand("SHOT"); break;
            case 2:
                PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
                Aim(vect(-2040,955,133),vect(-1828,955,48));
                break;
            case 3: PC.ConsoleCommand("SHOT"); break;
            case 4: Aim(vect(3120,-2156,265),vect(3220,-2416,300)); break;
            case 5: PC.ConsoleCommand("SHOT"); break;
            case 6: Aim(vect(-3300,2527,148),vect(-3370,2787,178)); break;
            case 7: PC.ConsoleCommand("SHOT"); break;
            case 8: PC.SetViewTarget(P); break;
        }
        ++SurfaceStep;
        return;
    }
    switch (Step)
    {
        case 2:
            if (P == None || !P.SetLocation(vect(-2290,1200,240))) { Finish("FAILED rifle position"); return; }
            P.bHidden = False;
            P.DeactivateSpawnProtection();
            P.SetPhysics(PHYS_Flying);
            P.Velocity = vect(0,0,0);
            P.Acceleration = vect(0,0,0);
            PC.SetViewTarget(P);
            PC.SetRotation(rot(-15000,0,0));
            P.GiveWeapon("XWeapons.AssaultRifle");
            Rifle = Weapon(P.FindInventoryType(class'AssaultRifle'));
            if (Rifle == None) { Finish("FAILED rifle"); return; }
            if (P.Weapon != None && P.Weapon != Rifle) P.Weapon.DetachFromPawn(P);
            P.PendingWeapon = None;
            P.Weapon = Rifle;
            Rifle.Instigator = P;
            if (Rifle.ThirdPersonActor == None) Rifle.AttachToPawn(P);
            Rifle.BringUp();
            Surface = Rifle.Trace(H,N,P.Location+vector(PC.Rotation)*1000,P.Location,true);
            Log("PAYDOR_CAM rifle" @ Surface @ H);
            Delay = 1.2;
            break;
        case 3: PC.ConsoleCommand("SHOT"); break;
        case 4:
        case 5:
        case 6:
            // Separate the aim points so overlapping marks can be counted.
            if (Step == 4) PC.SetRotation(rot(-15000,-7500,0));
            if (Step == 5) PC.SetRotation(rot(-15000,7500,0));
            if (Step == 6) PC.SetRotation(rot(-15000,0,0));
            Log("PAYDOR_CAM shot detail" @ Level.TimeSeconds @ Level.bDropDetail @ Level.DecalStayScale);
            Rifle.GetFireMode(0).ModeDoFire();
            // Read the first frame of the burst well before the first
            // projector can expire at normal detail and a stay scale of 2.
            if (Step < 6) Delay = 0.17;
            else Delay = 0.15;
            break;
        // The engine can retire individual marks even during a short burst.
        case 7:
            Log("PAYDOR_CAM burst" @ Level.TimeSeconds);
            PC.ConsoleCommand("SHOT");
            Delay = 1.05;
            break;
        case 8: PC.ConsoleCommand("SHOT"); break;
        case 9:
            // Control row, independent of the weapon's hit effects. Keep
            // it in a separate capture from the unmodified rifle burst.
            for (I=-1; I<=1; ++I)
            {
                A = P.Location + vect(70,0,0) + vect(0,36,0)*I;
                Surface = Rifle.Trace(H,N,A-vect(0,0,500),A,false);
                if (Surface == None) { Finish("FAILED control trace"); return; }
                Log("PAYDOR_CAM control" @ Surface @ H);
                Spawn(class'BulletDecal',,,H,rotator(-N));
            }
            // Read back before even the shortest stock lifetime expires.
            Delay = 0.20;
            break;
        case 10: PC.ConsoleCommand("SHOT"); break;
        case 11:
            if (!C.OpenMenu(C.GetSettingsPage())) { Finish("FAILED settings"); return; }
            break;
        case 12:
            Page = OptionsPage(C.ActivePage);
            if (Page == None || !Page.c_Tabs.ActivateTabByName("Vulkan",True))
            { Finish("FAILED Vulkan tab"); return; }
            break;
        case 13:
            Page = OptionsPage(C.ActivePage);
            Tab = VulkanPanel(Page.c_Tabs.ActiveTab.MyPanel);
            if (Tab == None || !Tab.bReady || Tab.Loaded.Bounces != 4 || Tab.Loaded.Mirrors != 1)
            { Finish("FAILED reflection options"); return; }
            Tab.BounceCount.MyComboBox.ShowListBox(Tab.BounceCount.MyComboBox);
            break;
        case 14: PC.ConsoleCommand("SHOT"); break;
        case 15:
            if (!bMagmaTravel) { Finish("END" @ Shot); return; }
            C.CloseAll(False);
            Log("PAYDOR_CAM END" @ Shot);
            Disable('Tick');
            PC.ConsoleCommand("open CTF-Magma?Game=XGame.xCTFGame?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False");
            return;
        default: Finish("END" @ Shot); return;
    }
    ++Step;
}

function PostBeginPlay()
{
    Super.PostBeginPlay();
    Disable('Tick');
    if (Level.NetMode == NM_Standalone && ((string(Level.Outer.Name) ~= "CTF-Paydor-Alpha-2")
        || (bMagmaTravel && (string(Level.Outer.Name) ~= "CTF-Magma"))))
        Enable('Tick');
}

function Finish(string Result)
{
    Log("PAYDOR_CAM" @ Result);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function Aim(vector A, vector B)
{
    if (Viewpoint == None)
        Viewpoint = Spawn(class'Eye',,,A);
    if (Viewpoint == None || !Viewpoint.SetLocation(A))
    {
        Finish("FAILED camera");
        return;
    }
    Viewpoint.SetRotation(rotator(B-A));
    PC.SetViewTarget(Viewpoint);
    PC.SetFOV(90);
}

// Keep the sky projection fixed, even while strafing. For each SHOT the
// camera was already in position on the previous tick (ReadPixels).
function SkyTick()
{
    local vector A;
    if (Step == 1)
    {
        Aim(vect(-3400,2787,110),vect(1800,410,180));
        Step = 2;
        return;
    }
    if (bFrameOverlays && Shot == 16)
    {
        OverlayTick();
        return;
    }
    if (Viewpoint == None || PC.ViewTarget != Viewpoint)
    {
        Finish("FAILED sky camera");
        return;
    }
    ++Views;
    // Same camera for every sample. Measure wall time after startup and
    // before SHOT starts synchronous readback or PNG compression.
    if (Views == 32)
        StartMS = Level.Second * 1000 + Level.Millisecond;
    if (Views == 80)
        Log("PAYDOR_CAM elapsed48ms" @ ((60000 + Level.Second * 1000 + Level.Millisecond - StartMS) % 60000));
    if (Views < 80) return;
    if (Shot == 16)
    {
        Finish("END" @ Shot);
        return;
    }
    Log("PAYDOR_CAM sky" @ Shot @ Viewpoint.Location @ Viewpoint.Rotation);
    PC.ConsoleCommand("SHOT");
    ++Shot;
    if (Shot >= 8 && Shot < 16)
    {
        A = vect(-3400,2787,110) + vect(1,2,0) * (Shot - 7);
        Aim(A,A+vect(5200,-2377,70));
    }
}

function Tick(float DT)
{
    local class<Actor> AnimalClass;
    local Actor Animal;
    if (Level.TimeSeconds < 1.6 || Level.TimeDilation <= 0.) return;
    if (PC == None)
        PC = Level.GetLocalPlayerController();
    if (PC == None) return;
    Delay -= DT / Level.TimeDilation;
    if (Delay > 0.) return;

    if (Step == 0)
    {
        Level.Game.StartMatch();
        // Screenshot mode persists across local travel.
        if (!(bMagmaTravel && (string(Level.Outer.Name) ~= "CTF-Magma")))
            PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        if (PC.Pawn != None) PC.Pawn.bHidden = True;
        Log("PAYDOR_CAM begin" @ Level.Outer.Name);
        Log("PAYDOR_CAM version" @ PC.ConsoleCommand("VULKANVERSION"));
        Log("PAYDOR_CAM status" @ PC.ConsoleCommand("VULKANMENU STATUS 1"));
        if (bFrameOverlays) Log("PAYDOR_CAM details" @ PC.ConsoleCommand("VULKANMENU STATUS 3"));
        // The roaming animals use randomized routes. A nestless instance keeps
        // its normal animation and shadow projector at one reproducible spot.
        if (!bSkyTest)
        {
            AnimalClass = class<Actor>(DynamicLoadObject("PaydorNulf.Nulfinger",class'Class'));
            if (AnimalClass != None)
                Animal = Spawn(AnimalClass,,,vect(-2096,-2272,52),rot(0,16384,0));
            if (Animal == None)
            {
                Finish("FAILED animal");
                return;
            }
        }
        Step = 1;
    }
    if (bMagmaTravel && (string(Level.Outer.Name) ~= "CTF-Magma"))
    {
        // Same offline session, fixed views of the horizon and the lava lake.
        switch (Step)
        {
            case 1: Aim(vect(0,0,5300),vect(0,7500,2050)); break;
            case 2: PC.ConsoleCommand("SHOT"); break;
            case 3: Aim(vect(3300,2200,2300),vect(7300,2300,1400)); break;
            case 4: PC.ConsoleCommand("SHOT"); break;
            default: Finish("Magma complete"); return;
        }
        ++Step;
        Delay = 0.75;
        return;
    }
    if (bSkyTest)
    {
        SkyTick();
        return;
    }
    if (Step == 1)
    {
        // Fixed viewpoints from the map's Vista/Bench, Sights and InHaus tests.
        switch (Shot)
        {
            case 0: Aim(vect(-3400,2787,110),vect(1800,410,180)); break;
            case 1: Aim(vect(-2620,2788,92),vect(-3550,2787,132)); break;
            case 2: Aim(vect(-3694,2830,155),vect(-3750,-1900,-40)); break;
            case 3: Aim(vect(1990,-823,1210),vect(-2200,2310,-150)); break;
            case 4: Aim(vect(2070,-1185,250),vect(1730,-1402,179)); break;
            case 5: Aim(vect(1713,-860,762),vect(1652,-872,771)); break;
            case 6: Aim(vect(-1900,2450,98),vect(-2400,2380,20)); break;
            case 7: Aim(vect(1250,-2180,190),vect(1169,-2174,156)); break;
            case 8: Aim(vect(-2056,-2170,82),vect(-2096,-2272,45)); break;
            case 9: Aim(vect(-2290,1200,120),vect(-2360,0,58)); break;
            case 10: Aim(vect(-1750,1440,112),vect(-550,1440,66)); break;
            default: Finish("END" @ Shot); return;
        }
        Views = 0;
        Delay = 0.55;
        Step = 2;
        return;
    }
    if (++Views < 5) return;
    if (Viewpoint == None || PC.ViewTarget != Viewpoint)
    {
        Finish("FAILED view");
        return;
    }
    Log("PAYDOR_CAM shot" @ Shot @ Viewpoint.Location @ Viewpoint.Rotation);
    PC.ConsoleCommand("SHOT");
    ++Shot;
    Delay = 0.18;
    Step = 1;
}

defaultproperties
{
    bSkyTest=False
    bFrameOverlays=False
    bFrameSurfaces=False
    bMagmaTravel=False
}
