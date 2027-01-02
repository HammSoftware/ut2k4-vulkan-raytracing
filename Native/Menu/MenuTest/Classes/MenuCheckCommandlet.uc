// Offline checks in the compiler's command-line environment. No viewport,
// game, editor, native renderer, settings writes or fabricated status provider.
class MenuCheckCommandlet extends Commandlet;

var int Checks, Failures;

function Expect(bool Condition, string Description)
{
    Checks++;
    if (!Condition)
    {
        Failures++;
        Log("Failed" @ Description);
    }
}

event int Main(string Parms)
{
    local VulkanPanel.DeviceState S;
    local MirrorPoses P;
    local int Mask, CanHDR;
    Expect(class'VulkanPanel'.static.ReadLook("LOOK1 31 1",Mask,CanHDR) && Mask==31 && CanHDR==1, "all display controls");
    Expect(class'VulkanPanel'.static.ReadLook("LOOK1 0 0",Mask,CanHDR) && Mask==0 && CanHDR==0, "SDR defaults");
    Expect(!class'VulkanPanel'.static.ReadLook("LOOK1 32 0",Mask,CanHDR), "unknown display control");
    Expect(!class'VulkanPanel'.static.ReadLook("LOOK1 05 0",Mask,CanHDR), "noncanonical display control");
    Expect(!class'VulkanPanel'.static.ReadLook("LOOK1 2 2",Mask,CanHDR), "invalid HDR capability");
    Expect(!class'VulkanPanel'.static.ReadLook("VKM1 INVALID",Mask,CanHDR), "legacy driver");
    P=new(None) class'MirrorPoses';
    P.BeginPulses();
    Expect(P.PulseAge('HitA',10.)==0., "first light");
    Expect(P.PulseAge('HitB',11.)==0., "second light");
    P.BeginPulses();
    Expect(P.PulseAge('HitC',12.)==0., "new effect before existing ones");
    Expect(P.PulseAge('HitB',12.)==1., "retained light across draws");
    P.BeginPulses();
    Expect(P.PulseAge('HitB',13.)==2., "reordered effect");
    Expect(P.PulseAge('HitA',13.)==0., "reuse of an expired name");
    P.BeginPulses();
    P.BeginPulses();
    Expect(P.Pulses.Length==0, "empty combat frame clears history");
    P.PulseAge('HitB',20.);
    P.NotifyLevelChange();
    Expect(P.PulseAge('HitB',1.)==0., "travel resets light timing");

    Expect(class'MenuController'.static.GetSettingsPage() == "VulkanMenu.OptionsPage", "settings page");
    Expect(class'OptionsPage'.default.PanelClass.Length == 7, "standard tabs");
    Expect(class'OptionsPage'.default.PanelClass[0] ~= "GUI2K4.UT2K4Tab_DetailSettingsWS", "display tab");
    Expect(class'OptionsPage'.default.PanelCaption.Length == 7 && class'OptionsPage'.default.PanelHint.Length == 7, "tab text");
    Expect(!class'VulkanPanel'.static.HasDriver(), "absent VulkanDrv in isolated test");
    Expect(class'VulkanPanel'.static.ParseStatus("VKM3 4318 1023 5 4 1 1 1 4",S), "all flags with four bounces");
    Expect(S.WireVersion == 3 && S.Bounces == 4 && class'VulkanPanel'.static.Values(S) == "5 4 1 1 1 4", "round trip v3");
    Expect(class'VulkanPanel'.static.ParseStatus("VKM3 4098 512 0 0 0 0 1 1",S), "one bounce");
    Expect(class'VulkanPanel'.static.ParseStatus("VKM3 4098 512 0 0 0 0 0 3",S) && S.Bounces == 3, "disabled reflections retain selection");
    Expect(class'VulkanPanel'.static.ParseStatus("VKM3 4098 0 0 0 0 0 0 2",S), "no ray tracing support");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM3 4098 0 0 0 0 0 1 2",S), "unsupported reflections");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM3 4098 512 0 0 0 0 1",S), "missing bounces");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM3 4098 512 0 0 0 0 1 0",S), "zero bounces");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM3 4098 512 0 0 0 0 1 5",S), "too many bounces");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM3 4098 512 0 0 0 0 1 01",S), "noncanonical bounces");
    Expect(class'VulkanPanel'.static.ParseStatus("VKM2 4318 1023 5 4 1 1 1",S), "all flags with reflections");
    Expect(S.WireVersion == 2 && S.Mirrors == 1 && S.Bounces == 2 && class'VulkanPanel'.static.Values(S) == "5 4 1 1 1", "round trip v2");
    Expect(class'VulkanPanel'.static.ParseStatus("VKM2 4098 512 0 0 0 0 1",S), "reflections only");
    Expect(class'VulkanPanel'.static.ParseStatus("VKM2 4098 896 0 0 1 1 0",S), "lighting without reflections");
    Expect(class'VulkanPanel'.static.ParseStatus("VKM2 4098 0 0 0 0 0 0",S), "all disabled");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM2 4318 511 0 0 0 0 1",S), "reflections unavailable");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM2 4318 512 0 0 0 0 2",S), "invalid reflection mode");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM2 4318 512 0 0 0 0",S), "missing reflection mode");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM2 4318 512 0 0 0 0 1x",S), "malformed reflection mode");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM2 4318 1024 0 0 0 0 0",S), "unknown v2 bits");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM1 4318 0 0 0 0 0 0",S), "extra v1 field");
    Expect(class'VulkanPanel'.static.ParseStatus("VKM1 4318 511 5 4 1 1",S), "all flags");
    Expect(S.WireVersion == 1 && S.Mirrors == 0 && S.Bounces == 2 && class'VulkanPanel'.static.Values(S) == "5 4 1 1", "round trip");
    Expect(class'VulkanPanel'.static.ParseStatus("VKM1 4318 33 1 2 0 0"$Chr(13)$Chr(10),S), "2x and quality");
    Expect(class'VulkanPanel'.static.ParseStatus("VKM1 4098 384 0 0 1 1",S), "RT only");
    Expect(class'VulkanPanel'.static.ParseStatus("VKM1 4318 0 0 0 0 0",S), "no features");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM1 4098 64 0 4 0 0",S), "non NVIDIA 4x");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM1 4318 33 0 2 0 0",S), "no FG without DLSS");
    Expect(class'VulkanPanel'.static.ParseStatus("VKM3 4098 951 5 2 1 1 1 3",S), "AMD FSR Native AA and FG");
    Expect(class'VulkanPanel'.static.ParseStatus("VKM3 32902 55 2 2 0 0 0 2",S), "Intel XeSS and FSR FG");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM3 32902 65 1 4 0 0 0 2",S), "no Intel 4x");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM3 12345 1 1 0 0 0 0 2",S), "unknown adapter SR");
    Expect(class'VulkanPanel'.static.NativeAA(4098)=="Native AA", "AMD label");
    Expect(class'VulkanPanel'.static.NativeAA(32902)=="XeSS Native AA", "Intel label");
    Expect(class'VulkanPanel'.static.NativeAA(4318)=="DLAA", "NVIDIA label");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM1 4318 32 0 4 0 0",S), "4x on 2x-only device");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM1 4318 127 0 3 0 0",S), "unknown FG mode");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM1 4318 15 5 0 0 0",S), "DLAA unavailable");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM1 4318 256 0 0 1 0",S), "GI unavailable");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM1 4318 128 0 0 0 1",S), "AO unavailable");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM1 4318 512 0 0 0 0",S), "unknown bits");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM1 4318 32 0 2 0 0 more",S), "trailing data");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM1 4318 32 0 2 0 x",S), "invalid number");
    Expect(!class'VulkanPanel'.static.ParseStatus("VKM1 4318 32 0 2 0",S), "missing field");
    Expect(!class'VulkanPanel'.static.ParseStatus("",S), "no response");
    Log("VulkanMenu checks" @ Checks @ "failures" @ Failures);
    return Failures;
}

defaultproperties
{
    IsServer=False
    IsClient=False
    IsEditor=False
    ShowErrorCount=True
}
