// SPDX-License-Identifier: MPL-2.0
// Client-side controls only. All support and settings come from the active
// native RenderDevice. Never call SET, fall back to another driver or invent
// a capable GPU when the status reply is absent or malformed.
class VulkanPanel extends Settings_Tabs;

struct DeviceState
{
    var int WireVersion, Vendor, Features, SR, FG, GI, AO, Mirrors, Bounces;
};

var automated GUILabel Title, Status, HintLine;
var automated GUISectionBackground NvidiaBox, RayBox;
var automated GUISectionBackground PictureBox;
var automated moCheckBox Bloom, Exposure, Cones, Graph, HDR;
var int LookBits;
var bool HasLook;
var int HasHDR;
var automated moComboBox Scaling, Generation, BounceCount;
var automated moCheckBox Indirect, Occlusion, Reflections;
var automated GUIButton Commit;
var int DiscoveryChecks;
var DeviceState Loaded;
var bool bReady, bUpdating;

static function bool HasDriver()
{
    local class<RenderDevice> Driver;
    if (!PlatformIs64Bit())
        return False;
    Driver = class<RenderDevice>(DynamicLoadObject("VulkanDrv.VulkanRenderDevice",class'Class',True));
    return Driver != None;
}

static function string Values(DeviceState S)
{
    local string Result;
    Result = string(S.SR) @ string(S.FG) @ string(S.GI) @ string(S.AO);
    if (S.WireVersion >= 2)
        Result = Result @ S.Mirrors;
    if (S.WireVersion == 3)
        Result = Result @ S.Bounces;
    return Result;
}

static function bool Supported(DeviceState S)
{
    if (S.Vendor <= 0 || S.Vendor > 65535 || S.Features < 0 || S.Features > 1023)
        return False;
    if (S.WireVersion == 1 && S.Features > 511)
        return False;
    if (S.Mirrors != 0 && !(S.Mirrors == 1 && (S.Features & 512) != 0))
        return False;
    if (S.Bounces < 1 || S.Bounces > 4)
        return False;
    // AMD and Intel support the four temporal modes and FSR 2x only.
    if (S.Vendor == 4098 || S.Vendor == 32902)
    {
        if ((S.Features & 72) != 0) return False;
    }
    else if (S.Vendor != 4318 && (S.Features & 127) != 0)
        return False;
    if (S.SR < 0 || S.SR > 5 || (S.SR != 0 && (S.Features & (1 << (S.SR-1))) == 0))
        return False;
    if (S.FG != 0 && S.SR == 0)
        return False;
    if (S.FG != 0 && !(S.FG == 2 && (S.Features & 32) != 0)
                  && !(S.FG == 4 && (S.Features & 64) != 0))
        return False;
    if (S.GI != 0 && !(S.GI == 1 && (S.Features & 128) != 0))
        return False;
    return S.AO == 0 || (S.AO == 1 && (S.Features & 256) != 0);
}

static function string StripEnd(string Reply)
{
    while (Len(Reply) > 0 && (Right(Reply,1) == Chr(13) || Right(Reply,1) == Chr(10)))
        Reply = Left(Reply,Len(Reply)-1);
    return Reply;
}

static function bool ParseStatus(string Reply, out DeviceState S)
{
    local array<string> Parts;
    if (Len(Reply) > 64)
        return False;
    Reply = StripEnd(Reply);
    Split(Reply," ",Parts);
    S.Bounces = 2;
    if (Parts.Length == 9 && Parts[0] == "VKM3")
    {
        S.WireVersion = 3;
        S.Mirrors = int(Parts[7]);
        S.Bounces = int(Parts[8]);
    }
    else if (Parts.Length == 8 && Parts[0] == "VKM2")
    {
        S.WireVersion = 2;
        S.Mirrors = int(Parts[7]);
    }
    else if (Parts.Length == 7 && Parts[0] == "VKM1")
    {
        S.WireVersion = 1;
        S.Mirrors = 0;
    }
    else
        return False;
    S.Vendor = int(Parts[1]);
    S.Features = int(Parts[2]);
    S.SR = int(Parts[3]);
    S.FG = int(Parts[4]);
    S.GI = int(Parts[5]);
    S.AO = int(Parts[6]);
    // Round trip prevents loosely parsed strings, extra spaces and suffixes.
    return Reply == (Parts[0] @ S.Vendor @ S.Features @ Values(S)) && Supported(S);
}

