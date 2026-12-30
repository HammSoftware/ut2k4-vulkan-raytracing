// Same camera height at 16:9, 21:9 and 32:9. Use UE2's own Horizontal+.
class Paydor extends Mutator;

var PlayerController PC;
var Eye Mount;
var int Step;
var float Next;

function Tick(float DT)
{
    local GUIController C;
    local OptionsPage Page;
    local VulkanPanel Tab;
    if(Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6 || Level.TimeSeconds<Next) return;
    PC=Level.GetLocalPlayerController();
    if(PC==None) return;
    C=GUIController(PC.Player.GUIController);
    Next=Level.TimeSeconds+0.9;
    switch(Step)
    {
        case 0:
            Level.Game.StartMatch();
            if(PC.Pawn!=None) PC.Pawn.ShieldStrength=88;
            Log("WIDE_TEST profile" @ PC.ConsoleCommand("VULKANMENU STATUS 1"));
            Mount=Spawn(class'Eye',,,vect(-3400,2787,110),rot(130,-4450,0));
            PC.SetViewTarget(Mount);
            Log("WIDE_TEST scale" @ PC.ConsoleCommand("get Engine.PlayerController HorizPlusFOVScale"));
            break;
        case 1:
        case 3:
        case 5:
            // SETRES replaces the device. Wait for the saved profile on
            // each new viewport and give temporal reconstruction time.
            if(InStr(PC.ConsoleCommand("VULKANMENU STATUS 3")," 1 0 1 1 1 4")==-1)
            {
                if(Level.TimeSeconds<65.)return;
                Log("WIDE_TEST FAILED profile");
                PC.ConsoleCommand("QUIT");
                return;
            }
            Log("WIDE_TEST view" @ PC.ConsoleCommand("GETCURRENTRES") @ PC.FOVAngle);
            PC.ConsoleCommand("SHOT");
            break;
        case 2: PC.ConsoleCommand("SETRES 2560x1080w");break;
        case 4: PC.ConsoleCommand("SETRES 3840x1080w");break;
        case 6:
            if(C==None || !C.OpenMenu(C.GetSettingsPage())){Log("WIDE_TEST FAILED settings");PC.ConsoleCommand("QUIT");}
            break;
        case 7:
            Page=OptionsPage(C.ActivePage);
            if(Page==None || !Page.c_Tabs.ActivateTabByName("Vulkan",True))
            {Log("WIDE_TEST FAILED tab");PC.ConsoleCommand("QUIT");}
            break;
        case 8:
            Page=OptionsPage(C.ActivePage);
            Tab=VulkanPanel(Page.c_Tabs.ActiveTab.MyPanel);
            if(Tab==None || !Tab.bReady || Tab.Loaded.Bounces!=4)
            {Log("WIDE_TEST FAILED reflection menu");PC.ConsoleCommand("QUIT");return;}
            Tab.BounceCount.MyComboBox.ShowListBox(Tab.BounceCount.MyComboBox);
            break;
        case 9: PC.ConsoleCommand("SHOT");break;
        default:
            Log("WIDE_TEST complete");
            Disable('Tick');
            PC.ConsoleCommand("QUIT");
    }
    ++Step;
}
