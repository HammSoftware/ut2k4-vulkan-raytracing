// SPDX-License-Identifier: MPL-2.0
// Record the actual display selector and the Vulkan tab from a private profile.
class Paydor extends Mutator;

var PlayerController PC;
var GUIController C;
var OptionsPage Page;
var DisplayPanel Detail;
var VulkanPanel Tab;
var int Step;
var float Wait;

function Finish(string Reason)
{
    Log("RELEASEMENU_TEST" @ Reason);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function Tick(float DT)
{
    local string Status;
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<2.) return;
    if (PC==None) PC=Level.GetLocalPlayerController();
    if (PC==None) return;
    Wait-=DT;
    if (Wait>0.) return;
    Wait=0.85;
    switch(Step)
    {
        case 0:
            Level.Game.StartMatch();
            C=GUIController(PC.Player.GUIController);
            break;
        case 1:
            Status=PC.ConsoleCommand("VULKANMENU STATUS 3");
            Log("RELEASEMENU_TEST renderer" @ Status);
            if (Right(Status,11)!="5 2 1 1 1 4" && Right(Status,11)!="1 2 1 1 1 4")
            {
                // Vulkan restores the saved preset once NGX discovery completes.
                if (Level.TimeSeconds>30.) Finish("FAILED settings");
                return;
            }
            if (!C.OpenMenu(C.GetSettingsPage())) { Finish("FAILED open"); return; }
            Page=OptionsPage(C.ActivePage);
            break;
        case 2:
            if (Page==None) { Finish("FAILED page"); return; }
            Detail=DisplayPanel(Page.c_Tabs.ActiveTab.MyPanel);
            if (Detail==None || !(Detail.co_RenderDevice.GetExtra() ~= "VulkanDrv.VulkanRenderDevice"))
            { Finish("FAILED driver"); return; }
            Detail.co_RenderDevice.MyComboBox.ShowListBox(Detail.co_RenderDevice.MyComboBox);
            break;
        case 3:
            Log("RELEASEMENU_TEST shot Display");
            PC.ConsoleCommand("SHOT");
            break;
        case 4:
            Detail.co_RenderDevice.MyComboBox.HideListBox();
            if (!Page.c_Tabs.ActivateTabByName("Vulkan",True)) { Finish("FAILED tab"); return; }
            break;
        case 5:
            Tab=VulkanPanel(Page.c_Tabs.ActiveTab.MyPanel);
            if (Tab==None || !Tab.bReady) { Finish("FAILED device state"); return; }
            Log("RELEASEMENU_TEST shot Vulkan" @ Tab.Status.Caption);
            PC.ConsoleCommand("SHOT");
            break;
        case 6:
            Finish("complete");
            break;
    }
    ++Step;
}