function bool Query(out DeviceState S)
{
    local string Reply;
    if (!HasDriver() || !(GetNativeClassName("Engine.Engine.RenderDevice") ~= "VulkanDrv.VulkanRenderDevice"))
        return False;
    Reply = StripEnd(PlayerOwner().ConsoleCommand("VULKANMENU STATUS 3"));
    if (Reply != "VKM1 INVALID")
        return ParseStatus(Reply, S) && S.WireVersion == 3;
    Reply = StripEnd(PlayerOwner().ConsoleCommand("VULKANMENU STATUS 2"));
    if (Reply == "VKM1 INVALID")
        return ParseStatus(PlayerOwner().ConsoleCommand("VULKANMENU STATUS 1"), S) && S.WireVersion == 1;
    return ParseStatus(Reply, S) && S.WireVersion == 2;
}

function InitComponent(GUIController MyController, GUIComponent MyOwner)
{
    Super.InitComponent(MyController, MyOwner);
    bAlwaysApply = True;
    Scaling.ReadOnly(True);
    Generation.ReadOnly(True);
    BounceCount.ReadOnly(True);
    BounceCount.MyComboBox.MaxVisibleItems = 4;
    Scaling.MyComboBox.MaxVisibleItems = 6;
    Populate();
}

function ShowPanel(bool bShow)
{
    Super.ShowPanel(bShow);
    KillTimer();
    if (bShow && Scaling != None && Scaling.MyComboBox != None)
    {
        Populate();
        // NVIDIA discovery can finish after the options page is opened.
        if (bReady && Loaded.WireVersion==3 && Loaded.Vendor==4318 && (Loaded.Features & 31)==0)
        {
            DiscoveryChecks=40;
            SetTimer(0.5, True);
        }
    }
}

event Timer()
{
    local DeviceState Current;
    if (--DiscoveryChecks <= 0 || !bVisible || !bReady)
    {
        KillTimer();
        return;
    }
    if (!bUpdating && Query(Current) && (Current.Features & 31)!=0)
    {
        KillTimer();
        SyncDiscovery();
    }
}

// Merge newly available scaling modes without discarding pending edits.
function SyncDiscovery()
{
    local DeviceState Old, Draft;
    local int Delta;
    Old=Loaded;
    Draft=Selection();
    Delta=SelectedLook() ^ LookBits;
    Populate();
    if (!bReady) return;
    bUpdating=True;
    if (Draft.GI!=Old.GI) Indirect.Checked(Draft.GI==1);
    if (Draft.AO!=Old.AO) Occlusion.Checked(Draft.AO==1);
    if (Draft.Mirrors!=Old.Mirrors) Reflections.Checked(Draft.Mirrors==1);
    if (Draft.Bounces!=Old.Bounces) BounceCount.SetComponentValue(string(Draft.Bounces),True);
    if ((Delta & 1)!=0) Bloom.Checked(!bool(LookBits & 1));
    if ((Delta & 2)!=0) Exposure.Checked(!bool(LookBits & 2));
    if ((Delta & 4)!=0) Cones.Checked(!bool(LookBits & 4));
    if ((Delta & 8)!=0) Graph.Checked(!bool(LookBits & 8));
    if ((Delta & 16)!=0) HDR.Checked(!bool(LookBits & 16));
    bUpdating=False;
    Edited(None);
}

