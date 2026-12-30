class Stills extends Mutator;
var float Wait;
var int Step;
function Tick(float Delta)
{
    local PlayerController PC;
    PC=Level.GetLocalPlayerController();
    if(PC==None)return;
    Wait+=Delta;
    if(Wait<1.6)return;
    Wait=0;
    Step++;
    Log("TRAVELTEST"@Level.Outer.Name@Step@PC.ConsoleCommand("VULKANMENU STATUS 1"));
    if(string(Level.Outer.Name) ~= "DM-VulkanLab"){
        if(Step==1){
            if(InStr(PC.ConsoleCommand("VULKANMENU STATUS 1"),"4318 407")!=-1)
                Log("TRAVELTEST"@PC.ConsoleCommand("VULKANMENU APPLY 1 1 0 1 1"));
            PC.ConsoleCommand("SHOT");
        }
        if(Step==2)PC.ConsoleCommand("SETRES 1280x720w");
        if(Step==3)PC.ConsoleCommand("SHOT");
        if(Step==4)PC.ConsoleCommand("open DM-Rankin?Game=XGame.xDeathMatch?Mutator=HammRoute.Stills?NumBots=1?MinPlayers=1?bAutoNumBots=False");
        if(Step>8)PC.ConsoleCommand("QUIT");
        return;
    }
    if(Step==1)Level.Game.StartMatch();
    if(Step==2)Log("TRAVELPAWN"@PC.Pawn@PC.ViewTarget@PC.Location);
    if(Step==2)PC.ConsoleCommand("SHOT");
    if(Step==3)PC.ConsoleCommand("SETRES 1600x900w");
    if(Step==4)PC.ConsoleCommand("SHOT");
    if(Step>4)PC.ConsoleCommand("QUIT");
}