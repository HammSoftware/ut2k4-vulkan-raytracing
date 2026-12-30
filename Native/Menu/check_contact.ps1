param([Parameter(Mandatory)][string]$Folder)
$ErrorActionPreference='Stop'
# Fixed 1920x1200 camera in Smoke/Contact.uc. Check narrow lines on
# both table edges and the adjacent sofa sheet separately from broad AO.
Add-Type -AssemblyName System.Drawing
function Get-EdgeContrast($Image, $x1, $y1, $x2, $y2) {
    $values=for ($x=$x1;$x -le $x2;$x+=2) {
        $y=[int][Math]::Round($y1+($y2-$y1)*($x-$x1)/($x2-$x1))
        $c=255
        foreach ($t in -2..2) {$c=[Math]::Min([int]$c,[int]$Image.GetPixel($x,($y+$t)).G)}
        $v=0
        foreach ($t in -8,-7,7,8) {$v+=$Image.GetPixel($x,($y+$t)).G}
        $v/4-$c
    }
    [Math]::Round(($values | Measure-Object -Average).Average,2)
}
foreach($i in 1..5){
    $img=[System.Drawing.Bitmap]::new((Join-Path $Folder "$i.png"))
    try {
        $left=Get-EdgeContrast $img 780 841 879 928
        $right=Get-EdgeContrast $img 1022 898 1190 772
        $sofa=Get-EdgeContrast $img 630 909 736 854
        $c=$img.GetPixel(857,878).G
        $g=$img.GetPixel(854,967).G
        Write-Output "Contact $i left=$left right=$right sofa=$sofa foot=$c carpet=$g"
        if ($left -gt 15 -or $right -gt 14 -or $sofa -gt 14) {throw "Contact outline in capture $i"}
        if ($g-$c -lt 12) {throw "Missing glass foot shadow in capture $i"}
    }finally{$img.Dispose()}
}