// The standard tab control explicitly focuses the first item even when
// disabled. Give focus to a usable action whenever the first list is locked.
event bool FocusFirst(GUIComponent Sender)
{
    if (!bReady) return False;
    if ((Loaded.Features & 31)==0)
    {
        if ((Loaded.Features & 128)!=0) return Indirect.FocusFirst(Sender);
        if ((Loaded.Features & 256)!=0) return Occlusion.FocusFirst(Sender);
        if ((Loaded.Features & 512)!=0) return Reflections.FocusFirst(Sender);
        if (HasLook) return Bloom.FocusFirst(Sender);
        return False;
    }
    return Super.FocusFirst(Sender);
}

function SetAvailable(GUIComponent C, bool Enabled)
{
    if (Enabled)
        EnableComponent(C);
    else
        DisableComponent(C);
}

static function bool ReadLook(string Reply, out int Mask, out int CanHDR)
{
    local array<string> Parts;
    Mask=0;
    CanHDR=0;
    Reply=StripEnd(Reply);
    Split(Reply," ",Parts);
    if (Parts.Length!=3 || Parts[0]!="LOOK1" || (Parts[2]!="0" && Parts[2]!="1"))
        return False;
    Mask=int(Parts[1]);
    if (Mask<0 || Mask>31 || Reply!=("LOOK1" @ Mask @ Parts[2]))
    {
        Mask=0;
        return False;
    }
    CanHDR=int(Parts[2]);
    return True;
}

function int SelectedLook()
{
    return int(Bloom.IsChecked()) + 2*int(Exposure.IsChecked()) + 4*int(Cones.IsChecked())
           + 8*int(Graph.IsChecked()) + 16*int(HDR.IsChecked());
}

static function string NativeAA(int Vendor)
{
    if (Vendor == 4098) return "Native AA";
    if (Vendor == 32902) return "XeSS Native AA";
    if (Vendor == 4318) return "DLAA";
    return "Native AA";
}

function ProviderLabels(int Vendor)
{
    local string Section, Resolution, Frames;
    if (Vendor == 4098)
    {
        Section="AMD FidelityFX";
        Resolution="FSR 3.1 / Native AA";
        Frames="FSR Frame Generation";
    }
    else if (Vendor == 32902)
    {
        Section="Intel XeSS";
        Resolution="XeSS / Native AA";
        Frames="FSR Frame Generation";
    }
    else if (Vendor == 4318)
    {
        Section="NVIDIA DLSS";
        Resolution="DLSS Super Resolution / DLAA";
        Frames="NVIDIA Frame Generation";
    }
    else
    {
        Section="Temporal rendering";
        Resolution="Super Resolution";
        Frames="Frame Generation";
    }
    NvidiaBox.Caption=Section;
    Scaling.SetCaption(Resolution);
    Generation.SetCaption(Frames);
}

