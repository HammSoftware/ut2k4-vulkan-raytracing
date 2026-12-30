// Standalone test copy only. Start via test_menu.ps1 -SceneCheck Lighting.
class Paydor extends Mutator;

var PlayerController PC;
var Eye Mount;
var int Step;
var float Next;

function Look(vector P, vector Target)
{
    Mount.SetLocation(P);
    Mount.SetRotation(rotator(Target-P));
    PC.SetViewTarget(Mount);
}

function TravelTo(string MapName)
{
    Disable('Tick');
    PC.ConsoleCommand("open "$MapName$"?Game=XGame.xDeathMatch?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False");
}

function Preset(string Settings)
{
    if(PC.ConsoleCommand("VULKANMENU APPLY 3 1 0 "$Settings$" 4")!="VKM3 OK"){
        Log("LIGHTING_TEST FAILED settings");
        PC.ConsoleCommand("QUIT");
    }
}

function Tick(float DT)
{
    local string MapName;
    local Pickup Item;
    if(Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6 || Level.TimeSeconds<Next)return;
    PC=Level.GetLocalPlayerController();
    if(PC==None)return;
    MapName=string(Level.Outer.Name);
    Next=Level.TimeSeconds+0.8;
    if(Step==0){
        if(InStr(PC.ConsoleCommand("VULKANMENU STATUS 3")," 1 0 1 1 1 4")==-1){
            if(Level.TimeSeconds<45.)return;
            Log("LIGHTING_TEST FAILED profile");
            PC.ConsoleCommand("QUIT");
            return;
        }
        Level.Game.StartMatch();
        Mount=Spawn(class'Eye');
    }
    Log("LIGHTING_TEST" @ MapName @ Step);
    if(MapName ~= "CTF-Paydor-Alpha-2"){
        if(Step==0)Look(vect(145,-1570,192),vect(-97,-1636,208));
        if(Step==1)PC.ConsoleCommand("SHOT");
        if(Step==2)Look(vect(355,-1820,198),vect(-97,-1490,248));
        if(Step==3||Step==5)PC.ConsoleCommand("SHOT");
        if(Step==4)Preset("0 0 0");
        if(Step==6)Preset("1 1 1");
        if(Step==7)TravelTo("DM-Asbestos");
    }else if(MapName ~= "DM-Asbestos"){
        switch(Step){
            case 0: Look(vect(-670,1360,-250),vect(-980,1360,-150));break;
            case 1: case 3: case 5: case 7: PC.ConsoleCommand("SHOT");break;
            case 2: Look(vect(982,300,1024),vect(982,1060,1140));break;
            case 4: Look(vect(1024,630,875),vect(1410,1050,1160));break;
            case 6:
                // In this short run the stock delayed pickup is still sleeping.
                foreach DynamicActors(class'Pickup',Item){
                    if(string(Item.Class.Name) ~= "SuperHealthPack"){
                        Item.GotoState('Pickup');
                        Item.bHidden=False;
                        Log("LIGHTING_TEST Keg" @ Item @ Item.Location);
                    }
                }
                Look(vect(-2850,1225,320),vect(-3067,1225,282));
                break;
            case 8: Look(vect(-670,1360,-250),vect(-980,1360,-150));break;
            case 9: case 11: PC.ConsoleCommand("SHOT");break;
            case 10: Preset("1 1 0");break;
            case 12: Preset("1 1 1");break;
            case 13: TravelTo("DM-VulkanLab");break;
        }
    }else if(MapName ~= "DM-VulkanLab"){
        if(Step==0)Look(vect(-2448,40,65),vect(-2608,274,6));
        if(Step==1||Step==3)PC.ConsoleCommand("SHOT");
        if(Step==2)Look(vect(-2530,-1875,66),vect(-2351,-2200,60));
        if(Step==4){
            Log("LIGHTING_TEST complete");
            Disable('Tick');
            PC.ConsoleCommand("QUIT");
        }
    }
    ++Step;
}
