// SPDX-License-Identifier: MPL-2.0
class OptionsPage extends UT2K4SettingsPageOU;

// Preserve all inherited tabs and their localized captions. Append exactly once.
function InitComponent(GUIController MyController, GUIComponent MyOwner)
{
    local int N;
    N = PanelClass.Length;
    if (N > 0 && PanelClass[0] ~= "GUI2K4.UT2K4Tab_DetailSettingsWS"
        && PanelCaption.Length == N && PanelHint.Length == N)
    {
        PanelClass[0] = "VulkanMenu.DisplayPanel";
        PanelClass[N] = "VulkanMenu.VulkanPanel";
        PanelCaption[N] = "Vulkan";
        PanelHint[N] = "DLSS, Frame Generation and Ray Tracing";
    }
    Super.InitComponent(MyController, MyOwner);
}