function Populate()
{
    local DeviceState S;
    bUpdating = True;
    bReady = Query(S);
    if (!bReady)
    {
        S.Features = 0;
        S.SR = 0;
        S.FG = 0;
        S.GI = 0;
        S.AO = 0;
        S.Mirrors = 0;
        S.Bounces = 2;
        if (!HasDriver())
            Status.Caption = "The native Vulkan renderer is not installed.";
        else
            Status.Caption = "Select Vulkan under Display and restart UT2004.";
    }
    else if (S.Features == 0)
        Status.Caption = "Vulkan active at native resolution.";
    else
        Status.Caption = "Active Vulkan settings";
    Loaded = S;
    LookBits=0;
    HasHDR=0;
    HasLook=bReady && ReadLook(PlayerOwner().ConsoleCommand("VULKANMENU LOOK"),LookBits,HasHDR);
    Bloom.Checked(bool(LookBits & 1));
    Exposure.Checked(bool(LookBits & 2));
    Cones.Checked(bool(LookBits & 4));
    Graph.Checked(bool(LookBits & 8));
    HDR.Checked(bool(LookBits & 16));
    SetAvailable(Bloom,HasLook);
    SetAvailable(Exposure,HasLook);
    SetAvailable(Graph,HasLook);
    SetAvailable(Cones,HasLook && S.GI==1);
    SetAvailable(HDR,HasHDR==1);

    if ((S.Features & 127) != 0)
        ProviderLabels(S.Vendor);
    else
        ProviderLabels(0);
    Scaling.ResetComponent();
    Scaling.AddItem("Off",,"0");
    if ((S.Features & 1) != 0)  Scaling.AddItem("Quality",,"1");
    if ((S.Features & 2) != 0)  Scaling.AddItem("Balanced",,"2");
    if ((S.Features & 4) != 0)  Scaling.AddItem("Performance",,"3");
    if ((S.Features & 8) != 0)  Scaling.AddItem("Ultra Performance",,"4");
    if ((S.Features & 16) != 0) Scaling.AddItem(NativeAA(S.Vendor),,"5");
    Scaling.SetComponentValue(S.SR,True);
    Generation.ResetComponent();
    Generation.AddItem("Off",,"0");
    if ((S.Features & 32) != 0) Generation.AddItem("2x",,"2");
    if ((S.Features & 64) != 0) Generation.AddItem("4x",,"4");
    Generation.SetComponentValue(S.FG,True);
    BounceCount.ResetComponent();
    BounceCount.AddItem("1",,"1");
    BounceCount.AddItem("2 (default)",,"2");
    BounceCount.AddItem("3",,"3");
    BounceCount.AddItem("4",,"4");
    BounceCount.SetComponentValue(S.Bounces,True);
    Indirect.Checked(S.GI == 1);
    Occlusion.Checked(S.AO == 1);
    Reflections.Checked(S.Mirrors == 1);
    SetAvailable(Scaling,(S.Features & 31) != 0);
    SetAvailable(Generation,S.SR != 0 && (S.Features & 96) != 0);
    SetAvailable(Indirect,(S.Features & 128) != 0);
    SetAvailable(Occlusion,(S.Features & 256) != 0);
    SetAvailable(Reflections,(S.Features & 512) != 0);
    SetAvailable(BounceCount,S.WireVersion == 3 && S.Mirrors == 1);
    DisableComponent(Commit);
    bUpdating = False;
}

function DeviceState Selection()
{
    local DeviceState S;
    S = Loaded;
    S.SR = int(Scaling.GetExtra());
    S.FG = int(Generation.GetExtra());
    S.GI = int(Indirect.IsChecked());
    S.AO = int(Occlusion.IsChecked());
    S.Mirrors = int(Reflections.IsChecked());
    if (S.WireVersion == 3)
        S.Bounces = int(BounceCount.GetExtra());
    return S;
}

function Edited(GUIComponent Sender)
{
    local DeviceState S;
    if (!bReady || bUpdating)
        return;
    S = Selection();
    if (S.SR == 0 && S.FG != 0)
    {
        Generation.SilentSetIndex(0);
        S.FG = 0;
    }
    SetAvailable(Generation,S.SR != 0 && (S.Features & 96) != 0);
    SetAvailable(BounceCount,S.WireVersion == 3 && S.Mirrors == 1);
    SetAvailable(Cones,HasLook && S.GI==1);
    SetAvailable(Commit,Supported(S) && (Values(S)!=Values(Loaded) || (HasLook && SelectedLook()!=LookBits)));
}

function ResetClicked()
{
    if (!bReady)
        return;
    bUpdating = True;
    Scaling.SilentSetIndex(0);
    Generation.SilentSetIndex(0);
    BounceCount.SetComponentValue("2",True);
    Indirect.Checked(False);
    Occlusion.Checked(False);
    Reflections.Checked(bool(Loaded.Features & 512));
    Bloom.Checked(False);
    Exposure.Checked(False);
    Cones.Checked(False);
    Graph.Checked(False);
    HDR.Checked(False);
    bUpdating = False;
    Edited(None);
}

