// SPDX-License-Identifier: MPL-2.0
class DisplayPanel extends UT2K4Tab_DetailSettingsWS;

// Stock Win64 builds construct the standard list inside InitializeCombos.
// Add the real RenderDevice class as the item's extra data, exactly as the
// existing selection / restart path expects. Do not select or switch here.
function InitializeCombos()
{
    local bool OldIgnore;
    Super.InitializeCombos();
    if (!class'VulkanPanel'.static.HasDriver())
        return;

    // The closed field uses a larger font than its dropdown rows.
    // Leave room for the complete versioned name and the arrow button.
    co_RenderDevice.CaptionWidth = 0.39;
    OldIgnore = bIgnoreChange;
    bIgnoreChange = True;
    if (co_RenderDevice.FindIndex("VulkanDrv.VulkanRenderDevice",True,True) < 0)
        co_RenderDevice.AddItem("Vulkan @VERSION@",,"VulkanDrv.VulkanRenderDevice");
    bIgnoreChange = OldIgnore;
}
