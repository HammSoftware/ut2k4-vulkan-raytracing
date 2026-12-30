// Isolated HammRoute.Paydor test. Resolve the map card before loading the level.
class Paydor extends Mutator;

const Expected="Six chambers showcase the Vulkan renderer by Hamm Software. Follow the illuminated signs to compare reflections, shadows and motion, then take aim across a field of 1,024 crystals. Explore solo or bring up to five opponents.";

var PlayerController PC;
var Texture Picture;
var string Details;
var int Draws;
var float ShotTime;

function Finish(string Result)
{
    Log("PREVIEW_TEST" @ Result);
    Disable('Tick');
    PC.ConsoleCommand("QUIT");
}

function bool LoadCard()
{
    local array<CacheManager.MapRecord> Records;
    local LevelSummary Summary;
    local int I;

    // Same lookup order as GUI2K4.UT2K4Tab_MainSP.
    class'CacheManager'.static.GetMapList(Records,"DM");
    for (I=0;I<Records.Length;++I)
    {
        if (!(Records[I].MapName ~= "DM-VulkanLab")) continue;
        Details=Records[I].Description;
        Log("PREVIEW_TEST record" @ Records[I].ScreenshotRef @ Details);
        if (!(Records[I].ScreenshotRef ~= "DM-VulkanLab.VulkanLabPreview") || Details!=Expected) return false;
        Picture=Texture(DynamicLoadObject(Records[I].ScreenshotRef,class'Material'));
        if (Picture==None || Picture.USize!=1024 || Picture.VSize!=512) return false;
        Summary=LevelSummary(DynamicLoadObject("DM-VulkanLab.LevelSummary",class'LevelSummary'));
        if (Summary==None || Summary.Title!="Vulkan Lab" || Summary.Screenshot!=Picture || Summary.Description!=Details) return false;
        Log("PREVIEW_TEST summary" @ Summary.Title @ Picture @ Picture.USize @ Picture.VSize);
        return true;
    }
    return false;
}

function DrawCard(HUD Sender, Canvas C)
{
    local float X,Y;
    X=(C.SizeX-1024)*0.5;
    Y=(C.SizeY-704)*0.5;
    C.Reset();
    C.SetClip(C.SizeX,C.SizeY);
    C.Style=1;
    C.SetDrawColor(12,18,29);
    C.DrawTile(Texture'Engine.WhiteSquareTexture',C.SizeX,C.SizeY,0,0,1,1);
    C.SetDrawColor(255,255,255);
    C.SetPos(X,Y);
    C.DrawTile(Picture,1024,512,0,0,1024,512);
    C.SetOrigin(X,Y+536);
    C.SetClip(1024,200);
    C.SetPos(0,0);
    C.Font=class'HUD'.static.GetConsoleFont(C);
    C.Style=ERenderStyle.STY_Alpha;
    C.DrawText(Details);
    C.Reset();
    C.SetClip(C.SizeX,C.SizeY);
    ++Draws;
}

function Tick(float DT)
{
    if (Level.NetMode!=NM_Standalone || Level.TimeSeconds<1.6) return;
    PC=Level.GetLocalPlayerController();
    if (PC==None || PC.myHUD==None) return;
    if (string(Level.Outer.Name) ~= "DM-VulkanLab") { Finish("complete"); return; }
    if (Picture==None)
    {
        Level.Game.StartMatch();
        if (!LoadCard()) { Finish("FAILED map record or preview"); return; }
        PC.myHUD.OnPostRender=DrawCard;
        return;
    }
    if (Draws<24)
    {
        if (Level.TimeSeconds>30.) Finish("FAILED HUD");
        return;
    }
    if (ShotTime==0.)
    {
        Log("PREVIEW_TEST shot" @ Level.Outer.Name @ Draws);
        PC.ConsoleCommand("SHOT");
        ShotTime=Level.TimeSeconds;
        return;
    }
    if (Level.TimeSeconds-ShotTime<0.6) return;
    Disable('Tick');
    PC.ConsoleCommand("open DM-VulkanLab?Game=XGame.xDeathMatch?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False");
}
