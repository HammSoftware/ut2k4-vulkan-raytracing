// Standalone visual checks, never loaded in the installed game.
class Paydor extends Mutator;

var PlayerController PC;
var Eye Viewpoint;
var int Step;
var float NextAction;
var Pickup Shield;

function Finish(string Reason)
{
    Log("START_TEST" @ Reason);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function Aim(vector From, vector Target)
{
    Viewpoint.SetLocation(From);
    Viewpoint.SetRotation(rotator(Target-From));
    PC.SetViewTarget(Viewpoint);
    PC.SetFOV(90);
}

function Reflections(bool bOn)
{
    local string Cmd;
    Cmd="VULKANMENU APPLY 3 1 0 1 1";
    if(bOn) Cmd=Cmd @ "1 4";
    else Cmd=Cmd @ "0 4";
    if (PC.ConsoleCommand(Cmd)!="VKM3 OK") Finish("FAILED settings");
}

function Health(bool bVial, bool bHide)
{
    local Pickup Item;
    local vector A;
    local int N;
    if(bVial) A=vect(0,6240,2392);
    else A=vect(28,-2917,345);
    foreach DynamicActors(class'Pickup',Item)
    {
        if (VSize(Item.Location-A)>65 || InStr(Caps(string(Item.Class.Name)),"HEALTH")<0) continue;
        if (!bHide)
        {
            Item.GotoState('Pickup');
            Log("START_TEST pickup" @ Item @ Item.Location @ Item.bHidden);
        }
        Item.bHidden=bHide;
        ++N;
    }
    if(N==0) Log("START_TEST no pickups" @ A);
}

function Tick(float DT)
{
    local Pickup Item;
    local vector A;
    local bool bHome;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6 || Level.TimeSeconds<NextAction) return;
    PC=Level.GetLocalPlayerController();
    if(PC==None) return;
    bHome=string(Level.Outer.Name) ~= "CTF-Paydor-Alpha-2";
    if (Step==0)
    {
        Level.Game.StartMatch();
        Log("START_TEST status" @ PC.ConsoleCommand("VULKANMENU STATUS 1"));
        Log("START_TEST restored" @ PC.ConsoleCommand("VULKANMENU STATUS 3"));
        if (bHome) PC.ConsoleCommand("TOGGLESCREENSHOTMODE");
        Viewpoint=Spawn(class'Eye',,,vect(0,0,5300));
        if(Viewpoint==None) { Finish("FAILED camera"); return; }
    }
    NextAction=Level.TimeSeconds+0.55;
    if (Step%2==1)
    {
        PC.ConsoleCommand("SHOT");
        ++Step;
        return;
    }
    if(bHome)
    {
        switch(Step)
        {
            case 0:
            case 18: Aim(vect(2304,-520,258),vect(2208,-516,258)); break;
            case 2:
            case 16: Aim(vect(2386,-565,250),vect(2308,-614,250)); break;
            case 4:
            case 14: Aim(vect(1907,-1344,241),vect(1797,-1372,176)); break;
            case 6:
            case 12: Aim(vect(1792,-1444,235),vect(1752,-1557,239)); break;
            case 8: Aim(vect(1740,-748,222),vect(1626.26,-771.04,216)); break;
            case 10: Reflections(false); break;
            default:
                Reflections(true);
                Disable('Tick');
                PC.ConsoleCommand("open CTF-Magma?Game=XGame.xCTFGame?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False");
                return;
        }
    }
    else if (string(Level.Outer.Name) ~= "CTF-Magma")
    {
        switch(Step)
        {
            case 0:
                foreach DynamicActors(class'Pickup',Item)
                {
                    if(InStr(Caps(string(Item.Class.Name)),"SUPERSHIELD")<0) continue;
                    Shield=Item;
                    break;
                }
                if(Shield==None) { Finish("FAILED shield"); return; }
                Shield.GotoState('Pickup');
                Shield.SetPhysics(PHYS_None);
                Shield.RotationRate=rot(0,0,0);
                Shield.SetRotation(rot(0,0,0));
                A=Shield.Location;
                Aim(A+vect(48,-96,16),A);
                break;
            case 2: Reflections(false); break;
            case 4:
                Reflections(true);
                Health(true,false);
                Aim(vect(0,6124,2442),vect(0,6240,2388)); break;
            case 6: Health(true,true); break;
            case 8:
                Health(false,false);
                Aim(vect(28,-2777,392),vect(28,-2917,337)); break;
            case 10: Health(false,true); break;
            case 12: Aim(vect(96,-3440,1790),vect(90,-3970,1730)); break;
            case 14: Aim(vect(60,-3550,1790),vect(60,-4010,1720)); break;
            case 16: Aim(vect(0,0,5300),vect(0,7500,2050)); break;
            case 18: Aim(vect(12,0,5300),vect(12,7500,2050)); break;
            default: Finish("complete"); return;
        }
    }
    else { Finish("FAILED unexpected map"); return; }
    ++Step;
}
