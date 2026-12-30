// Scratch-only test mutator. The isolated launcher allows the DM-VulkanLab Stills
// URL. It never writes to the distributed HammRoute package or game files.
class Stills extends Mutator;
const QBTN_Cancel = 2;
const QBTN_No = 32;
var PlayerController PC;
var GUIController C;
var OptionsPage Page;
var DisplayPanel Detail;
var VulkanPanel Tab;
var int Step;
var bool bHasVulkan;
var float Wait;
var string FromDevice, ToDevice;

function PostBeginPlay()
{
    Super.PostBeginPlay();
    if (Level.NetMode==NM_Standalone && string(Level.Outer.Name) ~= "DM-VulkanLab")
        Enable('Tick');
}

function StopTest(string Message)
{
    Log("MENU_TEST"@Message);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function bool Choose()
{
    local int I;
    I=Detail.co_RenderDevice.FindIndex(ToDevice,True,True);
    if(I<0)return False;
    Detail.co_RenderDevice.SetIndex(I);
    return True;
}

// Only Cancel and No are allowed. Never trigger the game's own relaunch.
// The outer harness starts the next process via isolated.py after clean exit.
function bool Answer(byte Tag)
{
    local int I;
    local GUIQuestionPage Q;
    Q=GUIQuestionPage(C.ActivePage);
    if(Q==None || (Tag!=QBTN_Cancel && Tag!=QBTN_No))
        return False;
    for(I=0;I<Q.Buttons.Length;I++)
        if(Q.Buttons[I].Tag==Tag)
            return Q.Buttons[I].OnClick(Q.Buttons[I]);
    return False;
}

function Tick(float DT)
{
    local int I;
    if(Level.TimeSeconds<1.6) return;
    if(PC==None)PC=Level.GetLocalPlayerController();
    if(PC==None)return;
    Wait-=DT;
    if(Wait>0.)return;
    Wait=0.46;
    switch(Step)
    {
        case 0:
            Level.Game.StartMatch();
            C=GUIController(PC.Player.GUIController);
            Log("MENU_TEST controller" @ C @ C.GetSettingsPage());
            break;
        case 1:
            if(!C.OpenMenu(C.GetSettingsPage())){StopTest("FAILED open");return;}
            Page=OptionsPage(C.ActivePage);
            break;
        case 2:
            if(Page==None){StopTest("FAILED page");return;}
            Detail=DisplayPanel(Page.c_Tabs.ActiveTab.MyPanel);
            if(Detail==None){StopTest("FAILED display");return;}
            FromDevice=Detail.co_RenderDevice.GetExtra();
            bHasVulkan=class'VulkanPanel'.static.HasDriver();
            if(bHasVulkan)ToDevice="VulkanDrv.VulkanRenderDevice";
            else ToDevice="D3D9Drv.D3D9RenderDevice";
            if(FromDevice~=ToDevice)ToDevice="D3D11Drv.D3D11RenderDevice";
            Log("MENU_TEST selected"@FromDevice@Detail.co_RenderDevice.GetText());
            for(I=0;I<Detail.co_RenderDevice.ItemCount();I++)
                Log("MENU_TEST option"@Detail.co_RenderDevice.GetItem(I));
            if(Detail.co_RenderDevice.ItemCount()!=4+int(bHasVulkan) ||
                ((Detail.co_RenderDevice.FindIndex("VulkanDrv.VulkanRenderDevice",True,True)>=0)!=bHasVulkan))
            {StopTest("FAILED list");return;}
            Detail.co_RenderDevice.MyComboBox.ShowListBox(Detail.co_RenderDevice.MyComboBox);
            break;
        case 3:
            PC.ConsoleCommand("SHOT");
            break;
        case 4:
            Detail.co_RenderDevice.MyComboBox.HideListBox();
            if(!Page.c_Tabs.ActivateTabByName("Vulkan",True)){StopTest("FAILED tab");return;}
            break;
        case 5:
            Tab=VulkanPanel(Page.c_Tabs.ActiveTab.MyPanel);
            if(Tab==None){StopTest("FAILED tab state");return;}
            if(FromDevice~="VulkanDrv.VulkanRenderDevice")
            {
                Log("MENU_TEST reply" @ PC.ConsoleCommand("VULKANMENU STATUS 2"));
                Log("MENU_TEST driver" @ Tab.bReady @ Tab.Loaded.Vendor @ Tab.Loaded.Features @ Tab.Status.Caption);
                Log("MENU_TEST controls" @ Tab.Scaling.MenuState @ Tab.Generation.MenuState @ Tab.Indirect.MenuState @ Tab.Occlusion.MenuState @ Tab.Reflections.MenuState @ Tab.Commit.MenuState);
                if(!Tab.bReady || Tab.Loaded.WireVersion!=3 || Tab.Loaded.Bounces!=2)
                {StopTest("FAILED status");return;}
                if(Tab.Loaded.Mirrors!=0)
                {
                    if(Tab.BounceCount.MenuState==4){StopTest("FAILED disabled bounces");return;}
                    Tab.BounceCount.SetComponentValue("4",True);
                    Tab.Edited(None);
                }
                if((Tab.Loaded.Features & 384)==384 && Tab.Loaded.GI==0 && Tab.Loaded.AO==0)
                {
                    if((Tab.Loaded.Features & 1)!=0)Tab.Scaling.SetComponentValue("1",True);
                    Tab.Indirect.Checked(True);
                    Tab.Occlusion.Checked(True);
                    Tab.Reflections.Checked(False);
                    Tab.Edited(None);
                    if(Tab.Commit.MenuState==4 || !Tab.Commit.OnClick(Tab.Commit))
                    {StopTest("FAILED click");return;}
                    Log("MENU_TEST applied" @ PC.ConsoleCommand("VULKANMENU STATUS 2") @ Tab.Status.Caption);
                    if(Tab.Loaded.GI!=1 || Tab.Loaded.AO!=1 || Tab.Loaded.Mirrors!=0 || Tab.BounceCount.MenuState!=4)
                    {StopTest("FAILED apply");return;}
                    Log("MENU_TEST saved bounces" @ Tab.Loaded.Bounces);
                }
            }
            if((Tab.Loaded.Features==0) && (Tab.Scaling.MenuState!=4 || Tab.Generation.MenuState!=4
                || Tab.Indirect.MenuState!=4 || Tab.Occlusion.MenuState!=4 || Tab.Reflections.MenuState!=4 || Tab.Commit.MenuState!=4))
            {StopTest("FAILED enabled");return;}
            if(Tab.Loaded.Features==0)Log("MENU_TEST locked"@Tab.Status.Caption);
            break;
        case 6:
            // APPLY may recreate readback buffers. Wait until the next frame.
            PC.ConsoleCommand("SHOT");
            break;
        case 7:
            if(Tab.bReady && Tab.Loaded.SR>0)
            {
                Tab.Scaling.MyComboBox.ShowListBox(Tab.Scaling.MyComboBox);
                Step=70;
                return;
            }
            Step=72;
            return;
        case 70:
            PC.ConsoleCommand("SHOT");
            break;
        case 71:
            Tab.Scaling.MyComboBox.HideListBox();
            break;
        case 72:
            Step=7;
            if(!Page.c_Tabs.ActivateTabByPanel(Detail,True)){StopTest("FAILED return");return;}
            break;
        case 8:
            if(!Choose()){StopTest("FAILED select");return;}
            break;
        case 9:
            if(GUIQuestionPage(C.ActivePage)==None){StopTest("FAILED prompt");return;}
            Log("MENU_TEST prompt"@Detail.sRenDev);
            PC.ConsoleCommand("SHOT");
            break;
        case 10:
            if(!Answer(QBTN_Cancel)){StopTest("FAILED cancel");return;}
            break;
        case 11:
            Log("MENU_TEST restored"@Detail.sRenDev@Detail.co_RenderDevice.GetExtra());
            if(!(Detail.sRenDev~=FromDevice) || !(Detail.co_RenderDevice.GetExtra()~=FromDevice))
            {StopTest("FAILED restored");return;}
            if(!Choose()){StopTest("FAILED reselect");return;}
            break;
        case 12:
            if(!Answer(QBTN_No)){StopTest("FAILED later");return;}
            break;
        case 13:
            if(!(Detail.sRenDev~=ToDevice)){StopTest("FAILED pending");return;}
            Page.BackButtonClicked();
            StopTest("END"@ToDevice);
            return;
    }
    Step++;
}