function bool Clicked(GUIComponent Sender)
{
    local DeviceState Before, Wanted;
    local int WantedLook, CurrentLook;
    local int CanHDR;
    local string Reply;
    if (!bReady || Sender != Commit)
        return False;
    if ((Loaded.Features & 31)==0 && Query(Before) && (Before.Features & 31)!=0)
        SyncDiscovery();
    Wanted = Selection();
    WantedLook=SelectedLook();
    if (!Query(Before) || Before.WireVersion != Loaded.WireVersion
        || Before.Vendor != Loaded.Vendor || Before.Features != Loaded.Features
        || Values(Before) != Values(Loaded) || !Supported(Wanted)
        || (HasLook && (!ReadLook(PlayerOwner().ConsoleCommand("VULKANMENU LOOK"),CurrentLook,CanHDR)
            || CurrentLook!=LookBits || CanHDR!=HasHDR)))
    {
        Populate();
        Status.Caption = "Driver settings changed. Review your selection.";
        return True;
    }
    Reply="VKM" $ Wanted.WireVersion @ "OK";
    if (Values(Wanted)!=Values(Before))
        Reply = StripEnd(PlayerOwner().ConsoleCommand("VULKANMENU APPLY" @ Wanted.WireVersion @ Values(Wanted)));
    if (Reply==("VKM" $ Wanted.WireVersion @ "OK") && HasLook && WantedLook!=LookBits)
    {
        if (StripEnd(PlayerOwner().ConsoleCommand("VULKANMENU LOOK" @ WantedLook))!="LOOK1 OK")
        {
            Populate();
            Status.Caption="Display effects could not be saved. Check the active settings.";
            return True;
        }
    }
    Populate();
    if (Reply == ("VKM" $ Wanted.WireVersion @ "OK") && bReady && Values(Loaded) == Values(Wanted) && LookBits==WantedLook)
        Status.Caption = "Settings applied.";
    else
        Status.Caption = "The renderer did not confirm these settings.";
    return True;
}

