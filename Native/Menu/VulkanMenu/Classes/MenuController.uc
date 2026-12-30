// SPDX-License-Identifier: MPL-2.0
// Stock main and mid-game menus call GetSettingsPage(). No global hooks.
class MenuController extends UT2K4GUIController;

const Developer = "Hamm Software";
const Homepage = "https://www.hamm-software.com";

event InitializeController()
{
    Super.InitializeController();
    if (Master != None)
        Master.AddInteraction("VulkanMenu.MirrorPoses");
}

static simulated function string GetSettingsPage()
{
    return "VulkanMenu.OptionsPage";
}