defaultproperties
{
    PanelCaption="Vulkan"
    Begin Object Class=GUISectionBackground Name=NvidiaSection
        Caption="NVIDIA DLSS"
        WinTop=0.166
        WinLeft=0.052
        WinWidth=0.896
        WinHeight=0.207
        RenderWeight=0.01
        OnPreDraw=NvidiaSection.InternalPreDraw
    End Object
    NvidiaBox=GUISectionBackground'VulkanMenu.VulkanPanel.NvidiaSection'

    Begin Object Class=GUISectionBackground Name=RaySection
        Caption="Ray Tracing"
        WinTop=0.396
        WinLeft=0.052
        WinWidth=0.437
        WinHeight=0.362
        RenderWeight=0.01
        OnPreDraw=RaySection.InternalPreDraw
    End Object
    RayBox=GUISectionBackground'VulkanMenu.VulkanPanel.RaySection'

    Begin Object Class=GUISectionBackground Name=PictureSection
        Caption="Display"
        WinTop=0.396
        WinLeft=0.511
        WinWidth=0.437
        WinHeight=0.362
        RenderWeight=0.01
        OnPreDraw=PictureSection.InternalPreDraw
    End Object
    PictureBox=GUISectionBackground'VulkanMenu.VulkanPanel.PictureSection'

    Begin Object Class=moCheckBox Name=BloomControl
        Caption="Soft bloom"
        CaptionWidth=0.79
        Hint="Add a subtle halo around bright surfaces and lights."
        WinTop=0.442
        WinLeft=0.545
        WinWidth=0.37
        WinHeight=0.053
        bBoundToParent=True
        bScaleToParent=True
        TabOrder=7
        OnCreateComponent=BloomControl.InternalOnCreateComponent
        OnChange=VulkanPanel.Edited
    End Object
    Bloom=moCheckBox'VulkanMenu.VulkanPanel.BloomControl'

    Begin Object Class=moCheckBox Name=ExposureControl
        Caption="Auto exposure"
        CaptionWidth=0.79
        Hint="Gently adapt to bright streets and dark rooms. Your HUD keeps its original brightness."
        WinTop=0.502
        WinLeft=0.545
        WinWidth=0.37
        WinHeight=0.053
        bBoundToParent=True
        bScaleToParent=True
        TabOrder=8
        OnCreateComponent=ExposureControl.InternalOnCreateComponent
        OnChange=VulkanPanel.Edited
    End Object
    Exposure=moCheckBox'VulkanMenu.VulkanPanel.ExposureControl'

    Begin Object Class=moCheckBox Name=HDRControl
        Caption="HDR output"
        CaptionWidth=0.79
        Hint="Use 16-bit scRGB on compatible displays. Enable HDR in the operating system first."
        WinTop=0.562
        WinLeft=0.545
        WinWidth=0.37
        WinHeight=0.053
        bBoundToParent=True
        bScaleToParent=True
        TabOrder=9
        OnCreateComponent=HDRControl.InternalOnCreateComponent
        OnChange=VulkanPanel.Edited
    End Object
    HDR=moCheckBox'VulkanMenu.VulkanPanel.HDRControl'

    Begin Object Class=moCheckBox Name=GraphControl
        Caption="Frame time graph"
        CaptionWidth=0.79
        Hint="Game frame time in teal and GPU time in gold. The grid marks 17, 33 and 50 milliseconds."
        WinTop=0.622
        WinLeft=0.545
        WinWidth=0.37
        WinHeight=0.053
        bBoundToParent=True
        bScaleToParent=True
        TabOrder=10
        OnCreateComponent=GraphControl.InternalOnCreateComponent
        OnChange=VulkanPanel.Edited
    End Object
    Graph=moCheckBox'VulkanMenu.VulkanPanel.GraphControl'

    Begin Object Class=moCheckBox Name=ConesControl
        Caption="Light shafts"
        CaptionWidth=0.79
        Hint="Add volumetric light to spotlights when RTGI is enabled."
        WinTop=0.682
        WinLeft=0.084
        WinWidth=0.37
        WinHeight=0.053
        bBoundToParent=True
        bScaleToParent=True
        TabOrder=11
        OnCreateComponent=ConesControl.InternalOnCreateComponent
        OnChange=VulkanPanel.Edited
    End Object
    Cones=moCheckBox'VulkanMenu.VulkanPanel.ConesControl'

    Begin Object Class=GUILabel Name=TitleControl
        Caption="Vulkan"
        TextFont="UT2HeaderFont"
        TextColor=(R=255,G=219,B=106,A=255)
        TextAlign=TXTA_Center
        WinTop=0.007
        WinLeft=0.065
        WinWidth=0.87
        WinHeight=0.082
        bBoundToParent=True
        bScaleToParent=True
    End Object
    Title=GUILabel'VulkanMenu.VulkanPanel.TitleControl'

    Begin Object Class=GUILabel Name=StatusControl
        Caption=""
        TextColor=(R=240,G=245,B=255,A=255)
        TextAlign=TXTA_Center
        bMultiLine=True
        WinTop=0.079
        WinLeft=0.065
        WinWidth=0.87
        WinHeight=0.082
        bBoundToParent=True
        bScaleToParent=True
    End Object
    Status=GUILabel'VulkanMenu.VulkanPanel.StatusControl'

    Begin Object Class=moComboBox Name=ScalingControl
        Caption="DLSS Super Resolution / DLAA"
        CaptionWidth=0.56
        Hint="Choose a lower render resolution or anti-aliasing at native resolution."
        WinTop=0.213
        WinLeft=0.155
        WinWidth=0.69
        WinHeight=0.063
        bBoundToParent=True
        bScaleToParent=True
        TabOrder=1
        OnCreateComponent=ScalingControl.InternalOnCreateComponent
        OnChange=VulkanPanel.Edited
    End Object
    Scaling=moComboBox'VulkanMenu.VulkanPanel.ScalingControl'

    Begin Object Class=moComboBox Name=GenerationControl
        Caption="NVIDIA Frame Generation"
        CaptionWidth=0.56
        Hint="Select a temporal mode first. Available multipliers depend on your GPU and driver."
        WinTop=0.292
        WinLeft=0.155
        WinWidth=0.69
        WinHeight=0.063
        bBoundToParent=True
        bScaleToParent=True
        TabOrder=2
        OnCreateComponent=GenerationControl.InternalOnCreateComponent
        OnChange=VulkanPanel.Edited
    End Object
    Generation=moComboBox'VulkanMenu.VulkanPanel.GenerationControl'

    Begin Object Class=moCheckBox Name=IndirectControl
        Caption="Indirect light (RTGI)"
        CaptionWidth=0.80
        Hint="Replace baked lighting on supported surfaces with real-time lights, traced shadows and one diffuse bounce."
        WinTop=0.442
        WinLeft=0.084
        WinWidth=0.37
        WinHeight=0.053
        bBoundToParent=True
        bScaleToParent=True
        TabOrder=3
        OnCreateComponent=IndirectControl.InternalOnCreateComponent
        OnChange=VulkanPanel.Edited
    End Object
    Indirect=moCheckBox'VulkanMenu.VulkanPanel.IndirectControl'

    Begin Object Class=moCheckBox Name=OcclusionControl
        Caption="Contact shadows (RTAO)"
        CaptionWidth=0.80
        Hint="Use ray tracing to shade surfaces where objects meet."
        WinTop=0.502
        WinLeft=0.084
        WinWidth=0.37
        WinHeight=0.053
        bBoundToParent=True
        bScaleToParent=True
        TabOrder=4
        OnCreateComponent=OcclusionControl.InternalOnCreateComponent
        OnChange=VulkanPanel.Edited
    End Object
    Occlusion=moCheckBox'VulkanMenu.VulkanPanel.OcclusionControl'

    Begin Object Class=moCheckBox Name=ReflectionsControl
        Caption="Reflections"
        CaptionWidth=0.80
        Hint="Trace mirrors and environment reflections on supported materials. Works independently of RTGI and RTAO."
        WinTop=0.562
        WinLeft=0.084
        WinWidth=0.37
        WinHeight=0.053
        bBoundToParent=True
        bScaleToParent=True
        TabOrder=5
        OnCreateComponent=ReflectionsControl.InternalOnCreateComponent
        OnChange=VulkanPanel.Edited
    End Object
    Reflections=moCheckBox'VulkanMenu.VulkanPanel.ReflectionsControl'

    Begin Object Class=moComboBox Name=BounceControl
        Caption="Bounces"
        CaptionWidth=0.56
        Hint="One bounce shows the first reflection. More bounces show reflections inside reflections and can reduce frame rate."
        WinTop=0.622
        WinLeft=0.084
        WinWidth=0.37
        WinHeight=0.053
        bBoundToParent=True
        bScaleToParent=True
        TabOrder=6
        OnCreateComponent=BounceControl.InternalOnCreateComponent
        OnChange=VulkanPanel.Edited
    End Object
    BounceCount=moComboBox'VulkanMenu.VulkanPanel.BounceControl'

    Begin Object Class=GUILabel Name=HintLineControl
        Caption="Light shafts require RTGI. HDR requires a compatible display."
        TextAlign=TXTA_Center
        TextColor=(R=190,G=214,B=244,A=255)
        bMultiLine=True
        WinTop=0.771
        WinLeft=0.065
        WinWidth=0.87
        WinHeight=0.067
        bBoundToParent=True
        bScaleToParent=True
    End Object
    HintLine=GUILabel'VulkanMenu.VulkanPanel.HintLineControl'

    Begin Object Class=GUIButton Name=CommitControl
        Caption="Apply"
        Hint="Apply your changes and verify the active settings."
        WinTop=0.845
        WinLeft=0.3775
        WinWidth=0.245
        WinHeight=0.069
        bBoundToParent=True
        bScaleToParent=True
        TabOrder=12
        OnClick=VulkanPanel.Clicked
        OnKeyEvent=CommitControl.InternalOnKeyEvent
    End Object
    Commit=GUIButton'VulkanMenu.VulkanPanel.CommitControl'

}
