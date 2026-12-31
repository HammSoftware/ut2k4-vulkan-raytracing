# Windows PowerShell 5.1. No direct game/editor launch. Local, muted, inactive desktop only.
# Example: .\test_menu.ps1 -GameRoot D:\UT2004 -StartRenderer Anti -NativeDriver -WithDLSS -VerifyRestart
# Sky motion: .\test_menu.ps1 -GameRoot D:\UT2004 -SkyDriver ..\..\build\Native\VulkanDrv.dll
# NVIDIA FG 2x: .\test_menu.ps1 -GameRoot D:\UT2004 -FrameDriver ..\..\build\Native\VulkanDrv.dll
# Impacts and HUD: .\test_menu.ps1 -GameRoot D:\UT2004 -WeaponsDriver ..\..\build\Native\VulkanDrv.dll -WeaponVulkanOnly -WeaponsBalancedFG
# Ray-traced panel: .\test_menu.ps1 -GameRoot D:\UT2004 -MirrorDriver ..\..\build\Native\VulkanDrv.dll
# World materials and shadows: .\test_menu.ps1 -GameRoot D:\UT2004 -PaydorLighting -WithDLSS
# Vulkan Lab noise: .\test_menu.ps1 -GameRoot D:\UT2004 -StartupDriver ..\..\build\Native\VulkanDrv.dll -SceneCheck Noise
# Icetomb, Adara and Osiris: .\test_menu.ps1 -GameRoot D:\UT2004 -StartupDriver ..\..\build\Native\VulkanDrv.dll -SceneCheck Detail -DetailReference
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$GameRoot,
    [ValidateSet('D3D11','Anti')][string]$StartRenderer='D3D11',
    [string]$SkyDriver,
    [string]$StartupDriver,
    [string]$BenchmarkMenu,
    [switch]$Shield,
    [switch]$ImpactSeries,
    [switch]$LabImpacts,
    [switch]$LabLowThreshold,
    [ValidateSet(1080,1200)][int]$LabHeight=1080,
    [switch]$DistantImpacts,
    [switch]$Materials,
    [switch]$Performance,
    [switch]$Turns,
    [switch]$Interiors,
    [switch]$Road,
    [switch]$Grass,
    [switch]$PerformanceFG2,
    [ValidateSet('Full','Single','NoReflections','NoGI','Raster','MirrorOnly')][string]$PerformanceRays='Full',
    [ValidateSet('Wide','Glow','Held','TV','Lighting','Noise','Preview','LabSign','Fireflies','Water','Showcase','Foundry','Sweep','Sparks','Basins','Tour','Detail','Pads','Room','Contact','Court','Skin','Optics','Combat','Ammo','Seams','Rates','Sight','Joinery','Edges','LabMatch','Furniture','Interieur','Wohnwelt','Werkraum','Keller','ReleaseMenu','ReleaseLab','ReleaseMaps')][string]$SceneCheck,
    [switch]$DisplayFirst,
    [switch]$DetailReference,
    [switch]$DetailFG2,
    [switch]$DetailSpawn,
    [string[]]$TourMaps,
    [ValidateRange(1,12)][int]$TourBatchSize=10,
    [string]$TourResume,
    [string]$AlphaRoot,
    [string]$PaydorDriver,
    [switch]$PaydorLighting,
    [string]$FrameDriver,
    [switch]$FrameOverlays,
    [switch]$FrameSurfaces,
    [switch]$MagmaTravel,
    [string]$MirrorDriver,
    [switch]$MirrorLighting,
    [string]$WeaponsDriver,
    [switch]$WeaponVulkanOnly,
    [switch]$Weapons4K,
    [switch]$WeaponsBalancedFG,
    [switch]$Paydor,[switch]$Travel,[switch]$NativeDriver,[switch]$WithDLSS,[switch]$VerifyRestart,[switch]$KeepScratch
)
$ErrorActionPreference='Stop'
if ($DistantImpacts -or $LabImpacts) {$ImpactSeries=$true}
if ($SceneCheck -ne 'Tour' -and ($TourMaps -or $TourResume -or $PSBoundParameters.ContainsKey('TourBatchSize'))) {throw 'Use -SceneCheck Tour for map selection or resume.'}
if ($SceneCheck -eq 'Tour' -and $AlphaRoot) {throw 'The tour uses only installed maps.'}
if (($DetailReference -or $DetailFG2 -or $DetailSpawn) -and $SceneCheck -ne 'Detail') {throw 'Use -DetailReference, -DetailFG2 and -DetailSpawn only with -SceneCheck Detail.'}
if ($DisplayFirst -and $SceneCheck -ne 'Furniture') {throw 'Use -DisplayFirst with -SceneCheck Furniture.'}
if ($LabLowThreshold -and !$LabImpacts) {throw '-LabLowThreshold needs -LabImpacts.'}
if ($SceneCheck -and (!$StartupDriver -or $ImpactSeries -or $Shield -or $Materials -or $Performance)) {throw 'Use -SceneCheck with -StartupDriver alone.'}
if ($AlphaRoot -and !$StartupDriver) {throw 'Specify -StartupDriver with -AlphaRoot.'}
if ($Turns -and !$Performance) {throw 'Use -Turns with -Performance.'}
if ($Interiors -and (!$Performance -or $Turns)) {throw 'Use -Interiors with -Performance and without -Turns.'}
if ($Road -and (!$Performance -or $Turns -or $Interiors)) {throw 'Use -Road with -Performance alone.'}
if ($Grass -and (!$Performance -or $Turns -or $Interiors -or $Road)) {throw 'Use -Grass with -Performance alone.'}
if ($PerformanceRays -ne 'Full' -and !$Performance) {throw 'Use -PerformanceRays with -Performance.'}
if ($PerformanceFG2 -and !$Performance) {throw 'Use -PerformanceFG2 with -Performance.'}
if ($Performance -and (!$StartupDriver -or $ImpactSeries -or $Shield -or $Materials)) {throw 'Use -Performance with -StartupDriver alone.'}
if ($BenchmarkMenu -and ((!$Performance -and $SceneCheck -notin 'Tour','Detail','Pads','Room','Contact','Court','Skin','Optics','Combat','Ammo','Seams','Rates','Sight','Joinery','Edges','LabMatch','Furniture','Interieur','Wohnwelt','Werkraum','Keller') -or [IO.Path]::GetFileName($BenchmarkMenu) -ne 'VulkanMenu.u')) {throw 'Use -BenchmarkMenu with -Performance or a Tour, Detail, Pads, Room, Court, Skin, Contact, Optics, Combat, Ammo, Seams, Rates, Sight, Joinery, Edges, LabMatch, Furniture, Interieur, Wohnwelt, Werkraum or Keller scene check and a matching VulkanMenu.u.'}
if (($Shield -or $ImpactSeries -or $Materials) -and !$StartupDriver) {throw 'Specify -StartupDriver for these tests.'}
if ($ImpactSeries -and ($Shield -or $Materials)) {throw 'Run the impact series separately.'}
if ($Materials) {$Shield=$true}
if ($StartupDriver) {
    if ($FrameDriver -or $SkyDriver -or $MagmaTravel -or $PaydorDriver -or $PaydorLighting) {throw 'Separate startup test required.'}
    $SkyDriver=$StartupDriver
}
if ($MagmaTravel) {$FrameSurfaces=$true}
if ($FrameSurfaces) {$FrameOverlays=$true}
if ($FrameOverlays -and !$FrameDriver) {throw '-FrameOverlays erfordert -FrameDriver.'}
if ($MirrorDriver) {
    if ($Travel -or $Paydor -or $SkyDriver -or $FrameDriver -or $WeaponsDriver) {throw 'Separater Spiegeltest erforderlich.'}
    $MirrorDriver=(Resolve-Path -LiteralPath $MirrorDriver).ProviderPath
    $NativeDriver=$true
}
if ($FrameDriver) {
    if ($SkyDriver -or $WeaponsDriver -or $Travel) {throw 'Separater Frame-Generation-Test erforderlich.'}
    $SkyDriver=$FrameDriver
}
if ($WeaponsBalancedFG) {
    if (!$WeaponsDriver) {throw '-WeaponsBalancedFG erfordert -WeaponsDriver.'}
    $WithDLSS=$true
}
if ($WeaponsDriver) {
    if ($Travel -or $Paydor -or $SkyDriver) {throw 'Separate Waffentests erforderlich.'}
    $WeaponsDriver=(Resolve-Path -LiteralPath $WeaponsDriver).ProviderPath
    $NativeDriver=$true
}
if ($SkyDriver) {
    $Paydor=$true
    $WithDLSS=$true
    $SkyDriver=(Resolve-Path -LiteralPath $SkyDriver).ProviderPath
}
if ($PaydorDriver -or $PaydorLighting) {
    if ($SkyDriver -or $MirrorDriver -or $WeaponsDriver) {throw 'Separater Paydor-Test erforderlich.'}
    $Paydor=$true
    if ($PaydorDriver) {$PaydorDriver=(Resolve-Path -LiteralPath $PaydorDriver).ProviderPath}
}
if ($Travel -and $Paydor) {throw '-Travel und -Paydor können nicht gleichzeitig ausgeführt werden.'}
if ($Paydor) {$NativeDriver=$true; $StartRenderer='D3D11'}
if ($Travel -and !$NativeDriver) {throw '-Travel erfordert -NativeDriver.'}
if ($WithDLSS -and !$NativeDriver) {throw '-WithDLSS erfordert -NativeDriver.'}
$classes=@{Anti='AntiDrv.AntiRenderDevice';D3D11='D3D11Drv.D3D11RenderDevice';D3D9='D3D9Drv.D3D9RenderDevice';Vulkan='VulkanDrv.VulkanRenderDevice'}
$version=(Get-Content -LiteralPath "$PSScriptRoot\..\..\VERSION" -Raw -Encoding ASCII).Trim()
$titles=@{Anti='Anti (OpenGL 3.x)';D3D11='Direct 3D 11';D3D9='Direct 3D 9';Vulkan="Vulkan $version"}
function Assert-Idle {
    if (Get-Process UT2004*,UnrealEd* -ErrorAction SilentlyContinue) {throw 'UT2004 oder UnrealEd läuft. Test übersprungen.'}
}
Assert-Idle
$root=[IO.Path]::GetFullPath("$PSScriptRoot\..\..")
$game=(Resolve-Path -LiteralPath $GameRoot).ProviderPath.TrimEnd('\')
if ($game -match '[\r\n]') {throw 'Ungültiger Spielpfad.'}
$source="$game\System"
$base=[IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd('\')
$name='UT-Menu-'+[guid]::NewGuid().ToString('N')+'-Bench'
$scratch=Join-Path $base $name
$sys="$scratch\System"
if (($scratch+'\').StartsWith($game+'\',[StringComparison]::OrdinalIgnoreCase)) {throw 'Unzulässiges Testverzeichnis.'}
function Clear-PrivateCopy {
    $expected=[IO.Path]::Combine($base,$name)
    if ($name -cnotmatch '^UT-Menu-[0-9a-f]{32}-Bench$' -or
        (Get-Item -LiteralPath $scratch).FullName -cne $expected) {throw 'Unsicheres Testverzeichnis.'}
    $queue=[Collections.Generic.Queue[string]]::new()
    $dirs=[Collections.Generic.Stack[string]]::new()
    $files=[Collections.Generic.List[string]]::new()
    $queue.Enqueue($expected)
    while($queue.Count) {
        $path=$queue.Dequeue()
        if([IO.File]::GetAttributes($path) -band [IO.FileAttributes]::ReparsePoint) {throw 'Verknüpfung im Testverzeichnis.'}
        $dirs.Push($path)
        foreach($item in ([IO.DirectoryInfo]::new($path)).EnumerateFileSystemInfos()) {
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {throw 'Verknüpfung im Testverzeichnis.'}
            if ($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::Directory)) {$queue.Enqueue($item.FullName)}
            else {$files.Add($item.FullName)}
        }
    }
    foreach($file in $files) {[IO.File]::Delete($file)}
    while($dirs.Count) {
        $empty=$dirs.Pop()
        # A just-exited driver helper may still hold its working directory.
        for($retry=0;;++$retry) {
            try {[IO.Directory]::Delete($empty); break}
            catch [IO.IOException] {
                if ($retry -ge 40) {throw}
                Start-Sleep -Milliseconds 150
            }
        }
    }
}
function Read-Device {
    $section=''
    $found=@()
    foreach ($line in (Get-Content -LiteralPath "$sys\MenuBench.ini" -Encoding Default)) {
        if ($line -match '^\[(.+)\]\s*$') {$section=$Matches[1]}
        if ($section -eq 'Engine.Engine' -and $line -match '^RenderDevice=(.+)$') {$found+=$Matches[1].Trim()}
    }
    if ($found.Count -ne 1) {throw 'Keine eindeutige RenderDevice-Klasse.'}
    return $found[0]
}
function Compare-PaydorImages([string]$reference,[string]$candidate) {
    # Animated objects can move independently. Report sparse RGB distances
    # rather than treating pixel-perfect equality as a pass criterion.
    $a=[Drawing.Bitmap]::new($reference)
    $b=$null
    try {
        $b=[Drawing.Bitmap]::new($candidate)
        if ($a.Width -ne $b.Width -or $a.Height -ne $b.Height -or $a.Width -lt 100 -or $a.Height -lt 100) {
            throw 'Die Bildabmessungen stimmen nicht überein.'
        }
        $scores=@()
        $black=0; $samples=0
        foreach ($third in 0,1,2) {
            $diff=0; $n=0
            for ($y=8+[int]($a.Height*$third/3); $y -lt $a.Height*($third+1)/3; $y+=24) {
                for ($x=8; $x -lt $a.Width; $x+=24) {
                    $left=$a.GetPixel($x,$y); $right=$b.GetPixel($x,$y)
                    $diff+=[Math]::Abs([int]$left.R-$right.R)+[Math]::Abs([int]$left.G-$right.G)+[Math]::Abs([int]$left.B-$right.B)
                    if ($right.R -lt 5 -and $right.G -lt 5 -and $right.B -lt 5) {++$black}
                    ++$n
                }
            }
            $samples+=$n
            $scores+=[Math]::Round($diff/(3*$n),1)
        }
        return ("{0}x{1}   {2}   {3}% dunkel" -f $a.Width,$a.Height,($scores -join ' / '),[Math]::Round(100*$black/$samples,1))
    } finally {
        $a.Dispose()
        if ($b) {$b.Dispose()}
    }
}
function Measure-PaydorMaterials([string]$dest) {
    # Fixed 1080p camera views. The pickup rotates, so count blue samples
    # across its whole footprint, including when it is nearly edge-on.
    $red=0; $blue=0; $black=0
    foreach ($view in 'Carton','Health','Animal') {
        $image=[Drawing.Bitmap]::new("$dest\Paydor-$view-Vulkan.png")
        try {
            if ($image.Width -ne 1920 -or $image.Height -ne 1080) {throw 'Expected 1920x1080.'}
            for ($y=216; $y -lt 776; $y+=4) {
                for ($x=832; $x -lt 1080; $x+=4) {
                    $p=$image.GetPixel($x,$y)
                    if ($view -eq 'Carton' -and $p.R -gt 40 -and $p.R -gt 1.8*$p.G -and $p.R -gt 1.8*$p.B) {++$red}
                    if ($view -eq 'Health' -and $y -lt 510 -and $p.B -gt 115 -and $p.B -gt 1.4*$p.G -and $p.B -gt 1.4*$p.R) {++$blue}
                    if ($view -eq 'Animal' -and $y -ge 488 -and $p.R+$p.G+$p.B -lt 21) {++$black}
                }
            }
        } finally {$image.Dispose()}
    }
    $result="Carton red samples $red, health blue samples $blue, animal shadow black samples $black"
    if ($red -lt 180 -or $blue -lt 40 -or $black -gt 200) {throw "Material regression. $result"}
    return $result
}
function Measure-Sky([string]$dest,[string]$report) {
    # Native .NET only. Per-pixel calls from PowerShell itself are too slow
    # for the 42 full-region frame differences. No tone or exposure matching.
    if (!('SkyDelta' -as [type])) {
        Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Drawing;
using System.IO;
using System.Globalization;
public static class SkyDelta {
    public static string Analyze(string path, int first) {
        // Planet, star field, bridge diagonal (foreground motion control).
        // Stay clear of the flagpole, which sweeps as far left as x=920.
        var rects = new [] {new Rectangle(664,112,210,188),
                            new Rectangle(550,28,305,80),
                            new Rectangle(324,130,148,174)};
        var names = new [] {"Earth","Stars","Bridge"};
        double[] sum = new double[3], worst = new double[3];
        long[] changed = new long[3];
        int[] peak = new int[3];
        double lastX=0,lastY=0,maxStep=0,sumSquares=0;
        bool starVisible=true;
        string text = "";
        var previous = new Color[3][];
        for (int i=0; i<8; ++i) {
            using (var b = new Bitmap(Path.Combine(path,(first+i)+".png"))) {
                if (b.Width!=1920 || b.Height!=1080) throw new InvalidDataException("Expected 1920x1080");
                for (int j=0; j<3; ++j) {
                    Rectangle r=rects[j];
                    int count=r.Width*r.Height;
                    if (i==0) previous[j]=new Color[count];
                    long total=0;
                    double weight=0,sx=0,sy=0;
                    int k=0;
                    for (int y=r.Top; y<r.Bottom; ++y) {
                        for (int x=r.Left; x<r.Right; ++x) {
                            Color c=b.GetPixel(x,y), p=previous[j][k];
                            previous[j][k++]=c;
                            peak[j]=Math.Max(peak[j],(c.R+c.G+c.B)/3);
                            // Track the isolated bright star above the planet.
                            // A centroid also detects subpixel displacement.
                            if (j==1 && Math.Abs(x-714)<=45 && Math.Abs(y-85)<=11) {
                                double v=Math.Max(0,(c.R+c.G+c.B)/3.0-38);
                                weight+=v; sx+=x*v; sy+=y*v;
                            }
                            if (i==0) continue;
                            int diff=Math.Abs(c.R-p.R)+Math.Abs(c.G-p.G)+Math.Abs(c.B-p.B);
                            total+=diff;
                            if (diff>=24) ++changed[j];
                        }
                    }
                    double avg=total/(3.0*count);
                    sum[j]+=avg;
                    worst[j]=Math.Max(worst[j],avg);
                    if (j==1) {
                        if (weight<100) starVisible=false;
                        if (!starVisible) continue;
                        double dx=sx/weight-lastX, dy=sy/weight-lastY;
                        if (i>0) {
                            // The orbit turns continuously to the right for the
                            // duration of the fixed-pitch comparison. A reversal
                            // points to the wrong sign on the DLSS viewport jitter.
                            if (dx<-.15) throw new InvalidDataException("Reversed sky motion in "+path+" at "+(first+i));
                            sumSquares+=dx*dx+dy*dy;
                            maxStep=Math.Max(maxStep,Math.Sqrt(dx*dx+dy*dy));
                        }
                        lastX=sx/weight; lastY=sy/weight;
                    }
                }
            }
        }
        if (peak[0]<100 || peak[1]<40) throw new InvalidDataException("Missing sky detail");
        if (first==8 && sum[2]<0.1) throw new InvalidDataException("No foreground motion");
        for (int j=0; j<3; ++j) {
            Rectangle r=rects[j];
            text+=String.Format(CultureInfo.InvariantCulture,
                "  {0} {1:F3}/{2:F3}/{3:F3}%",names[j],sum[j]/7,worst[j],100.0*changed[j]/(7*r.Width*r.Height));
        }
        return text+(starVisible ? String.Format(CultureInfo.InvariantCulture,
            "  star centroid {0:F3}/{1:F3} px",Math.Sqrt(sumSquares/7),maxStep) : "  star centroid unavailable");
    }
}
'@
    }
    $notes=@('Adjacent-frame RGB MAE on 0..255 / worst pair MAE / pixels changing by >=8 across all seven pairs.',
        'ROIs xywh: Earth 664 112 210 188, Stars 550 28 305 80, Bridge 324 130 148 174.',
        'Star centroid step RMS / maximum in pixels, center 714 85, 91x23, mean RGB above 38. Sky animation remains active.')
    foreach ($mode in 'DLAA','Quality','Off') {
        $notes+=("$mode fixed "+[SkyDelta]::Analyze("$dest\$mode",0))
        $notes+=("$mode moving"+[SkyDelta]::Analyze("$dest\$mode",8))
    }
    Add-Content -LiteralPath $report -Encoding UTF8 -Value $notes
    $notes
}
function Confirm-FrameOverlays([string]$folder) {
    Add-Type -AssemblyName System.Drawing
    $control=$before=$menu=$null
    try {
        $control=[Drawing.Bitmap]::new("$folder\DecalControl.png")
        $before=[Drawing.Bitmap]::new("$folder\RifleBefore.png")
        $menu=[Drawing.Bitmap]::new("$folder\Bounces.png")
        # Fixed test camera and stock menu layout at 1920 x 1200.
        foreach ($cx in 844,959,1076) {
            $count=0
            for ($y=470;$y -le 490;++$y) {
                for ($x=$cx-10;$x -le $cx+10;++$x) {
                    $c=$control.GetPixel($x,$y)
                    $p=$before.GetPixel($x,$y)
                    # UE2 may start fading a mark before readback.
                    $beforeSum=$p.R+$p.G+$p.B
                    if ($beforeSum -gt 125 -and ($c.R+$c.G+$c.B)*5 -lt $beforeSum*3) {++$count}
                }
            }
            if ($count -lt 12) {throw "Missing control decal near x=$cx."}
        }
        foreach ($cy in 873,896,919,942) {
            $count=0
            for ($y=$cy-8;$y -le $cy+8;++$y) {
                for ($x=1040;$x -lt 1059;++$x) {
                    $c=$menu.GetPixel($x,$y)
                    if ($c.R -gt 180 -and $c.G -gt 165) {++$count}
                }
            }
            if ($count -lt 24) {throw "Missing reflection option near y=$cy."}
        }
    } finally {
        foreach ($image in $menu,$before,$control) {if ($image) {$image.Dispose()}}
    }
}

function Confirm-Magma([string]$folder) {
    # Upper sky and the surface below the horizon at 1920 x 1200.
    # Avoid the crosshair, rock spires, HUD and the two moving smoke columns.
    $image=[Drawing.Bitmap]::new("$folder\MagmaLake.png")
    try {
        $sky=$lava=0
        for ($x=300;$x -lt 900;$x+=6) {
            for ($y=110;$y -lt 230;$y+=6) {
                $s=$image.GetPixel($x,$y)
                $m=$image.GetPixel($x,($y+750))
                if ($s.R -gt 55 -and $s.G -gt 18) {++$sky}
                if ($m.R -gt 140 -and $m.R -gt 2*$m.G -and $m.R -gt 2*$m.B) {++$lava}
            }
        }
        Write-Output "CTF-Magma sky $sky/2000, molten rock $lava/2000"
        if ($sky -lt 1200 -or $lava -lt 1200) {throw 'CTF-Magma sky or lava too dark.'}
    } finally { $image.Dispose() }
}
function Test-Impacts {
    $url='CTF-Paydor-Alpha-2?Game=XGame.xCTFGame?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False'
    $hash=(Get-FileHash -LiteralPath "$sys\VulkanDrv.dll").Hash
    $prefix=if ($DistantImpacts) {'DistantImpacts-'} else {'Impacts-'}
    if ($LabImpacts) {
        $prefix="Lab$LabHeight-$prefix"
    }
    $dest=Join-Path "$root\Results" ($prefix+$hash.Substring(0,12))
    $profile=$entry.Replace($ini,"RenderDevice="+$classes.Vulkan,1).Replace('WindowedViewportY=1080','WindowedViewportY=1200')
    if ($LabImpacts) {
        $profile=$profile.Replace('WindowedViewportY=1200',"WindowedViewportY=$LabHeight")
        # Causal control for FIFO at 60 Hz. Only the private test INI is changed.
        if ($LabLowThreshold) {$profile=$profile -replace '(?im)^MinDesiredFrameRate=[0-9.]+','MinDesiredFrameRate=20'}
        $dest=Join-Path $dest (Get-Date -Format 'yyyyMMdd-HHmmss')
    }
    $previous=$env:UTVK_IMPACT_TRACE
    $failed=$false
    try {
        $env:UTVK_IMPACT_TRACE='1'
        $modes=if ($LabImpacts) {2,0} else {0,2}
        if ($LabLowThreshold) {$modes=2}
        foreach($fg in $modes){
            Copy-Item -LiteralPath "$sys\DefUser.ini" -Destination "$sys\MenuUser.ini" -Force
            $output="$dest\FG$fg"
            [void][IO.Directory]::CreateDirectory($output)
            Set-Content -LiteralPath "$sys\Series.ini" -Value $profile -Encoding Default
            Set-Content -LiteralPath "$sys\VulkanDrv.ini" -Value "VULKANMENU APPLY 3 1 $fg 1 1 1 4" -Encoding ASCII
            Assert-Idle
            & python.exe -B $isolator --timeout 100 --system $sys $url '-ini=Series.ini' '-userini=MenuUser.ini' '-log=Series.log'
            $rc=$LASTEXITCODE
            if ($rc -and !(Test-Path -LiteralPath "$sys\Series.log")) {throw "Isolated game unavailable ($rc)."}
            foreach ($log in 'Series.log','VKDriver.log','VulkanBackend.log') {
                Move-Item -LiteralPath "$sys\$log" -Destination "$output\$log" -Force
            }
            $events=Get-Content -LiteralPath "$output\Series.log","$output\VKDriver.log"
            $events -match 'IMPACT_TEST (END|status|FAILED)|Stop Vulkan|NGX 2x|Critical:'
            if ($LabImpacts) {
                $vk=Get-Content -LiteralPath "$output\VulkanBackend.log"
                $vk -match 'Presentation mode|NGX Frame Generation: 2x at'
                $events -match 'IMPACT_TEST timing'
                $shot=Get-ChildItem -LiteralPath "$scratch\ScreenShots" -File -Filter 'Shot*.png' | Sort-Object Name | Select-Object -Last 1
                if ($shot) {Move-Item -LiteralPath $shot.FullName -Destination "$output\Floor.png"}
                if (!($vk -match "DLSS with native motion vectors: .* -> 1920x$LabHeight") -or
                    ($fg -and !($vk -match "NGX Frame Generation: 2x at 1920x$LabHeight"))) {throw "Unexpected Lab resolution or mode. See $output"}
            }
            if($rc -or !($events -match 'IMPACT_TEST END') -or ($events -match 'FAILED|Critical:|Frame failed:') -or
                !($events -match 'Log file closed') -or !($events -match "IMPACT_TEST status VKM1 4318 \d+ 1 $fg 1 1") -or
                ($fg -and !($events -match 'NGX 2x: [1-9]\d* generated'))) {throw "Impact series aborted, see $output"}
            & python.exe -B "$PSScriptRoot\check_impacts.py" "$output\Series.log" "$output\VulkanBackend.log" "$fg" |
                Tee-Object -FilePath "$output\Report.txt"
            if($LASTEXITCODE){$failed=$true}
        }
    } finally {$env:UTVK_IMPACT_TRACE=$previous}
    if($failed){throw "Missing impact or invalid measurement, see $dest"}
}
function Measure-Headlights([string]$Folder,[int]$Off,[int]$On,[int]$X,[int]$Y) {
    $a=[Drawing.Bitmap]::new("$Folder\$Off.png")
    $b=[Drawing.Bitmap]::new("$Folder\$On.png")
    try {
        $change=0; $white=0; $samples=0
        for($i=$X;$i -lt $X+120;$i+=2) {
            for($j=$Y;$j -lt $Y+55;$j+=2) {
                $u=$a.GetPixel($i,$j); $v=$b.GetPixel($i,$j)
                $change+=[int]$v.G-[int]$u.G
                if($v.R -ge 248 -and $v.G -ge 248 -and $v.B -ge 248) {++$white}
                ++$samples
            }
        }
        "Headlights $Off -> $On green gain=$([math]::Round($change/$samples,2)) clipped=$white/$samples"
        if(!$BenchmarkMenu -and ($change -lt 12*$samples -or $white -gt $samples/5)) {
            throw "Missing or clipped headlights in image $On. See $Folder"
        }
    } finally {$a.Dispose(); $b.Dispose()}
}

function Measure-Room([string]$Folder) {
    Measure-Headlights $Folder 14 15 775 798
    Measure-Headlights $Folder 16 15 775 798
    Measure-Headlights $Folder 17 18 815 566
    $shots=21..26 | ForEach-Object {[Drawing.Bitmap]::new("$Folder\$_.png")}
    try {
        foreach($zone in @(@('Wall',830,130,610,314),@('Floor',630,870,820,160))) {
            $name,$x,$y,$w,$h=$zone
            $total=0; $samples=0
            for($i=$x;$i -lt $x+$w;$i+=4) {
                for($j=$y;$j -lt $y+$h;$j+=4) {
                    $lo=1020; $hi=0
                    foreach($image in $shots) {
                        $c=$image.GetPixel($i,$j)
                        $l=[int]$c.R+2*[int]$c.G+[int]$c.B
                        $lo=[math]::Min($lo,$l); $hi=[math]::Max($hi,$l)
                    }
                    $total+=$hi-$lo
                    ++$samples
                }
            }
            $span=[math]::Round($total/(4.*$samples),2)
            "$name meanPixelRange=$span"
            if(!$BenchmarkMenu -and $span -gt 3) {throw "Unstable pickup shadow on $name. See $Folder"}
        }
    } finally {foreach($image in $shots){$image.Dispose()}}
}

function Measure-Pads([string]$Folder) {
    Measure-Headlights $Folder 23 24 775 798
    $lamp=14..17 | ForEach-Object {[Drawing.Bitmap]::new("$Folder\$_.png")}
    try {
        # Average the temporal range per pixel. A scrolling texture can
        # keep its overall mean constant while flashing at each location.
        foreach ($zone in @(@('Lamp',875,245,170,50),@('Projection',590,875,715,72))) {
            $name,$x,$y,$w,$h=$zone
            $sum=0
            for ($i=$x;$i -lt $x+$w;$i+=2) {
                for ($j=$y;$j -lt $y+$h;$j+=2) {
                    $lo=1020; $hi=0
                    foreach($img in $lamp) {
                        $c=$img.GetPixel($i,$j)
                        $l=[int]$c.R+2*[int]$c.G+[int]$c.B
                        $lo=[Math]::Min($lo,$l); $hi=[Math]::Max($hi,$l)
                    }
                    $sum+=$hi-$lo
                }
            }
            $span=[Math]::Round($sum/(4.*[Math]::Ceiling($w/2.)*[Math]::Ceiling($h/2.)),2)
            "$name meanPixelRange=$span"
            if (!$BenchmarkMenu -and $span -gt 3) {throw "Gael light is flickering. See $Folder"}
        }
    } finally {foreach($img in $lamp){$img.Dispose()}}
    foreach ($roi in @(@('Puddle',24,724,525,110,85),@('Road',24,775,798,170,56),@('Link',25,808,485,300,119),@('Arc',2,1050,187,462,180),@('Below',5,202,600,265,28))) {
        $name,$n,$x,$y,$w,$h=$roi
        $img=[Drawing.Bitmap]::new("$Folder\$n.png")
        try {
            $white=0;$yellow=0;$green=0;$red=0;$cnt=0
            for ($i=$x;$i -lt $x+$w;$i+=2) {
                for ($j=$y;$j -lt $y+$h;$j+=2) {
                    $c=$img.GetPixel($i,$j)
                    if ($c.R -ge 248 -and $c.G -ge 248 -and $c.B -ge 248) {++$white}
                    if ($c.R -gt 130 -and $c.G -gt 110 -and $c.B -lt 100) {++$yellow}
                    if ([int]$c.G-[int]$c.R -gt 22 -and [int]$c.G-[int]$c.B -gt 22) {++$green}
                    $red+=[int]$c.R-[int]$c.G
                    ++$cnt
                }
            }
            if (!$BenchmarkMenu) {
                if ($name -eq 'Puddle' -and $white -gt $cnt/5) {throw "White receiver quad. See $Folder"}
                if ($name -eq 'Link' -and $green -gt $cnt/12) {throw "Green pickup halo. See $Folder"}
                if ($name -eq 'Arc' -and $yellow -lt 12) {throw "Missing yellow arc. See $Folder"}
                if ($name -eq 'Below' -and $red/$cnt -lt 8) {throw "Missing laser light. See $Folder"}
            }
            "$name white=$white yellow=$yellow green=$green r-g=$([Math]::Round($red/$cnt,1)) sampled=$cnt"
        } finally {$img.Dispose()}
    }
}

function Measure-DetailLight([string]$Folder) {
    # Eight real renders per subject. Measure a patch of ground clear of
    # the blue spawn column, the headlights behind it and the gun base.
    foreach ($zone in @(@('Truck',11,1280,655,140,44),@('TruckControl',11,1600,555,55,33),
                        @('TurretGround',19,550,630,103,64),@('TurretBase',19,917,784,70,43))) {
        $name,$first,$x,$y,$w,$h=$zone
        $levels=foreach ($n in $first..($first+7)) {
            $img=[System.Drawing.Bitmap]::new("$Folder\$n.png")
            try {
                $sum=0
                for ($i=$x;$i -lt ($x+$w);$i++) {
                    for ($j=$y;$j -lt ($y+$h);$j++) {
                        $c=$img.GetPixel($i,$j)
                        $sum+=[int]$c.R+2*[int]$c.G+[int]$c.B
                    }
                }
                [Math]::Round($sum/(4.*$w*$h),2)
            } finally {$img.Dispose()}
        }
        $values=$levels | Measure-Object -Minimum -Maximum
        $span=[Math]::Round($values.Maximum-$values.Minimum,2)
        "$name xywh=$x,$y,$w,$h range=$span samples=$($levels -join ' ')"
        # A previous build can be passed explicitly for A/B measurement.
        if (!$BenchmarkMenu -and $span -gt 3.0) {throw "Lighting jump in $name. See $Folder"}
    }
}
function Test-DetailReference($Folder,$StartURL,$Settings,[string[]]$Expected) {
    # Older installs also contain a 32-bit D3DDrv.dll next to the x64 game.
    # Choose one compatible renderer before starting the isolated reference.
    $device=$null
    foreach ($candidate in 'D3D9Drv','D3DDrv') {
        $file="$sys\$candidate.dll"
        if (!(Test-Path -LiteralPath $file)) {continue}
        $bytes=[IO.File]::ReadAllBytes($file)
        if ($bytes.Length -lt 64) {continue}
        $pos=[BitConverter]::ToInt32($bytes,60)
        if ($pos -ge 64 -and $pos -le $bytes.Length-6 -and [BitConverter]::ToUInt32($bytes,$pos) -eq 0x4550 -and
            [BitConverter]::ToUInt16($bytes,$pos+4) -eq 0x8664) {$device=$candidate;break}
    }
    if (!$device) {Write-Warning 'No local x64 Direct3D reference driver. Vulkan captures kept.';return}
    $renderClass=if ($device -eq 'D3D9Drv') {$classes.D3D9} else {'D3DDrv.D3DRenderDevice'}
    $output=Join-Path $Folder $device
    [void][IO.Directory]::CreateDirectory($output)
    Set-Content -LiteralPath "$sys\HammDetail.ini" -Encoding ASCII -Value '[HammRoute.Paydor]','bReference=True'
    Set-Content -LiteralPath "$sys\Reference.ini" -Encoding Default -Value ($entry.Replace($Settings,"RenderDevice=$renderClass",1))
    Copy-Item -LiteralPath "$sys\DefUser.ini" -Destination "$sys\ReferenceUser.ini"
    Assert-Idle
    & python.exe -B $isolator --timeout 100 --system $sys $StartURL '-ini=Reference.ini' '-userini=ReferenceUser.ini' '-log=Reference.log'
    $rc=$LASTEXITCODE
    if (!(Test-Path -LiteralPath "$sys\Reference.log")) {throw "Isolated Direct3D reference unavailable ($rc)."}
    Copy-Item -LiteralPath "$sys\Reference.log" -Destination $output
    $events=Get-Content -LiteralPath "$output\Reference.log"
    $events -match 'DETAIL_TEST'
    $views=@($events -match 'DETAIL_TEST shot ' -replace '^.*DETAIL_TEST shot (.*) \S+$','$1')
    $shots=@(Get-ChildItem -LiteralPath "$scratch\ScreenShots" -File -Filter 'Shot*.png' | Sort-Object Name)
    if ($rc -or $events -match 'DETAIL_TEST FAILED|Critical:|device lost' -or !($events -match 'DETAIL_TEST complete') -or
        !($events -match 'D3D Device:|Direct3D support|D3D9Drv:') -or !($events -match 'Log file closed') -or
        $shots.Count -ne $Expected.Count -or ($views -join '|') -ne ($Expected -join '|')) {
        throw "Invalid or mismatched $device reference. See $output"
    }
    $i=0
    foreach ($shot in $shots) {
        $img=[System.Drawing.Image]::FromFile($shot.FullName)
        try {if ($img.Width -ne 1920 -or $img.Height -ne 1200) {throw 'Incorrect Direct3D dimensions.'}}
        finally {$img.Dispose()}
        ++$i
        Copy-Item -LiteralPath $shot.FullName -Destination "$output\$i.png"
    }
    Write-Output "Reference $output"
}
function Test-Startup {
    $url='CTF-Paydor-Alpha-2?Game=XGame.xCTFGame?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False'
    $hash=(Get-FileHash -LiteralPath "$sys\VulkanDrv.dll").Hash
    $prefix=if ($Performance) {'Performance-'} elseif ($Materials) {'Materials-'} else {'Startup-'}
    $dest=Join-Path "$root\Results" ($prefix+$hash.Substring(0,12))
    if ($SceneCheck) {$dest=Join-Path "$root\Results" ($SceneCheck+'-'+$hash.Substring(0,12))}
    if ($SceneCheck -like 'Release*') {
        $map=if ($SceneCheck -eq 'ReleaseMaps') {'DM-Icetomb'} else {'DM-VulkanLab'}
        $url=$map+'?Game=XGame.xDeathMatch?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False'
    }
    if ($SceneCheck -eq 'LabMatch') {
        # Reproduce a spectator profile and use the exact Launch Lab URL.
        # Only the scratch profile and the test observer differ from play.
        $url='DM-VulkanLab?Game=XGame.xDeathMatch?SpectatorOnly=0?NumBots=3?QuickStart=true?Mutator=HammRoute.Paydor'
        $privateUser=Get-Content -Raw -Encoding Default -LiteralPath "$sys\MenuUser.ini"
        $privateUser=$privateUser -replace '(?im)^SpectatorOnly=[^\r\n]*\r?\n',''
        $privateUser=$privateUser.Replace('[DefaultPlayer]',"[DefaultPlayer]`r`nSpectatorOnly=1")
        if ($privateUser -notmatch '(?im)^SpectatorOnly=1\r?$') {throw 'Missing spectator profile'}
        Set-Content -Encoding Default -LiteralPath "$sys\MenuUser.ini" -Value $privateUser
    }
    if ($SceneCheck -eq 'Skin') {
        $url+='?Name=Paydor_mit_Hut'
        $privateUser=Get-Content -Raw -Encoding Default -LiteralPath "$sys\MenuUser.ini"
        Set-Content -Encoding Default -LiteralPath "$sys\MenuUser.ini" -Value ($privateUser -replace '(?im)^Character=[^\r\n]*','Character=Paydor mit Hut')
    }
    if ($Performance -or $SceneCheck) {$dest=Join-Path $dest (Get-Date -Format 'yyyyMMdd-HHmmss')}
    if ($SceneCheck -ne 'Tour') {[void][IO.Directory]::CreateDirectory($dest)}
    $profile=$entry.Replace($ini,"RenderDevice="+$classes.Vulkan,1).Replace('WindowedViewportY=1080','WindowedViewportY=1200')
    if ($SceneCheck -eq 'Wide') {$profile=$profile.Replace('WindowedViewportY=1200','WindowedViewportY=1080')}
    Set-Content -LiteralPath "$sys\Start.ini" -Value $profile -Encoding Default
    $preset="VULKANMENU APPLY 3 1 0 1 1 1 4"
    if ($SceneCheck -like 'Release*') {$preset="VULKANMENU APPLY 3 5 2 1 1 1 4"}
    if ($SceneCheck -eq 'LabMatch') {$preset="VULKANMENU APPLY 3 1 2 1 1 1 4"}
    if ($Performance) {
        $fg=if ($PerformanceFG2) {2} else {0}
        $rays=switch ($PerformanceRays) {
            'Single' {'1 1 1 1'}
            'Raster' {'0 0 0 4'}
            'MirrorOnly' {'0 0 1 1'}
            'NoReflections' {'1 1 0 4'}
            'NoGI' {'0 1 1 4'}
            default {'1 1 1 4'}
        }
        $preset="VULKANMENU APPLY 3 1 $fg $rays"
    }
    if ($SceneCheck -eq 'Detail') {
        $modes=if ($DetailFG2) {'1 2 1 1 1 4'} else {'1 0 1 1 1 4'}
        $preset="VULKANMENU APPLY 3 $modes"
        Set-Content -LiteralPath "$sys\HammDetail.ini" -Encoding ASCII -Value '[HammRoute.Paydor]',"Profile=$modes","bEarlySpawn=$([bool]$DetailSpawn)"
    }
    Set-Content -LiteralPath "$sys\VulkanDrv.ini" -Value $preset -Encoding ASCII
    Assert-Idle
    if ($SceneCheck -eq 'Tour') {
        $tourArgs=@('--system',$sys,'--game',$game,'--batch',"$TourBatchSize")
        if ($TourMaps) {$tourArgs+=@('--maps',($TourMaps -join ','))}
        if ($TourResume) {$tourArgs+=@('--resume',(Resolve-Path -LiteralPath $TourResume).ProviderPath)}
        & python.exe -B "$PSScriptRoot\tour.py" @tourArgs
        if ($LASTEXITCODE) {throw "Tour finished with missing captures or failed to start (exit $LASTEXITCODE). See Tour.csv and the batch logs."}
        return
    }
    $previousProfile=$env:UTVK_PROFILE
    $previousTrace=$env:UTVK_TRACE
    try {
        $env:UTVK_PROFILE='1'
        if ($SceneCheck -eq 'Skin') {$env:UTVK_TRACE='1'}
        $timeout=if ($SceneCheck -in 'Noise','Water','Showcase','Foundry','Sweep','Basins','Detail','ReleaseMaps') {180} else {90}
        & python.exe -B $isolator --timeout $timeout --system $sys $url '-ini=Start.ini' '-userini=MenuUser.ini' '-log=Start.log'
        $rc=$LASTEXITCODE
    } finally {$env:UTVK_PROFILE=$previousProfile; $env:UTVK_TRACE=$previousTrace}
    foreach ($log in 'Start.log','VKDriver.log','VulkanBackend.log') {
        Copy-Item -LiteralPath "$sys\$log" -Destination $dest -Force
    }
    $events=Get-Content -LiteralPath "$dest\Start.log","$dest\VKDriver.log","$dest\VulkanBackend.log"
    $events -match 'START_TEST|Startup |ray level |DLSS evaluations|failed:|Stop Vulkan'
    $shots=@(Get-ChildItem -LiteralPath "$scratch\ScreenShots" -File -Filter 'Shot*.png' | Sort-Object Name)
    $labels=@('Early','Ready')
    if ($SceneCheck) {
        $events -match "$($SceneCheck)_TEST"
        # Preserve the diagnostic views even if the subsequent impulses or
        # collision probes fail. Keep all pass/fail conditions below.
        if (($SceneCheck -eq 'Werkraum' -and ($events -match 'WERKRAUM_TEST FAILED')) -or
            ($SceneCheck -like 'Release*' -and ($rc -or $events -match 'FAILED|Critical:|device lost' -or
                !($events -match "$($SceneCheck)_TEST complete")))) {
            $index=0
            foreach($shot in $shots){
                $index++
                Copy-Item -LiteralPath $shot.FullName -Destination "$dest\$index.png"
            }
        }
        if($rc -or $events -match 'FAILED|Critical:|device lost' -or !($events -match "$($SceneCheck)_TEST complete") -or
            !($events -match 'Log file closed')) {throw "Invalid scene check. See $dest"}
        $i=0
        foreach($shot in $shots){
            $i++
            $img=[System.Drawing.Image]::FromFile($shot.FullName)
            try {
                if($SceneCheck -eq 'Wide' -and ($img.Width -ne @(1920,2560,3840,3840)[$i-1] -or $img.Height -ne 1080)) {throw "Incorrect dimensions $($img.Width)x$($img.Height)"}
                if($SceneCheck -in 'Noise','LabSign','Basins','Detail','Pads','Room','Contact','Court','Skin','Optics','Combat','Ammo','Seams','Rates','Sight','Joinery','Edges','LabMatch','Furniture','Interieur','Wohnwelt','Werkraum','Keller','ReleaseMaps','ReleaseLab','ReleaseMenu' -and ($img.Width -ne 1920 -or $img.Height -ne 1200)) {throw "Incorrect $SceneCheck capture dimensions $($img.Width)x$($img.Height)"}
            } finally {$img.Dispose()}
            if ($DetailReference) {Move-Item -LiteralPath $shot.FullName -Destination "$dest\$i.png"}
            else {Copy-Item -LiteralPath $shot.FullName -Destination "$dest\$i.png"}
        }
        if ($SceneCheck -eq 'Detail') {
            $ice='UpperStart','UpperFar','UpperNear','LowerNear','LowerFar','PoolStart','PoolFar','Weapon','Arch','ArchBelow'
            $labels=$ice+@('Truck')*8+@('Turret')*8+@('Obelisk','Foot')
            $views=@($events -match 'DETAIL_TEST shot ' -replace '^.*DETAIL_TEST shot (.*) \S+$','$1')
            $taken=@($views -replace '^\S+ (\S+) .*$', '$1')
            if ($i -ne $labels.Count -or ($taken -join ' ') -ne ($labels -join ' ')) {throw "Unexpected Detail captures in $dest"}
            if ($DetailFG2 -and !($events -match 'NGX 2x: [1-9]\d* generated')) {throw "Missing generated frames in $dest"}
            foreach ($target in 'Truck','Turret') {
                if (@($views -match "^ONS-Adara $target " | Sort-Object -Unique).Count -ne 1) {throw "Camera moved during $target series."}
            }
            $water=@($events -match 'DETAIL_TEST water DM-Icetomb\.FluidSurfaceInfo[0-4] 0\.00 H_E_L_Ltx\.Shaders\.cp_watertest1' | Sort-Object -Unique)
            if (!$BenchmarkMenu -and $water.Count -ne 5) {throw "Missing uncapped IceTomb surface. See $dest"}
            Measure-DetailLight $dest | Tee-Object -FilePath "$dest\Lighting.txt"
            if ($DetailReference) {Test-DetailReference $dest $url $profile ($views[0..($ice.Count-1)])}
        }
        if ($SceneCheck -eq 'Room') {
            $labels='Roof Park Fence Rear Lane East Sofa Glass GlassTop Street StreetReverse Broken Floor Pool Lights Parked Truck TruckOn PoolTop Basin'+(' Translocator'*6)
            $taken=@($events -match 'ROOM_TEST shot ' -replace '^.*ROOM_TEST shot \S+ (\S+) .*$', '$1')
            $counts=@($events -match 'Headlamps frame=' -replace '^.* count=(\d+) rtgi=.*$', '$1')
            if($i -ne 26 -or ($taken -join ' ') -ne $labels -or !($events -match 'ROOM_TEST broken .* True False [1-9]') -or
                (!$BenchmarkMenu -and ($counts -join ' ') -ne '2 0 2 0')) {throw "Unexpected room or lamp state in $dest"}
            Measure-Room $dest | Tee-Object -FilePath "$dest\Lighting.txt"
        }
        if ($SceneCheck -eq 'Pads') {
            $labels=@('Park','Roof','Grid','Below','Side')+@('Lift')*4+@('Lamp')*4+@('High')*4+
                @('Top','Back','Pad','Wide','Near','Pool','Lights','Link','Bio')
            $taken=@($events -match 'PADS_TEST shot ' -replace '^.*PADS_TEST shot \S+ (\S+) .*$', '$1')
            if ($i -ne $labels.Count -or ($taken -join ' ') -ne ($labels -join ' ')) {throw "Unexpected Pads captures in $dest"}
            Measure-Pads $dest | Tee-Object -FilePath "$dest\Lighting.txt"
        }
        if ($SceneCheck -eq 'Wide' -and $i -ne 4) {throw 'Missing ultrawide captures.'}
        if ($SceneCheck -eq 'Wide') {& "$PSScriptRoot\check_wide.ps1" $dest}
        if ($SceneCheck -eq 'Combat' -and ($i -ne 12 -or !($events -match 'COMBAT_TEST rotor'))) {throw 'Missing combat views or rotor checks.'}
        if ($SceneCheck -eq 'Sight' -and ($i -ne 10 -or @($events -match 'SIGHT_TEST shot ').Count -ne 10 -or !($events -match 'NGX 2x: [1-9]\d* generated'))) {throw "Missing FG2 scope views in $dest"}
        if ($SceneCheck -eq 'LabMatch') {
            if ($i -ne 2 -or !($events -match 'LABMATCH_TEST player .* 1 2 1 1 1 4') -or
                !($events -match 'LABMATCH_TEST bots 3 moving') -or !($events -match 'LABMATCH_TEST switch ') -or
                !($events -match 'LABMATCH_TEST fired ') -or @($events -match 'LABMATCH_TEST stress ').Count -ne 4 -or
                !($events -match 'LABMATCH_TEST complete 4 136 \d+ 3 ') -or !($events -match 'NGX 2x: [1-9]\d* generated') -or
                $events -match 'ScriptWarning: (MirrorPoses|Paydor) ') {throw "Incomplete live bot match in $dest"}
        }
        if ($SceneCheck -eq 'Rates') {
            $lines=@($events -match 'Rates_TEST shot ')
            if ($i -ne 6 -or $lines.Count -ne 6 -or
                !($events -match '0 -> 2: retained SR and scene') -or
                !($events -match '2 -> 0: retained SR and scene')) {throw "Incomplete Frame Generation test in $dest"}
            # The scratch profile uses two distinct STAT FPOS margins. Only
            # active FG with STAT FPS can put a third line below the counter.
            $positions=@()
            foreach ($n in 1..6) {
                if ($n -in 1,4,6) {
                    if ($lines[$n-1] -notmatch '\[\]') {throw "Unexpected counter in $n"}
                    continue
                }
                if ($lines[$n-1] -notmatch '\[([1-9]\d*) (\d+) (\d+)\]') {throw "Missing counter in $n"}
                $right=1920-[int]$Matches[2]
                $y=[int]$Matches[3]+38
                $positions+="$right $y"
                # The right-aligned "gen FPS" suffix stays in this strip
                # even when the number of digits changes.
                $shot=[Drawing.Bitmap]::new("$dest\$n.png")
                try {
                    $ink=0
                    for ($xx=$right-70; $xx -lt $right; ++$xx) {
                        for ($yy=$y; $yy -lt $y+18; ++$yy) {
                            $c=$shot.GetPixel($xx,$yy)
                            if ($c.R -gt 200 -or $c.G -gt 200) {++$ink}
                        }
                    }
                    if ($ink -lt 40) {throw "Missing gen FPS text in $dest\$n.png"}
                    # The shared FPS glyphs sit 19 px apart. Compare their
                    # +2,+2 shadow against shot 4 (same view, STAT FPS off).
                    # Ignore pixels already shaded by the native avg label.
                    $blank=[Drawing.Bitmap]::new("$dest\4.png")
                    try {
                        $samples=$extra=0
                        for ($xx=$right-29; $xx -lt $right; ++$xx) {
                            for ($yy=$y; $yy -lt $y+17; ++$yy) {
                                $gen=$shot.GetPixel($xx,$yy)
                                $avg=$shot.GetPixel($xx,$yy-19)
                                if (($gen.R -lt 160 -and $gen.G -lt 160) -or ($avg.R -lt 160 -and $avg.G -lt 160)) {continue}
                                $native=$shot.GetPixel($xx+2,$yy-17)
                                $upper=$blank.GetPixel($xx+2,$yy-17)
                                $lower=$blank.GetPixel($xx+2,$yy+2)
                                $a=$upper.R+$upper.G+$upper.B
                                $b=$lower.R+$lower.G+$lower.B
                                if ($a -lt 24 -or $b -lt 24 -or [Math]::Abs($native.R+$native.G+$native.B-$a) -gt 0.3*$a) {continue}
                                ++$samples
                                $pixel=$shot.GetPixel($xx+2,$yy+2)
                                if (2*($pixel.R+$pixel.G+$pixel.B) -lt $b) {++$extra}
                            }
                        }
                        if ($samples -lt 12) {throw "Too few matching FPS glyph samples ($samples) in $dest\$n.png"}
                        if (2*$extra -gt $samples) {throw "Extra gen FPS shadow ($extra/$samples) compared with avg FPS in $dest\$n.png"}
                    } finally {$blank.Dispose()}
                } finally {$shot.Dispose()}
            }
            if ($positions[0] -eq $positions[1] -or $positions[1] -ne $positions[2]) {throw "STAT FPOS failed in $dest"}
        }
        if ($SceneCheck -eq 'Joinery' -and ($i -ne 8 -or @($events -match 'JOINERY_TEST shot ').Count -ne 8 -or @($events -match 'JOINERY_TEST walk ').Count -ne 26 -or @($events -match 'JOINERY_TEST walk EG(Front|Rear)East -?1 0 PASS ').Count -ne 4 -or !($events -match 'JOINERY_TEST complete 26/26'))) {throw "Missing views or blocked passage in $dest"}
        if ($SceneCheck -eq 'Edges' -and ($i -ne 9 -or @($events -match 'EDGES_TEST shot ').Count -ne 9 -or @($events -match 'EDGES_TEST east ').Count -ne 2 -or !($events -match 'EDGES_TEST complete'))) {throw 'Missing yard, road or roof views.'}
        if ($SceneCheck -eq 'Seams' -and ($i -ne 12 -or @($events -match 'SEAMS_TEST shot ').Count -ne 12)) {throw 'Missing ground or facade views.'}
        if ($SceneCheck -eq 'Ammo') {
            $labels='None RocketAmmoPickup AssaultAmmoPickup BioAmmoPickup FlakAmmoPickup LinkAmmoPickup MinigunAmmoPickup ShockAmmoPickup SniperAmmoPickup ClassicSniperAmmoPickup ONSGrenadeAmmoPickup ONSMineAmmoPickup ONSAVRiLAmmoPickup None RocketAmmoPickup'
            $views=@($events -match 'AMMO_TEST shot ' -replace '^.*AMMO_TEST shot ','')
            $taken=@($views -replace ' .*$', '')
            if ($i -ne 15 -or ($taken -join ' ') -ne $labels) {throw "Unexpected ammo captures in $dest"}
            if (!$BenchmarkMenu) {
                $masks=@($events -match '^Ammo mask [1-5] ' -replace '^Ammo mask (\d).*$', '$1' | Sort-Object -Unique)
                if (($masks -join '') -ne '12345') {throw "Missing ammunition materials in $dest"}
            }
            $angles=@($views -replace '^\S+ ','')
            if (@($angles[0..12] | Sort-Object -Unique).Count -ne 1 -or $angles[13] -ne $angles[14] -or
                $angles[0] -eq $angles[13]) {throw "Unexpected camera movement in $dest"}
        }
        if ($SceneCheck -eq 'Optics' -and ($i -ne 13 -or (!$BenchmarkMenu -and (
            @($events -match 'OPTICS_TEST walk .* True$').Count -ne 3 -or
            @($events -match 'OPTICS_TEST probe .* None ').Count -ne 3 -or
            !($events -match 'OPTICS_TEST probe .*PaydorAsteroidTerrain') -or
            !($events -match 'OPTICS_TEST probe .*PDSekretaer'))))) {throw 'Missing geometry views or collision probes.'}
        if ($SceneCheck -eq 'Court' -and ($i -ne 6 -or
            (!$BenchmarkMenu -and @($events -match 'COURT_TEST surface .*PDHofanschluss').Count -ne 11))) {
            throw "Missing courtyard views or collision probes in $dest"
        }
        if ($SceneCheck -eq 'Skin') {
            if ($i -ne 4) {throw 'Missing character views.'}
            if (!$BenchmarkMenu -and (!($events -match 'vertices 27375 skin 512 x 512 blend 0') -or
                !($events -match 'vertices 11685 skin 512 x 512 blend 0') -or
                @($events -match 'player mip [12] 512 x 512 format \d+ empty 0').Count -lt 2)) {
                throw "Missing head or body mip in $dest"
            }
            # A valid size alone cannot detect an empty decoded tile.
            $close=[Drawing.Bitmap]::new("$dest\2.png")
            try {
                foreach ($y in 666,791) {
                    $visible=0
                    for ($x=970;$x -le 1008;$x+=2) {
                        $pixel=$close.GetPixel($x,$y)
                        if ($pixel.R -gt 35 -and $pixel.G -lt $pixel.R) {$visible++}
                    }
                    if ($visible -lt 12) {throw "Character silhouette at Y=$y in $dest"}
                }
            } finally {$close.Dispose()}
        }
        if ($SceneCheck -eq 'Contact') {
            if ($i -ne 5 -or @($events -match 'CONTACT_TEST broken ').Count -ne 4) {
                throw 'Missing contact captures or pot tests.'
            }
            & "$PSScriptRoot\check_contact.ps1" $dest
        }
        if ($SceneCheck -eq 'Glow' -and $i -ne 10) {throw 'Missing weapon captures.'}
        if ($SceneCheck -eq 'Held' -and $i -ne 7) {throw 'Missing held weapon captures.'}
        if ($SceneCheck -eq 'Sweep' -and ($i -ne 20 -or @($events -match 'SWEEP_TEST shot').Count -ne 20 -or @($events -match 'SWEEP_TEST turn').Count -ne 7)) {
            throw 'Incomplete material captures or camera rotations.'
        }
        if ($SceneCheck -eq 'Basins') {
            $labels='Turn','Bend','Lower','Upper','Blue','Close','Red','Lava','Pulse','Pad','Laser','Tank','Grate','Hull','Front','Hall','Glass','Bridge','Below','Earth','Vehicle','Empty','Shore'
            $taken=@($events -match 'BASINS_TEST shot ' -replace '^.*BASINS_TEST shot \S+ (\S+) .*$', '$1')
            if ($i -ne $labels.Count -or ($taken -join ' ') -ne ($labels -join ' ')) {throw "Unexpected Basins captures in $dest"}
            if (!($events -match 'BASINS_TEST symbol 0 ') -or !($events -match 'BASINS_TEST symbol 1 ')) {throw "Missing Orbital2 team symbols in $dest"}
            if (@($events -match 'BASINS_TEST turn ONS-Adara [1-9]\d{4} [1-9]\d*').Count -ne 1) {throw "Missing ten-second Adara turn in $dest"}
            $shore=@($events -match 'BASINS_TEST shot ONS-Adara (Empty|Shore) ' -replace '^.*BASINS_TEST shot ONS-Adara \S+ ', '')
            if ($shore.Count -ne 2 -or $shore[0] -ne $shore[1] -or !($events -match 'BASINS_TEST shore vehicle ')) {throw "Invalid Manta comparison in $dest"}
        }
        if ($SceneCheck -eq 'Sparks' -and ($i -ne 17 -or @($events -match 'SPARKS_TEST shot').Count -ne 17)) {
            throw 'Incomplete weapon captures.'
        }
        if ($SceneCheck -eq 'Foundry' -and ($i -ne 22 -or @($events -match 'FOUNDRY_TEST shot').Count -ne 22)) {
            throw 'Missing industrial map captures.'
        }
        if ($SceneCheck -eq 'Keller') {
            $expected='Osthang','Schattengrenze','Eingang','Rechner','Monitore','Server','Kuehlung','Licht','Badtuer','Erker','Giebel','Ecke','Turnier','Neon','Futter'
            $taken=@($events -match 'KELLER_TEST shot ' -replace '^.*KELLER_TEST shot (\S+) .*$','$1')
            if ($i -ne $expected.Count -or ($taken -join ' ') -ne ($expected -join ' ') -or
                !($events -match 'KELLER_TEST complete 15') -or $events -match 'KELLER_TEST FAILED|ScriptWarning: (MirrorPoses|Paydor) ') {
                throw "Incomplete Keller checks in $dest"
            }
        }
        if ($SceneCheck -eq 'Werkraum') {
            $expected='Eingang','Weiss','Flurtuer','Badtuer','Nord','Sued','Lampe','Kommode','Ecke','Regal','Spiele','Mecha','Kaiju','Rennsitz','Werkbank','Lupe','Buehne','Licht','Luecke','Zaun','Fassade','Boden','First','Dach'
            $taken=@($events -match 'WERKRAUM_TEST shot ' -replace '^.*WERKRAUM_TEST shot (\S+) .*$','$1')
            $moved=@($events -match 'WERKRAUM_TEST movement ' -replace '^.*WERKRAUM_TEST movement (\S+) .*$','$1')
            if ($i -ne $expected.Count -or ($taken -join ' ') -ne ($expected -join ' ') -or
                @($events -match 'WERKRAUM_TEST piece ').Count -ne 11 -or
                ($moved -join ' ') -ne 'PDRennsitz PDKlapprechner PDKranich PDRonin PDKaiju' -or
                !($events -match 'WERKRAUM_TEST south ') -or !($events -match 'WERKRAUM_TEST hillside ') -or
                !($events -match 'WERKRAUM_TEST complete 24') -or
                $events -match 'ScriptWarning: (MirrorPoses|Paydor|Werkstueck) ') {throw "Incomplete Werkraum checks in $dest"}
        }
        if ($SceneCheck -eq 'Wohnwelt') {
            $expected='Wohnzimmer','Eingang','Zimmer','Kommode','Konsolen','Rack','Lampe','Luecke','Wanne','WanneSchraeg','Spiegel','Bad','WC','Waschtisch'
            $taken=@($events -match 'WOHNWELT_TEST shot ' -replace '^.*WOHNWELT_TEST shot (\S+) .*$','$1')
            if ($i -ne $expected.Count -or ($taken -join ' ') -ne ($expected -join ' ') -or
                @($events -match 'WOHNWELT_TEST piece ').Count -ne 10 -or
                !($events -match 'WOHNWELT_TEST lamp .*PDEichenkrone False False ') -or
                !($events -match 'WOHNWELT_TEST location .*PDWohnzimmer Wohnzimmer Paydor .*PDWohnzimmer Wohnzimmer Paydor') -or
                !($events -match 'WOHNWELT_TEST complete 14') -or
                $events -match 'ScriptWarning: (MirrorPoses|Paydor) ') {throw "Incomplete Wohnwelt checks in $dest"}
        }
        if ($SceneCheck -eq 'Interieur') {
            if ($i -ne 9 -or @($events -match 'INTERIEUR_TEST shot ').Count -ne $i -or
                @($events -match 'INTERIEUR_TEST lamp ').Count -ne 2 -or !($events -match 'INTERIEUR_TEST chair ') -or
                !($events -match 'INTERIEUR_TEST mirror ') -or !($events -match 'INTERIEUR_TEST complete 9') -or
                $events -match 'ScriptWarning: (MirrorPoses|Paydor) ') {throw "Incomplete Interieur checks in $dest"}
        }
        if ($SceneCheck -eq 'Furniture') {
            $hits=@($events -match 'FURNITURE_TEST rifle .* True')
            $first=if ($DisplayFirst) {'PDPanoramadisplay'} else {'PDRGBTower'}
            if ($i -ne 13 -or @($events -match 'FURNITURE_TEST shot ').Count -ne $i -or
                !($events -match 'FURNITURE_TEST collected .*Redeemer ') -or $hits.Count -ne 2 -or
                $hits[0] -notmatch "rifle $first " -or !($events -match 'FURNITURE_TEST power PDSpielset True SpielsetAus') -or
                (!$DisplayFirst -and !($events -match 'FURNITURE_TEST power PDPanoramadisplay True NulfAus')) -or
                $events -match 'ScriptWarning: (MirrorPoses|Paydor) ') {throw "Incomplete furniture checks in $dest"}
            if (!$BenchmarkMenu) {
                $panels=@($events -match 'Display lights .*rtgi=1')
                $fans=@($events -match 'RGB tower lights .*rtgi=1')
                if ($panels.Count -ne 2 -or $fans.Count -ne 2 -or
                    $panels[0] -notmatch 'count=2 ' -or $fans[0] -notmatch 'count=5 ' -or
                    $panels[1] -notmatch 'count=0 ' -or $fans[1] -notmatch 'count=0 ') {
                    throw "Unexpected desk lighting in $dest"
                }
                $screenOff=[int]($panels[1] -replace '^.*frame=(\d+) .*$', '$1')
                $towerOff=[int]($fans[1] -replace '^.*frame=(\d+) .*$', '$1')
                if (($DisplayFirst -and $screenOff -ge $towerOff) -or (!$DisplayFirst -and $screenOff -ne $towerOff)) {
                    throw "Unexpected screen and tower power sequence in $dest"
                }
            }
        }
        if ($SceneCheck -eq 'TV' -and $i -ne 4) {throw 'Missing TV captures.'}
        if ($SceneCheck -eq 'Lighting' -and $i -ne 11) {throw 'Missing lighting captures.'}
        if ($SceneCheck -eq 'Showcase' -and ($i -ne 14 -or @($events -match 'SHOWCASE_TEST shot').Count -ne 14)) {
            throw 'Incomplete showcase captures.'
        }
        if ($SceneCheck -eq 'Water' -and ($i -ne 24 -or @($events -match 'WATER_TEST shot').Count -ne 24)) {
            throw 'Missing water or lighting captures.'
        }
        if ($SceneCheck -eq 'Preview' -and ($i -ne 1 -or !($events -match 'PREVIEW_TEST summary') -or
            !($events -match 'PREVIEW_TEST shot CTF-Paydor-Alpha-2'))) {throw 'Missing map card capture.'}
        if ($SceneCheck -eq 'LabSign' -and ($i -ne 18 -or @($events -match 'LABSIGN_TEST shot DM-VulkanLab ').Count -ne 18 -or
            !($events -match 'LABSIGN_TEST link 10 False') -or !($events -match 'LABSIGN_TEST link 12 True') -or
            !($events -match 'LABSIGN_TEST link 13 False') -or
            !($events -match 'LABSIGN_TEST pair ') -or
            !($events -match 'ray level DM-VulkanLab ') -or !($events -match 'RTAO 1 RTGI 1'))) {throw 'Missing Vulkan Lab sign or mirror captures.'}
        if ($SceneCheck -eq 'LabSign') {
            # The editor can save a charger even if no pickup actually
            # spawns in DeathMatch. Count only live, visible instances.
            $supplies=@($events -match 'LABSIGN_TEST supply \S+ \S+ Pickup False$')
            $types=@($supplies | ForEach-Object {($_ -split ' ')[3]} | Sort-Object -Unique)
            if ($supplies.Count -ne 46 -or $types.Count -ne 37 -or
                @($types -match '^XPickups\.').Count -ne 7 -or @($types -match 'AmmoPickup$').Count -ne 12) {
                throw "Unexpected loadout. Found $($supplies.Count) live pickups of $($types.Count) types."
            }
            & "$PSScriptRoot\check_pickups.ps1" $dest
        }
        if ($SceneCheck -eq 'Fireflies' -and ($i -ne 6 -or
            !($events -match 'FIREFLIES_TEST summary bases 20 modern 1 lockers 1 missing 0') -or
            @($events -match 'FIREFLIES_TEST visible').Count -ne 23 -or
            !($events -match 'FIREFLIES_TEST hidden xWeaponBase1') -or
            !($events -match 'FIREFLIES_TEST shot Respawn'))) {throw 'Incomplete weapon pad check.'}
        if ($SceneCheck -eq 'Noise') {
            # Each series has four stills followed by three moving views.
            # 1-7 Light, 8-14 Surface, 15-28 matching controls with rays off.
            if ($i -ne 28 -or @($events -match 'NOISE_TEST shot ').Count -ne 28 -or
                !($events -match 'ray level DM-VulkanLab ') -or !($events -match 'RTAO 1 RTGI 1') -or
                !($events -match 'NVIDIA DLSS evaluations [1-9]') -or
                (Get-Content "$sys\VulkanDrv.ini") -cne $preset) {throw "Invalid Vulkan Lab noise series. See $dest"}
        }
        if ($SceneCheck -like 'Release*') {
            $count=@{ReleaseMenu=2;ReleaseLab=8;ReleaseMaps=15}[$SceneCheck]
            if ($i -ne $count -or !($events -match 'RTAO 1 RTGI 1') -or
                !($events -match 'NVIDIA DLSS evaluations [1-9]')) {throw "Incomplete capture. See $dest"}
        }
        Write-Output "Scene $dest"
        return
    }
    if ($Performance) {
        $labels='Park','City','Moving'
        if ($Turns) {$labels='ParkTurn','StreetTurn','Snap'}
        if ($Interiors) {$labels='Lounge','Hall','Outside'}
        if ($Road) {$labels='Minigun','Crates','Lamp'}
        if ($Grass) {$labels='Minigun','Crates','Grass'}
        if ($PerformanceFG2 -and !($events -match 'NGX 2x: [1-9]\d* generated')) {throw "Frame generation inactive in $dest"}
        $times=@($events -match 'RENDER_BENCH section ')
        if ($rc -or $times.Count -ne 6 -or $shots.Count -ne 3 -or $events -match 'FAILED|Critical:|device lost|Frame failed:' -or
            !($events -match 'RENDER_BENCH complete') -or !($events -match "RENDER_BENCH profile VKM3 4318 \d+ 1 $fg $rays") -or
            !($events -match 'Log file closed') -or !($events -match 'NVIDIA DLSS evaluations [1-9]')) {throw "Invalid benchmark. See $dest"}
        $measurements=for ($i=0;$i -lt 6;++$i) {
            $fields=($times[$i] -split 'section ')[1] -split '\s+'
            [int[]]$ms=$fields[3..98] | Sort-Object {[int]$_}
            if ([int]$fields[0] -ne $i -or ($ms|Measure-Object -Sum).Sum -ne [int]$fields[1] -or $ms.Count -ne 96 -or [int]$fields[1] -le 0) {throw 'Invalid samples'}
            [pscustomobject]@{View=$labels[$i%3]; Pass=1+[int]($i -ge 3); TimeMS=[int]$fields[1]; FPS=[Math]::Round(96000.0/[int]$fields[1],2); Median=($ms[47]+$ms[48])/2; P95=$ms[91]; Max=$ms[95]; DropDetail=$fields[2]}
        }
        $measurements | Export-Csv "$dest\Timing.csv" -NoTypeInformation
        $measurements | Format-Table
        for($i=0;$i -lt 3;++$i) {Copy-Item -LiteralPath $shots[$i].FullName -Destination "$dest\$($labels[$i]).png"}
        Write-Output "Benchmark $dest"
        return
    } elseif ($Materials) {
        $labels='Mirror','Shower','Table','Window','Bedroom','BedroomOff','WindowOff','TableOff','ShowerOff','MirrorOff',
                'Shield','ShieldOff','Vials','VialsHidden','Health','HealthHidden','Banner','BannerSide','Horizon','HorizonSide'
    } elseif ($Shield) {$labels+='Shield','ShieldSide'}
    if ($rc -or $events -match 'FAILED|Critical:|device lost' -or !($events -match 'START_TEST complete') -or
        !($events -match 'START_TEST restored VKM3 4318 \d+ 1 0 1 1 1 4') -or !($events -match 'Log file closed') -or
        !($events -match 'NVIDIA DLSS evaluations [1-9]') -or $labels.Count -ne $shots.Count -or
        (Get-Content "$sys\VulkanDrv.ini") -cne $preset) {throw "Startup failed. See $dest"}
    for ($i=0;$i -lt $shots.Count;++$i) {
        Copy-Item -LiteralPath $shots[$i].FullName -Destination "$dest\$($labels[$i]).png" -Force
    }
    if ($Materials) {
        & "$PSScriptRoot\check_shadows.ps1" $dest
        & "$PSScriptRoot\check_materials.ps1" $dest
    }
}
function Test-Sky {
    $url='CTF-Paydor-Alpha-2?Game=XGame.xCTFGame?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False'
    $hash=(Get-FileHash -LiteralPath "$sys\VulkanDrv.dll").Hash
    $fileVersion=(Get-Item -LiteralPath "$sys\VulkanDrv.dll").VersionInfo.ProductVersion
    $prefix=if ($MagmaTravel) {'Magma-'} elseif ($FrameSurfaces) {'Surfaces-'} elseif ($FrameOverlays) {'Overlays-'} elseif ($FrameDriver) {'FG2-'} else {'Sky-'}
    $height=if ($FrameOverlays) {1200} else {1080}
    $dest=Join-Path "$root\Results" ($prefix+$hash.Substring(0,12))
    [void][IO.Directory]::CreateDirectory($dest)
    $report="$dest\Sky.txt"
    Set-Content -LiteralPath $report -Encoding UTF8 -Value @(
        "VulkanDrv.dll $fileVersion SHA256 $hash",
        "nvngx_dlss.dll SHA256 $digest",
        ("CTF-Paydor-Alpha-2 SHA256 "+(Get-FileHash -LiteralPath "$scratch\Maps\CTF-Paydor-Alpha-2.ut2").Hash),
        "1920x$height, 32 ticks warmup, 48 ticks timed, frames 0-7 fixed, 8-15 strafe, fixed orientation, RTGI and RTAO on"
    )
    $profile=$entry.Replace($ini,"RenderDevice="+$classes.Vulkan,1)
    if ($FrameOverlays) {$profile=$profile.Replace('WindowedViewportY=1080','WindowedViewportY=1200')}
    $fg=0
    $modes=[ordered]@{DLAA=5;Quality=1;Off=0}
    if ($FrameDriver) {
        $fg=2
        $modes=[ordered]@{Quality=1}
        Add-Content -LiteralPath $report -Encoding UTF8 -Value "nvngx_dlssg.dll SHA256 $fgDigest"
    }
    foreach ($mode in $modes.Keys) {
        $sr=$modes[$mode]
        Set-Content -LiteralPath "$sys\Sky.ini" -Value $profile -Encoding Default
        Copy-Item -LiteralPath "$sys\DefUser.ini" -Destination "$sys\SkyUser.ini" -Force
        $settings=if ($FrameOverlays) {"VULKANMENU APPLY 3 $sr $fg 1 1 1 4"} else {"VULKANMENU APPLY 1 $sr $fg 1 1"}
        Set-Content -LiteralPath "$sys\VulkanDrv.ini" -Value $settings -Encoding ASCII
        Write-Output "Sky $mode ($dest)"
        Assert-Idle
        & python.exe -B $isolator --timeout 65 --system $sys $url '-ini=Sky.ini' '-userini=SkyUser.ini' '-log=Sky.log'
        $rc=$LASTEXITCODE
        $folder=Join-Path $dest $mode
        [void][IO.Directory]::CreateDirectory($folder)
        foreach ($log in 'Sky.log','VKDriver.log','VulkanBackend.log') {
            if (!(Test-Path -LiteralPath "$sys\$log")) {throw "Kein aktuelles Protokoll $log."}
            Move-Item -LiteralPath "$sys\$log" -Destination "$folder\$log" -Force
        }
        $gameLog=Get-Content -LiteralPath "$folder\Sky.log"
        $driverLog=Get-Content -LiteralPath "$folder\VKDriver.log"
        $backend=Get-Content -LiteralPath "$folder\VulkanBackend.log"
        $events=@($gameLog -match 'PAYDOR_CAM|VulkanDrv: ray level|level data unavailable|Critical:')+
            @($driverLog -match 'Start Vulkan|Vulkan ready|Stop Vulkan|failed:|NGX \d+x:')+
            @($backend -match 'triangle|geometry|DLSS|Ray queries|Lighting pass|World BLAS|NGX|fail|error')
        $events | Where-Object {$_ -notmatch 'PAYDOR_CAM sky '}
        Add-Content -LiteralPath $report -Encoding UTF8 -Value (@("",$mode)+$events)
        $views=@($events -match 'PAYDOR_CAM sky ')
        $elapsed=@($gameLog -match 'PAYDOR_CAM elapsed48ms ')
        if ($elapsed.Count -eq 1 -and $elapsed[0] -match 'elapsed48ms (\d+)' -and [int]$Matches[1] -gt 0) {
            $ms=[int]$Matches[1]
            $sample="$mode 48 fixed camera ticks in $ms ms, $([math]::Round(48000.0/$ms,2)) ticks/s before screenshots"
            Add-Content -LiteralPath $report -Encoding UTF8 -Value $sample
            Write-Output $sample
        }
        $count=if ($sr) {'[1-9]\d*'} else {'0'}
        if ($rc -or ($events -match 'FAILED|Critical:') -or !($events -match 'PAYDOR_CAM END 16') -or
            !($gameLog -match 'Log file closed') -or !($events -match ('PAYDOR_CAM version '+[regex]::Escape($fileVersion)+'$')) -or
            !($events -match "PAYDOR_CAM status VKM1 4318 \d+ $sr $fg 1 1$") -or
            !($events -match "Stop Vulkan after \d+ frames, DLSS $count, lighting [1-9]\d*, ray query [1-9]\d*") -or
            $views.Count -ne 16) {throw "Sky $mode nicht vollständig oder falsche Einstellungen."}
        if ($FrameDriver) {
            $stats=@($driverLog -match 'Stop Vulkan after ')
            $generation=@($driverLog -match 'NGX 2x:')
            if ($stats.Count -ne 1 -or $stats[0] -notmatch 'Stop Vulkan after ([1-9]\d*) frames') {throw 'Bildanzahl fehlt.'}
            $frames=[long]$Matches[1]
            if ($generation.Count -ne 1 -or $generation[0] -notmatch 'NGX 2x: ([1-9]\d*) generated, (\d+) presented$') {
                throw 'NGX 2x hat keine zusätzlichen Bilder erzeugt.'
            }
            $generated=[long]$Matches[1]; $presented=[long]$Matches[2]
            if ($presented -le $frames -or ($backend -match 'failed|error|device lost')) {throw 'Frame Generation oder Präsentation fehlgeschlagen.'}
            $summary="NGX 2x: $frames rendered, $generated generated, $presented submitted for presentation. Display timing was not measured."
            Add-Content -LiteralPath $report -Encoding UTF8 -Value $summary
            Write-Output $summary
        } elseif ($mode -eq 'DLAA') {$reference=$views}
        elseif (($views -join ';') -cne ($reference -join ';')) {throw 'Abweichende Kamerafahrt.'}
        $files=@(Get-ChildItem -LiteralPath "$scratch\ScreenShots" -File -Filter 'Shot*.png' | Sort-Object Name)
        $labels=@(0..15)
        if ($FrameOverlays) {
            if (!($gameLog -match 'PAYDOR_CAM details VKM3 4318 \d+ 1 2 1 1 1 4$') -or
                !($backend -match 'NGX Frame Generation: 2x at 1920x1200')) {throw 'Falsche Einstellungen für den Overlay-Test.'}
            $labels+='RifleBefore','RifleBurst','RifleAfter','DecalControl'
            if ($FrameSurfaces) {$labels+='Weapon','Grass','BlueFlag','RedFlag'}
            $labels+='Bounces'
            if ($MagmaTravel) {
                if (!($gameLog -match 'PAYDOR_CAM Magma complete') -or !($gameLog -match 'ray level CTF-Magma BSP')) {
                    throw 'CTF-Magma not loaded completely.'
                }
                $labels+='MagmaSky','MagmaLake'
            }
        }
        if ($files.Count -ne $labels.Count) {throw "Sky $mode, $($files.Count) von $($labels.Count) Bildern aufgenommen."}
        for ($i=0; $i -lt $files.Count; ++$i) {
            Move-Item -LiteralPath $files[$i].FullName -Destination "$folder\$($labels[$i]).png" -Force
        }
        if ($FrameOverlays) {Confirm-FrameOverlays $folder}
        if ($MagmaTravel) {Confirm-Magma $folder}
    }
    if (!$FrameDriver) {Measure-Sky $dest $report}
}
function Measure-WeaponEffects([string]$dest,[string]$device) {
    Add-Type -AssemblyName System.Drawing
    $scale=if ($Weapons4K) {2} else {1}
    # Bright beam samples between impact sparks and muzzle glow. Scorch
    # samples inside the smoke ring. Sample every other pixel in both axes.
    $bright=@()
    foreach ($phase in 'LinkBefore','LinkBeam1','LinkBeam2') {
        $bmp=[Drawing.Bitmap]::new("$dest\$device-$phase.png")
        try {
            if ($bmp.Width -ne (1920*$scale) -or $bmp.Height -ne (1080*$scale)) {throw "Unexpected resolution $($bmp.Width)x$($bmp.Height)."}
            $white=0
            for($y=485;$y -lt 755;$y+=2) {
                for($x=1014;$x -lt 1134;$x+=2) {
                    $c=$bmp.GetPixel(($x*$scale),($y*$scale))
                    if ($c.R -ge 210 -and $c.G -ge 240 -and $c.B -ge 210) {++$white}
                }
            }
            $bright+=$white
        } finally {$bmp.Dispose()}
    }
    $dark=@()
    foreach ($phase in 'RocketBefore','Decal') {
        $bmp=[Drawing.Bitmap]::new("$dest\$device-$phase.png")
        try {
            $count=0
            for($y=504;$y -lt 604;$y+=2) {
                for($x=922;$x -lt 1022;$x+=2) {
                    $c=$bmp.GetPixel(($x*$scale),($y*$scale))
                    if (($c.R+$c.G+$c.B) -lt 66) {++$count}
                }
            }
            $dark+=$count
        } finally {$bmp.Dispose()}
    }
    $a=[Drawing.Bitmap]::new("$dest\$device-RifleBefore.png")
    $b=[Drawing.Bitmap]::new("$dest\$device-RifleAfter.png")
    $darker=0
    try {
        for($y=475;$y -lt 605;++$y) {
            for($x=895;$x -lt 1025;++$x) {
                $c=$a.GetPixel(($x*$scale),($y*$scale))
                $d=$b.GetPixel(($x*$scale),($y*$scale))
                if (($c.R+$c.G+$c.B)-($d.R+$d.G+$d.B) -gt 16) {++$darker}
            }
        }
    } finally {$a.Dispose(); $b.Dispose()}
    # Compare identical views with the stock Cross5 widget on and off.
    # A bilinear-only sampler loses both single-texel arms at 1080p.
    $a=[Drawing.Bitmap]::new("$dest\$device-RifleBefore.png")
    $b=[Drawing.Bitmap]::new("$dest\$device-RifleHUD.png")
    $crosshair=0; $peak=0
    try {
        for($y=524*$scale;$y -lt 556*$scale;++$y) {
            for($x=944*$scale;$x -lt 976*$scale;++$x) {
                $c=$a.GetPixel($x,$y); $d=$b.GetPixel($x,$y)
                $delta=($d.R+$d.G+$d.B)-($c.R+$c.G+$c.B)
                if ($delta -gt 120) {++$crosshair}
                if ($delta -gt $peak) {$peak=$delta}
            }
        }
    } finally {$a.Dispose(); $b.Dispose()}
    $summary="$device $([int](1920*$scale))x$([int](1080*$scale))  bright core samples before/beam1/beam2 $($bright -join '/'), dark center samples before/after $($dark -join '/'), rifle darkening $darker, crosshair bright pixels $crosshair max RGB gain $peak"
    Write-Output $summary
    if ($bright[1]-$bright[0] -lt 50 -or $bright[2]-$bright[0] -lt 50 -or $dark[1]-$dark[0] -lt 1250 -or $darker -lt 8) {
        throw "Strahl oder Einschlag fehlt. $summary"
    }
    if ($crosshair -lt 12 -or $peak -lt 140) {throw "Fadenkreuz fehlt oder zu dunkel. $summary"}
}
function Test-Weapons {
    $hash=(Get-FileHash -LiteralPath "$sys\VulkanDrv.dll").Hash
    $dest=Join-Path "$root\Results" ("Weapons-"+$hash.Substring(0,12))
    $weaponIni=$ini
    if ($Weapons4K) {
        $dest+='-4K'
        $weaponIni=$ini.Replace("WindowedViewportX=1920","WindowedViewportX=3840").Replace("WindowedViewportY=1080","WindowedViewportY=2160")
    }
    if ($WithDLSS) {
        $srMode=if ($WeaponsBalancedFG) {'2 2 1 1'} else {'5 0 1 1'}
        $dest+=if ($WeaponsBalancedFG) {'-Balanced-FG2-RT'} else {'-DLAA-RT'}
        Set-Content -LiteralPath "$sys\VulkanDrv.ini" -Encoding ASCII -Value "VULKANMENU APPLY 1 $srMode"
    }
    [void][IO.Directory]::CreateDirectory($dest)
    $names='LinkBefore','LinkBeam1','LinkBeam2','RocketBefore','Impact','Decal','RifleHUD','RifleBefore','RifleAfter','Shadow'
    $report=@("VulkanDrv.dll SHA256 $hash",("DM-VulkanLab SHA256 "+(Get-FileHash -LiteralPath "$scratch\Maps\DM-VulkanLab.ut2").Hash))
    $weaponDevices=if($WeaponVulkanOnly){'Vulkan'}else{'D3D11','Vulkan'}
    foreach ($device in $weaponDevices) {
        Set-Content -LiteralPath "$sys\FX.ini" -Encoding Default -Value ($entry.Replace($weaponIni,"RenderDevice="+$classes[$device],1))
        Copy-Item -LiteralPath "$sys\DefUser.ini" -Destination "$sys\FXUser.ini" -Force
        Assert-Idle
        & python.exe -B "$root\Tools\isolated.py" --timeout 55 --system "$sys" $url '-ini=FX.ini' '-userini=FXUser.ini' '-log=FX.log'
        $rc=$LASTEXITCODE
        $lines=Get-Content -LiteralPath "$sys\FX.log"
        $events=@($lines -match 'FX_TEST|Critical:|Error:|Warning:')
        $events | Select-Object -Last 25
        $report+=''; $report+=$device; $report+=$events
        Copy-Item -LiteralPath "$sys\FX.log" -Destination "$dest\$device.log"
        if ($rc -or ($events -match 'FX_TEST FAILED|Critical:') -or !($events -match 'FX_TEST END') -or
            !($lines -match 'Log file closed')) {throw "Waffentest $device fehlgeschlagen."}
        if ($device -eq 'Vulkan') {
            $vk=Get-Content -LiteralPath "$sys\VKDriver.log"
            foreach ($aux in 'Beam.log','BeamMat.log','BeamEvent.log') {
                if (Test-Path -LiteralPath "$sys\$aux") {Copy-Item -LiteralPath "$sys\$aux" -Destination "$dest\$aux"}
            }
            if (($vk -match 'failed:') -or !($events -match 'FX_TEST status VKM1 ')) {throw 'Kein gültiger Vulkan-Durchlauf.'}
            if ($WithDLSS -and !($events -match "FX_TEST status VKM1 \d+ \d+ $srMode$")) {throw 'DLSS- und RT-Modus weichen ab.'}
            if ($WeaponsBalancedFG -and !($vk -match 'NGX 2x: [1-9]\d* generated,')) {throw 'Keine generierten Bilder im Waffentest.'}
            Copy-Item -LiteralPath "$sys\VulkanBackend.log" -Destination "$dest\VulkanBackend.log"
            Copy-Item -LiteralPath "$sys\VKDriver.log" -Destination "$dest\VKDriver.log"
        } elseif (!($lines -match 'D3D11Drv:')) {throw 'Direct3D 11 nicht bestätigt.'}
        $shots=@(Get-ChildItem -LiteralPath "$scratch\ScreenShots" -File -Filter 'Shot*.png' | Sort-Object Name)
        if ($shots.Count -ne $names.Count) {throw "Waffentest $device, $($shots.Count) von $($names.Count) Aufnahmen."}
        for ($i=0; $i -lt $names.Count; ++$i) {
            Move-Item -LiteralPath $shots[$i].FullName -Destination "$dest\$device-$($names[$i]).png" -Force
        }
        $summary=Measure-WeaponEffects $dest $device
        $summary
        $report+=$summary
        if ($device -eq 'Vulkan' -and $WeaponsBalancedFG) {
            $impact=@(Get-Content -LiteralPath "$dest\VulkanBackend.log" | Where-Object {$_ -match '^Native impact decals:'})
            if (!$impact.Count) {throw 'Keine Einschussmarken in Ausgabeauflösung.'}
            $report+=$impact
        }
    }
    Set-Content -LiteralPath "$dest\Weapons.txt" -Encoding UTF8 -Value $report
    Write-Output "Waffentest unter $dest"
}
function Measure-Mirror([string]$dest) {
    # Track the orange LEDs on the reflected chart and post. Both objects lie
    # behind the player. A flat image, screen-space copy or missing target
    # cannot produce their different displacements under lateral motion.
    if (!('MirrorParallax' -as [type])) {
        Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Drawing;
using System.IO;
public static class MirrorParallax {
    // Measure the centroid of the LED itself. The wall alongside the post
    // moves at a different rate, so matching a wider patch biases the result.
    static double Marker(Bitmap frame, Rectangle patch, bool violet) {
        int samples=0; long sum=0;
        for(int y=patch.Top; y<patch.Bottom; ++y)
            for(int x=patch.Left; x<patch.Right; ++x) {
                var p=frame.GetPixel(x,y);
                bool match=violet ? p.B>p.R+30 && p.R>p.G+10
                                  : p.R>100 && p.R>1.5*p.G && p.G>p.B+20;
                if(match) { sum+=x; ++samples; }
            }
        if(samples<64) throw new InvalidDataException("Missing reflected LED in "+patch);
        return (double)sum/samples;
    }
    static double Chart(Bitmap frame) {
        var area=new Rectangle(760,448,400,58);
        double right=Marker(frame,area,false), left=Marker(frame,area,true);
        if(right-left<90 || right-left>164)
            throw new InvalidDataException("Unexpected orientation or size of the reflected colour bars");
        return (left+right)*.5;
    }
    static double Difference(Bitmap a, Bitmap b, Rectangle patch) {
        long rgb=0;
        for(int y=patch.Top;y<patch.Bottom;++y)
            for(int x=patch.Left;x<patch.Right;++x){
                var p=a.GetPixel(x,y);
                var q=b.GetPixel(x,y);
                rgb+=Math.Abs(p.R-q.R)+Math.Abs(p.G-q.G)+Math.Abs(p.B-q.B);
            }
        return rgb/(3.0*patch.Width*patch.Height);
    }
    public static string CheckReflections(string path) {
        using(var on=new Bitmap(Path.Combine(path,"MirrorOn.png")))
        using(var off=new Bitmap(Path.Combine(path,"MirrorOff.png")))
        using(var near=new Bitmap(Path.Combine(path,"ClosePlayer.png")))
        using(var a=new Bitmap(Path.Combine(path,"PlayerA.png")))
        using(var b=new Bitmap(Path.Combine(path,"PlayerB.png"))){
            Chart(on);
            double change=Difference(on,off,new Rectangle(760,448,400,58));
            if(change<15) throw new InvalidDataException("Mirror switch did not remove the test chart");
            // In the close-up the gold shoulder armour lies below the chart.
            int gold=0;
            for(int y=580;y<900;y+=2)for(int x=810;x<1110;x+=2){
                var p=near.GetPixel(x,y);
                if(p.R>65 && p.R>p.B+20 && p.G>p.B+10) ++gold;
            }
            if(gold<60) throw new InvalidDataException("Missing textured first-person reflection");
            double rotor=Difference(a,b,new Rectangle(914,446,92,92));
            return "Mirror toggle delta "+Math.Round(change,2)+", armour samples "+gold+", rotor RGB change "+Math.Round(rotor,2);
        }
    }
    // A real projectile crosses behind a fixed camera. Subtract the empty
    // panel above the chart and locate the bright moving effect, regardless
    // of whether the green trail or the white-hot core is dominant.
    static double BoltCentre(Bitmap empty, Bitmap shot) {
        long sum=0;
        int n=0;
        for(int y=260;y<455;y++)for(int x=590;x<1330;x++) {
            var a=empty.GetPixel(x,y);
            var b=shot.GetPixel(x,y);
            if(b.G>a.G+46 && b.G>=b.R && b.G>=b.B){sum+=x;n++;}
        }
        if(n<35) throw new InvalidDataException("Missing reflected plasma, pixels "+n);
        return (double)sum/n;
    }
    public static string CheckWeaponEffects(string path) {
        using(var empty=new Bitmap(Path.Combine(path,"MirrorOn.png")))
        using(var a=new Bitmap(Path.Combine(path,"BoltA.png")))
        using(var b=new Bitmap(Path.Combine(path,"BoltB.png")))
        using(var idle=new Bitmap(Path.Combine(path,"BeforeBeam.png")))
        using(var beam=new Bitmap(Path.Combine(path,"Beam.png"))){
            double x0=BoltCentre(empty,a), x1=BoltCentre(empty,b);
            // The beam runs across the centre of the room along X. Check its
            // horizontal extent to rule out a flash at either endpoint.
            int span=0;
            for(int x=830;x<1090;x++)for(int y=560;y<690;y++) {
                var off=idle.GetPixel(x,y);
                var on=beam.GetPixel(x,y);
                if(on.G>off.G+45 && on.G>=on.R && on.G>=on.B) {span++;break;}
            }
            string result="Mirror projectile X "+Math.Round(x0)+" to "+Math.Round(x1)+", beam columns "+span;
            if((x0-960)*(x1-960)>=0 || Math.Abs(x0-x1)<150 || span<130)
                throw new InvalidDataException("Missing off-camera weapon effects. "+result);
            return result;
        }
    }
    public static string CheckSurface(string path) {
        // The camera is stationary. Compare the molten block against a
        // static control region to keep temporal noise from passing the test.
        using(var a=new Bitmap(Path.Combine(path,"SurfaceA.png")))
        using(var b=new Bitmap(Path.Combine(path,"SurfaceB.png"))){
            if(a.Width!=1920 || a.Height!=1080 || a.Size!=b.Size)
                throw new InvalidDataException("Expected 1920x1080 for Surface");
            double molten=Difference(a,b,new Rectangle(760,340,400,400));
            double control=Difference(a,b,new Rectangle(30,340,150,400));
            string result="Surface mean RGB change "+Math.Round(molten,2)+", control "+Math.Round(control,2);
            if(molten<2.0 || molten<control+1.5)
                throw new InvalidDataException("Missing material animation. "+result);
            return result;
        }
    }
    // Measure the settled mark, after the rocket flash has dissipated.
    // Compare the centre to equal-sized areas of glass on either side.
    static double Darkening(Bitmap before, Bitmap after, Rectangle region, out int dark) {
        long delta=0;
        dark=0;
        for(int y=region.Top;y<region.Bottom;y++)for(int x=region.Left;x<region.Right;x++){
            var a=before.GetPixel(x,y);
            var b=after.GetPixel(x,y);
            int change=(a.R+a.G+a.B)-(b.R+b.G+b.B);
            delta+=change;
            if(change>=30)++dark;
        }
        return delta/(3.0*region.Width*region.Height);
    }
    public static string CheckImpact(string path) {
        using(var before=new Bitmap(Path.Combine(path,"BeforeRocket.png")))
        using(var after=new Bitmap(Path.Combine(path,"RocketDecal.png")))
        using(var rifle=new Bitmap(Path.Combine(path,"BeforeRifle.png")))
        using(var marks=new Bitmap(Path.Combine(path,"RifleMarks.png"))){
            if(before.Width!=1920 || before.Height!=1080 || before.Size!=after.Size ||
               before.Size!=rifle.Size || before.Size!=marks.Size)
                throw new InvalidDataException("Expected 1920x1080 for mirror impacts");
            int dark,ignored,small;
            var centre=new Rectangle(900,480,120,120);
            double burn=Darkening(before,after,centre,out dark);
            double left=Darkening(before,after,new Rectangle(734,480,120,120),out ignored);
            double right=Darkening(before,after,new Rectangle(1066,480,120,120),out ignored);
            // Bullet holes overlap the moving reflected player and rotor.
            // Record the spot contrast without treating movement as a hit.
            double rifleDelta=Darkening(rifle,marks,new Rectangle(928,508,64,64),out small);
            string result="Mirror burn darkening "+Math.Round(burn,2)+"/255, controls "
                +Math.Round(left,2)+"/"+Math.Round(right,2)+", pixels darker by >=10/255: "+dark
                +"/14400. Rifle centre (diagnostic) "+Math.Round(rifleDelta,2)+"/255, "+small+"/4096";
            if(dark<centre.Width*centre.Height/4 || burn<8 || burn<Math.Max(left,right)+5)
                throw new InvalidDataException("Missing localised rocket mark. "+result);
            return result;
        }
    }
    public static string CheckAO(string path) {
        using(var off=new Bitmap(Path.Combine(path,"SurfaceAOOff.png")))
        using(var on=new Bitmap(Path.Combine(path,"SurfaceAOOn.png"))){
            // Same camera as SurfaceA/B. Include the contact edges around
            // the grate, side block and plinths, excluding animated steel.
            if(off.Width!=1920 || off.Height!=1080 || off.Size!=on.Size)
                throw new InvalidDataException("Expected 1920x1080 for AO");
            long delta=0, abs=0;
            int n=0, darker=0;
            foreach(var region in new[]{new Rectangle(100,320,500,450),
                new Rectangle(1260,320,500,450),new Rectangle(100,840,1660,210)})
                for(int y=region.Top;y<region.Bottom;y++)for(int x=region.Left;x<region.Right;x++){
                    var a=off.GetPixel(x,y);
                    var b=on.GetPixel(x,y);
                    int change=(a.R+a.G+a.B)-(b.R+b.G+b.B);
                    delta+=change;abs+=Math.Abs(change);++n;
                    if(change>=9)++darker;
                }
            double mean=delta/(3.0*n);
            string result="Surface AO off vs on, static areas: mean darkening "+Math.Round(mean,3)
                +"/255, absolute mean "+Math.Round(abs/(3.0*n),3)+", pixels darker by >=3/255: "+darker+" of "+n;
            // Require broad, directional darkening. Small bidirectional
            // changes from temporal jitter should not count as AO.
            if(mean<0.35 || darker<n/100)
                throw new InvalidDataException("Missing ambient occlusion. "+result);
            return result;
        }
    }
    public static string CompareLighting(string path) {
        using(var idle=new Bitmap(Path.Combine(path,"ShieldOff.png")))
        using(var shield=new Bitmap(Path.Combine(path,"ShieldOn.png")))
        using(var matte=new Bitmap(Path.Combine(path,"MetalOff.png")))
        using(var metal=new Bitmap(Path.Combine(path,"MetalOn.png")))
        using(var dark=new Bitmap(Path.Combine(path,"GIOff.png")))
        using(var lit=new Bitmap(Path.Combine(path,"GIOn.png")))
        using(var cold=new Bitmap(Path.Combine(path,"SurfaceAOOff.png")))
        using(var warm=new Bitmap(Path.Combine(path,"SurfaceGIOn.png")))
        using(var single=new Bitmap(Path.Combine(path,"Bounce1.png")))
        using(var multi=new Bitmap(Path.Combine(path,"Bounce4.png"))){
            // Both the shield and shooter are behind the camera. The neutral
            // DM skin emits green, unlike the armour and environment.
            int green=0;
            for(int y=310;y<780;y++)for(int x=730;x<1190;x++){
                var a=idle.GetPixel(x,y);
                var b=shield.GetPixel(x,y);
                if(b.G>a.G+20 && b.G>b.R+12 && b.G>b.B+12) ++green;
            }
            double reflect=Difference(matte,metal,new Rectangle(715,295,490,490));
            int brighter;
            var alcove=new Rectangle(350,200,1220,800);
            double gi=Darkening(lit,dark,alcove,out brighter);
            double giChange=Difference(lit,dark,alcove);
            // The higher bounce count reveals ceiling lights through the
            // water and vertical mirror. Check newly lit samples as well
            // as mean change to avoid counting the rippling water alone.
            double pool=Difference(single,multi,new Rectangle(600,514,740,260));
            int highlights=0;
            for(int y=514;y<774;y++)for(int x=600;x<1340;x++)
                if(multi.GetPixel(x,y).B>single.GetPixel(x,y).B+50) ++highlights;
            // The left side of the white block faces a hidden emissive
            // surface. A neutral exposure lift alone cannot pass this test.
            double shift=0;
            for(int y=455;y<645;y++)for(int x=1205;x<1325;x++){
                var a=cold.GetPixel(x,y);var b=warm.GetPixel(x,y);
                shift+=(b.R-b.B)-(a.R-a.B);
            }
            shift/=22800;
            if(shift<15) throw new InvalidDataException("Missing warm GI transfer: "+shift);
            string result="Lava red-blue shift "+Math.Round(shift,2)+", reflected shield green pixels "+green+", metal RGB delta "+Math.Round(reflect,3)
                +", GI RGB delta "+Math.Round(giChange,3)+", mean gain "+Math.Round(gi,3)
                +"/255, pixels brighter by >=10/255: "+brighter
                +", 1 vs 4 bounces over water "+Math.Round(pool,3)+", brighter highlights "+highlights;
            if(green<500) throw new InvalidDataException("Missing reflected shield. "+result);
            if(reflect<1) throw new InvalidDataException("Missing metallic reflection. "+result);
            if(giChange<1 || brighter<400) throw new InvalidDataException("Missing indirect light. "+result);
            if(pool<2 || highlights<100) throw new InvalidDataException("Missing secondary reflection. "+result);
            return result;
        }
    }
    public static string Check(string path,int sign) {
        using(var centre=new Bitmap(Path.Combine(path,"Centre.png")))
        using(var side=new Bitmap(Path.Combine(path,sign<0?"MinusX.png":"PlusX.png"))) {
            if(centre.Width!=1920 || centre.Height!=1080 || side.Size!=centre.Size)
                throw new InvalidDataException("Expected 1920x1080");
            // Mirror Y=1780, eye Y=1540. Virtual depths 1728 (chart at
            // Y=292) and 676 (post at Y=1344). Shift=focal*144/depth.
            var band=new Rectangle(1060,564,720,76);
            double chart=Math.Round((Chart(side)-Chart(centre))*sign,1);
            double post=Math.Round((Marker(side,band,false)-Marker(centre,band,false))*sign,1);
            string result="X="+(144*sign)+" chart "+chart+" px, post "+post+" px";
            if(chart<50 || chart>94 || post<chart*2.35 || post>chart*2.8)
                throw new InvalidDataException("Unexpected mirror parallax. "+result);
            return result;
        }
    }
}
'@
    }
    [MirrorParallax]::Check($dest,-1)
    [MirrorParallax]::Check($dest,1)
    [MirrorParallax]::CheckSurface($dest)
    [MirrorParallax]::CheckReflections($dest)
    [MirrorParallax]::CheckWeaponEffects($dest)
    [MirrorParallax]::CheckImpact($dest)
    [MirrorParallax]::CheckAO($dest)
    [MirrorParallax]::CompareLighting($dest)
}
function Test-Mirror {
    # Check the exact input packages for the opaque panel and absence of
    # ScriptedTexture/DrawPortal before evaluating the rendered images.
    & python.exe -B "$root\Benchmark\Map\verify.py" "$scratch\Maps\DM-VulkanLab.ut2" "$scratch\Textures\HammLabMaterials.utx"
    if ($LASTEXITCODE) {throw 'Ungültige Spiegel-Testkarte.'}
    $hash=(Get-FileHash -LiteralPath "$sys\VulkanDrv.dll").Hash
    $sr=if ($WithDLSS) {5} else {0}
    $dest=Join-Path "$root\Results" ("Mirror-"+$hash.Substring(0,12)+"-SR$sr")
    $lighting=[int]$MirrorLighting.IsPresent
    if ($MirrorLighting) {$dest+='-RT'}
    [void][IO.Directory]::CreateDirectory($dest)
    $names='Centre','MinusX','PlusX','Close','Benchmark','ObliqueLeft','ObliqueRight','Grazing','PlayerA','PlayerB','SurfaceA','SurfaceB','ClosePlayer','Ragdoll','MirrorOff','MirrorOn','BoltA','BoltB','BeforeBeam','Beam','BeforeRocket','RocketImpact','RocketDecal','BeforeRifle','RifleMarks','SurfaceAOOff','SurfaceAOOn'
    $names+='ShieldOff','ShieldOn','ShieldPlayer','MetalOff','MetalOn','GIOff','GIOn','Bounce1','Bounce4','SurfaceGIOn'
    $report=@("VulkanDrv.dll SHA256 $hash",("DM-VulkanLab SHA256 "+(Get-FileHash -LiteralPath "$scratch\Maps\DM-VulkanLab.ut2").Hash),
        ("HammLabMaterials SHA256 "+(Get-FileHash -LiteralPath "$scratch\Textures\HammLabMaterials.utx").Hash))
    Set-Content -LiteralPath "$sys\MenuBench.ini" -Encoding Default -Value ($entry.Replace($ini,"RenderDevice="+$classes.Vulkan,1))
    # The mirror must work without enabling either lighting effect.
    Set-Content -LiteralPath "$sys\VulkanDrv.ini" -Encoding ASCII -Value "VULKANMENU APPLY 1 $sr 0 $lighting $lighting"
    Assert-Idle
    $deadline=if ($MirrorLighting) {300} else {130}
    & python.exe -B "$root\Tools\isolated.py" --timeout $deadline --system "$sys" $url '-ini=MenuBench.ini' '-userini=MenuUser.ini' '-log=Mirror.log'
    $rc=$LASTEXITCODE
    Write-Output "Spiegeltest unter $dest"
    $shots=@(Get-ChildItem -LiteralPath "$scratch\ScreenShots" -File -Filter 'Shot*.png' | Sort-Object Name)
    for ($i=0; $i -lt $shots.Count; ++$i) {
        $file=if ($shots.Count -eq $names.Count) {$names[$i]+'.png'} else {'Partial-'+$shots[$i].Name}
        Move-Item -LiteralPath $shots[$i].FullName -Destination "$dest\$file" -Force
    }
    foreach ($log in 'Mirror.log','VKDriver.log','VulkanBackend.log') {
        Copy-Item -LiteralPath "$sys\$log" -Destination $dest -Force
    }
    $gameLog=Get-Content -LiteralPath "$sys\Mirror.log"
    $vk=Get-Content -LiteralPath "$sys\VKDriver.log"
    $backend=Get-Content -LiteralPath "$sys\VulkanBackend.log"
    $events=@($gameLog -match 'MIRROR_TEST|VulkanDrv: ray level|Lab mirror ready|Critical:')+
        @($vk -match 'Start Vulkan|Stop Vulkan|failed:')+
        @($backend -match 'Ray-traced mirrors|World BLAS|Ray queries|DLSS evaluations|failed|error')
    $events
    if ($shots.Count -ne $names.Count) {throw "Spiegeltest unvollständig, $($shots.Count) Aufnahmen."}
    # Confirm ray queries were dispatched as well as a panel being present.
    if ($rc -or ($events -match 'failed|Critical:|Lab mirror ready') -or !($gameLog -match 'Log file closed') -or
        !($gameLog -match "MIRROR_TEST status VKM1 \d+ \d+ $sr 0 $lighting $lighting$") -or !($gameLog -match "MIRROR_TEST END $($names.Count)$") -or
        !($vk -match 'Stop Vulkan after [1-9]\d* frames, .+ray query [1-9]\d*') -or !($backend -match 'Ray-traced mirrors active: [1-9]\d* panel.+60 lights') -or
        !($backend -match 'World BLAS built: .+, [1-9]\d* level') -or
        ($WithDLSS -and !($backend -match 'NVIDIA DLSS evaluations [1-9]\d*'))) {throw 'RT-Spiegel oder Konfiguration nicht bestätigt.'}
    $summary=Measure-Mirror $dest
    $summary
    Set-Content -LiteralPath "$dest\Mirror.txt" -Encoding UTF8 -Value ($report+$events+$summary)
}
function Test-Paydor {
    $url='CTF-Paydor-Alpha-2?Game=XGame.xCTFGame?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False'
    $views='Bridge','Flag','Terrain','Skyline','Interior','Carton','Lawn','Health','Animal','Street','Promenade'
    $dest=Join-Path $root 'Results'
    if ($PaydorLighting) {
        $sr=if ($WithDLSS) {5} else {0}
        $hash=(Get-FileHash -LiteralPath "$sys\VulkanDrv.dll").Hash.Substring(0,12)
        $dest=Join-Path $dest "Paydor-$hash-SR$sr-RT"
        Set-Content -LiteralPath "$sys\VulkanDrv.ini" -Encoding ASCII -Value "VULKANMENU APPLY 1 $sr 0 1 1"
    }
    $report=@('CTF-Paydor-Alpha-2, Win64, Direct 3D 11 und natives Vulkan', (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'))
    foreach ($path in "$scratch\Maps\CTF-Paydor-Alpha-2.ut2","$sys\VulkanDrv.dll","$sys\D3D11Drv.dll") {
        $report+=((Split-Path -Leaf $path)+' SHA256 '+(Get-FileHash -LiteralPath $path).Hash)
    }
    foreach ($device in 'D3D11','Vulkan') {
        $log="Paydor-$device.log"
        $profile="Paydor-$device.ini"
        $user="PaydorUser-$device.ini"
        $config=$entry.Replace($ini,"RenderDevice="+$classes[$device],1)
        Set-Content -LiteralPath "$sys\$profile" -Value $config -Encoding Default
        Copy-Item -LiteralPath "$sys\DefUser.ini" -Destination "$sys\$user"
        Write-Output "CTF-Paydor-Alpha-2 mit $device"
        Assert-Idle
        & python.exe -B $isolator --timeout 65 --system $sys $url "-ini=$profile" "-userini=$user" "-log=$log"
        $status=$LASTEXITCODE
        if (!(Test-Path -LiteralPath "$sys\$log")) {throw "Kein Spielprotokoll für $device."}
        $lines=Get-Content -LiteralPath "$sys\$log"
        $events=@($lines -match 'PAYDOR_CAM|Frame failed:|Critical:|Failed to load')
        $events| Select-Object -Last 14
        if ($status -or ($lines -match 'PAYDOR_CAM FAILED|Frame failed:|Critical:') -or
            !($lines -match ("PAYDOR_CAM END "+$views.Count+'$')) -or !($lines -match "Game class is 'xCTFGame'") -or
            !($lines -match 'Log file closed')) {throw "Unvollständiger Durchlauf mit $device."}
        if ($device -eq 'Vulkan' -and !($lines -match 'PAYDOR_CAM status VKM1 ')) {throw 'Keine Antwort von VulkanDrv.'}
        if ($device -eq 'Vulkan' -and $PaydorLighting) {
            $vk=Get-Content -LiteralPath "$sys\VKDriver.log"
            if (!($lines -match "PAYDOR_CAM status VKM1 \d+ \d+ $sr 0 1 1$") -or
                !($lines -match 'ray level .* mesh [1-9]\d* terrain [1-9]\d*') -or
                !($vk -match 'Stop Vulkan after [1-9]\d* frames, .+ray query [1-9]\d*')) {
                throw 'RT-Szene und Einstellungen für Paydor nicht bestätigt.'
            }
            $report+=@($lines -match 'ray level ')+@($vk -match 'Stop Vulkan after')
        }
        if ($device -eq 'D3D11' -and !($lines -match 'D3D11Drv:')) {throw 'Direct3D 11 nicht bestätigt.'}
        $report+=''; $report+=$device; $report+=$events
        $coords=@($events -match 'PAYDOR_CAM shot ')
        if ($coords.Count -ne $views.Count) {throw 'Fehlende Kamerapositionen.'}
        if ($device -eq 'D3D11') {$reference=$coords}
        elseif (($reference -join ';') -cne ($coords -join ';')) {throw 'Kameras weichen voneinander ab.'}
        $files=@(Get-ChildItem -LiteralPath "$scratch\ScreenShots" -File -Filter 'Shot*.png' | Sort-Object Name)
        if ($files.Count -ne $views.Count) {throw "Falsche Anzahl Aufnahmen mit $device."}
        for ($i=0; $i -lt $views.Count; ++$i) {
            $stem="Paydor-$($views[$i])-$device.png"
            Move-Item -LiteralPath $files[$i].FullName -Destination "$scratch\$stem"
        }
    }
    Add-Type -AssemblyName System.Drawing
    $report+=''
    $report+='Mittlere absolute RGB-Abweichung (0 bis 255), oben / Mitte / unten. Dunkelanteil in Vulkan.'
    $report+='Jede 24. Zeile und Spalte, je ein Bild pro Ansicht. Animationen laufen in beiden Durchgängen unabhängig.'
    foreach ($view in $views) {
        $metrics=Compare-PaydorImages "$scratch\Paydor-$view-D3D11.png" "$scratch\Paydor-$view-Vulkan.png"
        $summary="$view  $metrics"
        Write-Output $summary
        $report+=$summary
    }
    [void][IO.Directory]::CreateDirectory($dest)
    foreach ($view in $views) {
        foreach ($device in 'D3D11','Vulkan') {Copy-Item -LiteralPath "$scratch\Paydor-$view-$device.png" -Destination $dest}
    }
    if ($PaydorLighting) {
        foreach ($log in 'VKDriver.log','VulkanBackend.log') {
            Copy-Item -LiteralPath "$sys\$log" -Destination $dest
        }
    }
    $report+=Measure-PaydorMaterials $dest
    $report[-1]
    Set-Content -LiteralPath "$dest\Paydor-Report.txt" -Value $report -Encoding UTF8
    Write-Output "Vergleich unter $dest\Paydor-Report.txt"
}
$null=New-Item -ItemType Directory -Path $scratch
try {
    Write-Output "Menütest in $scratch"
    foreach ($folder in 'System','Maps','Textures','Save','Saves','ScreenShots','Cache','Logs','Music','HammRoute\Classes') {
        [void][IO.Directory]::CreateDirectory("$scratch\$folder")
    }
    $drivers='ALAudio.dll','AntiDrv.dll','Core.dll','D3D11Drv.dll','D3D9Drv.dll','D3DDrv.dll','OpenGLDrv.dll','Engine.dll','Editor.dll','Fire.dll','IpDrv.dll','Onslaught.dll','UWeb.dll','XGame.dll','XInterface.dll','WinDrv.dll','Window.dll','DefOpenAL32.dll','ogg.dll','vorbis.dll','vorbisfile.dll','dinterface.dll','ImpersonatorLib_rd.dll','UTV2004.dll'
    Get-ChildItem -LiteralPath $source -File | Where-Object {
        $_.Name -in $drivers -or $_.Name -in 'UCC.exe','UT2004.exe','Default.ini','DefUser.ini','Engine.dat','Packages.md5','Manifest.ini','ServerFilters.ini','UPlaylists.ini' -or
        ($_.Extension -in '.int','.u','.ucl','.upl' -and $_.BaseName -notin 'VulkanMenu','HammRoute','VulkanDrv','DM-VulkanLab','DM-HammLab')
    } | ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $sys }
    $menuPackage=if ($BenchmarkMenu) {$BenchmarkMenu} else {"$PSScriptRoot\System\VulkanMenu.u"}
    Copy-Item -LiteralPath $menuPackage -Destination $sys
    if ($NativeDriver) {
        $driver=if ($SkyDriver) {$SkyDriver} elseif ($PaydorDriver) {$PaydorDriver} elseif ($WeaponsDriver) {$WeaponsDriver} elseif ($MirrorDriver) {$MirrorDriver} else {"$root\build\Native\VulkanDrv.dll"}
        Copy-Item -LiteralPath $driver -Destination "$sys\VulkanDrv.dll"
        Write-Output ("VulkanDrv.dll SHA256 " + (Get-FileHash -LiteralPath "$sys\VulkanDrv.dll").Hash)
    }
    if ($WithDLSS) {
        $lib="$sys\nvngx_dlss.dll"
        Copy-Item -LiteralPath "$root\external\DLSS\lib\Windows_x86_64\rel\nvngx_dlss.dll" -Destination $lib
        $digest=(Get-FileHash -LiteralPath $lib -Algorithm SHA256).Hash
        if ($digest -cne 'D00B5B0AB29C3CA101B70C3A5ECB3A01B7EF33766A3383A28A18623083E6123E') {throw 'Falsche DLSS-Prüfsumme.'}
        $sig=Get-AuthenticodeSignature -LiteralPath $lib
        if ($sig.Status -ne 'Valid' -or
            $sig.SignerCertificate.Thumbprint -ne '7B7B0B6697AFB438CF6F65A155F00E86676FB186' -or
            $sig.SignerCertificate.GetNameInfo('SimpleName',$false) -ne 'NVIDIA Corporation') {throw 'Ungültige DLSS-Herstellersignatur.'}
        Write-Output "NVIDIA DLSS SHA256 $digest"
        if ($FrameDriver -or $WeaponsBalancedFG -or $StartupDriver) {
            $fgLib="$sys\nvngx_dlssg.dll"
            Copy-Item -LiteralPath "$root\external\DLSS\lib\Windows_x86_64\rel\nvngx_dlssg.dll" -Destination $fgLib
            $fgDigest=(Get-FileHash -LiteralPath $fgLib -Algorithm SHA256).Hash
            if ($fgDigest -cne '8D59D49B36410DD6B62FEF2503A5871D347415BD85D943FA0848563A95DD50C7') {throw 'Falsche DLSSG-Prüfsumme.'}
            $fgSig=Get-AuthenticodeSignature -LiteralPath $fgLib
            if ($fgSig.Status -ne 'Valid' -or $fgSig.SignerCertificate.Thumbprint -ne $sig.SignerCertificate.Thumbprint -or
                $fgSig.SignerCertificate.GetNameInfo('SimpleName',$false) -ne 'NVIDIA Corporation') {throw 'Ungültige DLSSG-Herstellersignatur.'}
            Write-Output "NVIDIA DLSSG SHA256 $fgDigest"
        }
    }
    if ($Paydor) {
        $isolator="$root\..\CTF-Paydor\Source\Alpha-2\Build\ut-isolated.py"
        if ($SceneCheck -like 'Release*' -and !(Test-Path -LiteralPath $isolator)) {
            $isolator="$root\Tools\isolated.py"
        }
        $isolator=(Resolve-Path -LiteralPath $isolator).ProviderPath
        Copy-Item -LiteralPath "$PSScriptRoot\Smoke\Paydor.uc","$root\Benchmark\Route\HammRoute\Classes\Eye.uc" -Destination "$scratch\HammRoute\Classes"
        if ($SkyDriver -or $PaydorLighting) {
            # The native ray scene reads map dependencies from adjacent
            # directories, independently of UE2's INI search paths. Use
            # existing filenames only. A map never supplies a path.
            $names=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
            $maps=@('CTF-Paydor-Alpha-2')
            if ($SceneCheck -like 'Release*') {$maps=@()}
            if ($SceneCheck -in 'Foundry','Sweep','Basins','Detail','Pads','Room','ReleaseMaps') {
                if ($SceneCheck -in 'Pads','Room') {
                    $maps=@('ONS-Adara')
                    if ($SceneCheck -eq 'Pads') {$maps+='DM-Gael'}
                    foreach ($pkg in 'AbaddonTerrain','EndTextures','AlleriaHardwareBrush','HumanoidHardwareBrush','MechStandard','X_AW-Cubes','Pipe_Set','DavesTextures') {
                        [void]$names.Add($pkg)
                    }
                } elseif ($SceneCheck -eq 'Detail') {
                    $maps=@('DM-Icetomb','ONS-Adara','DM-DE-Osiris2')
                    foreach ($pkg in 'AbaddonTerrain','EndTextures','AlleriaHardwareBrush','HumanoidHardwareBrush','ArboreaHardwareBrush','Egypt_tech_Epic','MechStandard') {
                        [void]$names.Add($pkg)
                    }
                } elseif ($SceneCheck -eq 'ReleaseMaps') {
                    $maps=@('DM-Icetomb','DM-Rankin','DM-Corrugation','DM-1on1-Albatross','CTF-1on1-Joust')
                    foreach ($pkg in 'XGame_StaticMeshes','XGameTextures','TeamSymbols_UT2003','AbaddonTerrain','EndTextures',
                            'AlleriaHardwareBrush','HumanoidHardwareBrush','ArboreaHardwareBrush','Egypt_tech_Epic','MechStandard',
                            'cf_tex02','AbaddonHardware','AbaddonHardwareBrush','PickupSkins'){
                        [void]$names.Add($pkg)
                    }
                } elseif ($SceneCheck -eq 'Basins') {
                    $maps=@('DM-Corrugation','DM-Icetomb','CTF-Orbital2','CTF-Smote','DM-Gael','DM-Insidious','DM-HyperBlast2','DM-Rankin','AS-Glacier','AS-Mothership','ONS-Adara')
                    # The stock monitor class and nested lava materials import these indirectly.
                    foreach ($pkg in 'XGame_StaticMeshes','XGameTextures','TeamSymbols_UT2003','AbaddonTerrain','EndTextures',
                            'AlleriaHardwareBrush','HumanoidHardwareBrush','ArboreaHardwareBrush','Egypt_tech_Epic','MechStandard') {
                        [void]$names.Add($pkg)
                    }
                } elseif ($SceneCheck -eq 'Sweep') {
                    $maps=@('DM-Compressed','DM-Corrugation','CTF-December','CTF-Face3','CTF-Lostfaith','CTF-Orbital2','CTF-Smote')
                    foreach ($pkg in 'ArboreaHardwareBrush','TowerTerrain') {[void]$names.Add($pkg)}
                } else {$maps=@('DM-Inferno','DM-Compressed','DM-Corrugation','DM-DE-Ironic')}
                foreach ($level in $maps) {
                    Copy-Item -LiteralPath "$game\Maps\$level.ut2" -Destination "$scratch\Maps"
                }
                foreach ($pkg in 'CP_Effects1','wm_textures','dom-goose','CubeMaps','FireEngine','AWGlobal','MikeDemoLevel','H_E_L_Ltx','DEBonusTextures','EpicParticles','UCGeneric'){
                    [void]$names.Add($pkg)
                }
            }
            if ($SceneCheck -eq 'Showcase') {
                $maps=@('CTF-Face3','DM-1on1-Albatross','CTF-Grendelkeep','DM-1on1-Crash','DM-Asbestos')
                foreach ($level in $maps) {
                    Copy-Item -LiteralPath "$game\Maps\$level.ut2" -Destination "$scratch\Maps"
                }
                foreach ($pkg in 'dom-goose','CubeMaps','AbaddonHardwareBrush','EpicParticles','PickupSkins',
                        'cf_tex02','CP_Effects1','DEBonusTextures','UCGeneric','AbaddonHardware'){
                    [void]$names.Add($pkg)
                }
            }
            if ($SceneCheck -eq 'Water') {
                $maps=@('CTF-Avaris','CTF-Lostfaith','CTF-AbsoluteZero','CTF-1on1-Joust')
                foreach ($level in $maps) {
                    Copy-Item -LiteralPath "$game\Maps\$level.ut2" -Destination "$scratch\Maps"
                }
                foreach ($pkg in 'CP_Effects1','wm_textures','dom-goose','CubeMaps','FireEngine','AWGlobal','MikeDemoLevel','H_E_L_Ltx'){
                    [void]$names.Add($pkg)
                }
            }
            if ($SceneCheck -in 'Pads','Room') {$maps+='CTF-Paydor-Alpha-2'}
            if ($SceneCheck -in 'Lighting','Noise','Preview','LabSign','Sparks','Pads','Room','Combat','Ammo','Sight','LabMatch','ReleaseMenu','ReleaseLab' -or $LabImpacts) {
                if ($SceneCheck -eq 'Lighting') {
                    $maps+='DM-Asbestos'
                    Copy-Item -LiteralPath "$game\Maps\DM-Asbestos.ut2" -Destination "$scratch\Maps"
                    foreach ($pkg in 'dom-goose','CubeMaps','AbaddonHardwareBrush','EpicParticles','PickupSkins'){
                        [void]$names.Add($pkg)
                    }
                }
                Copy-Item -LiteralPath "$root\Benchmark\Map\DM-VulkanLab.ut2" -Destination "$scratch\Maps"
                Copy-Item -LiteralPath "$root\Benchmark\Map\HammLabMaterials.utx" -Destination "$scratch\Textures"
                Copy-Item -LiteralPath "$root\Benchmark\Map\DM-VulkanLab.ucl" -Destination $sys
                foreach ($line in (Get-Content -LiteralPath "$root\Benchmark\Map\build.txt" -Encoding ASCII)) {
                    if ($line -match '^OBJ LOAD FILE="\.\.\\(?:Textures|StaticMeshes)\\([\w-]+)\.(?:utx|usx)"$' -and
                        $Matches[1] -ne 'HammLabMaterials') {[void]$names.Add($Matches[1])}
                }
            }
            if ($MagmaTravel -or $Shield) {
                $maps+='CTF-Magma'
                Copy-Item -LiteralPath "$game\Maps\CTF-Magma.ut2" -Destination "$scratch\Maps"
            }
            foreach ($map in $maps) {
                $mapBytes=[IO.File]::ReadAllBytes("$game\Maps\$map.ut2")
                foreach ($m in [regex]::Matches([Text.Encoding]::ASCII.GetString($mapBytes),'[a-zA-Z0-9_\-]{2,64}\x00')) {
                    [void]$names.Add($m.Value.TrimEnd([char]0))
                }
            }
            # The foliage meshes import these texture packages indirectly.
            # The native level reader needs the alpha mips beside the map.
            foreach ($package in 'X_BG-FloraGen_tex','FarEast','X_Foliage','TowerTerrain','BenTropical01') {
                [void]$names.Add($package)
            }
            # Paydor references the two waterfall materials through its
            # horizon mesh. WeaponLocker also references an implicit mesh.
            if ($Performance) {
                foreach ($package in 'cp_terrain1','NewWeaponStatic','UT2004Weapons') {
                    [void]$names.Add($package)
                }
            }
            foreach ($folder in 'StaticMeshes','Textures') {
                [void][IO.Directory]::CreateDirectory("$scratch\$folder")
                Get-ChildItem -LiteralPath "$game\$folder" -File | Where-Object {
                    $_.Extension -in '.utx','.usx' -and $names.Contains($_.BaseName)
                } | ForEach-Object {Copy-Item -LiteralPath $_.FullName -Destination "$scratch\$folder"}
            }
            if ($SkyDriver) {
                $uc="$scratch\HammRoute\Classes\Paydor.uc"
                $code=(Get-Content -Raw -Encoding ASCII -LiteralPath $uc).Replace('bSkyTest=False','bSkyTest=True')
                if ($FrameOverlays) {$code=$code.Replace('bFrameOverlays=False','bFrameOverlays=True')}
                if ($FrameSurfaces) {$code=$code.Replace('bFrameSurfaces=False','bFrameSurfaces=True')}
                if ($MagmaTravel) {$code=$code.Replace('bMagmaTravel=False','bMagmaTravel=True')}
                if ($StartupDriver) {
                    $code=Get-Content -Raw -Encoding ASCII -LiteralPath "$PSScriptRoot\Smoke\Startup.uc"
                    if ($Shield) {$code=$code.Replace('bShield=False','bShield=True')}
                    if ($ImpactSeries) {
                        $code=Get-Content -Raw -Encoding ASCII -LiteralPath "$PSScriptRoot\Smoke\Impacts.uc"
                        if ($LabImpacts) {$code=$code.Replace('const LabFloor=False;','const LabFloor=True;')}
                        if ($DistantImpacts) {$code=$code.Replace('const ExtraHeight=0;','const ExtraHeight=360;')}
                    }
                    if ($Materials) {$code=Get-Content -Raw -Encoding ASCII -LiteralPath "$PSScriptRoot\Smoke\Materials.uc"}
                    if ($Performance) {$code=Get-Content -Raw -Encoding ASCII -LiteralPath "$PSScriptRoot\Smoke\Performance.uc"}
                    if ($Turns) {$code=$code.Replace('const TurnTest=false;', 'const TurnTest=true;')}
                    if ($Interiors) {$code=$code.Replace('const InteriorTest=false;', 'const InteriorTest=true;')}
                    if ($Road) {$code=$code.Replace('const RoadTest=false;', 'const RoadTest=true;')}
                    if ($Grass) {$code=$code.Replace('const GrassTest=false;', 'const GrassTest=true;')}
                    if ($SceneCheck) {
                        Add-Type -AssemblyName System.Drawing
                        $scriptPath=if ($SceneCheck -eq 'TV') {"$root\..\CTF-Paydor\Source\Alpha-2\Build\TVTest\Classes\Paydor.uc"} else {"$PSScriptRoot\Smoke\$SceneCheck.uc"}
                        if ($SceneCheck -eq 'Furniture') { $scriptPath="$root\..\CTF-Paydor\Source\Alpha-2\Build\MobiliarTest\Classes\Paydor.uc" }
                        if ($SceneCheck -eq 'Interieur') { $scriptPath="$root\..\CTF-Paydor\Source\Alpha-2\Build\InterieurTest\Classes\Paydor.uc" }
                        if ($SceneCheck -eq 'Wohnwelt') { $scriptPath="$root\..\CTF-Paydor\Source\Alpha-2\Build\WohnweltTest\Classes\Paydor.uc" }
                        if ($SceneCheck -eq 'Keller') { $scriptPath="$root\..\CTF-Paydor\Source\Alpha-2\Build\KellerTest\Classes\Paydor.uc" }
                        if ($SceneCheck -eq 'Werkraum') { $scriptPath="$root\..\CTF-Paydor\Source\Alpha-2\Build\WerkraumTest\Classes\Paydor.uc" }
                        if ($SceneCheck -eq 'Held') { $scriptPath="$PSScriptRoot\Smoke\Glow.uc" }
                        $code=Get-Content -Raw -Encoding ASCII -LiteralPath $scriptPath
                        if ($DisplayFirst) { $code=$code.Replace('const TowerFirst=true;', 'const TowerFirst=false;') }
                        if ($SceneCheck -eq 'Held') { $code=$code.Replace('HeldOnly=False','HeldOnly=True').Replace('GLOW_TEST','HELD_TEST') }
                    }
                }
                Set-Content -LiteralPath $uc -Encoding ASCII -Value $code
            }
        }
        if ($SceneCheck -notlike 'Release*') {Copy-Item -LiteralPath "$game\Maps\CTF-Paydor-Alpha-2.ut2" -Destination "$scratch\Maps"}
    } else {
        $test=Get-Content -Raw -Encoding ASCII -LiteralPath "$PSScriptRoot\Smoke\HammRoute\Classes\Stills.uc"
        if ($Travel) { $test=Get-Content -Raw -Encoding ASCII -LiteralPath "$PSScriptRoot\Smoke\Travel.uc" }
        if ($WeaponsDriver) {
            $test=Get-Content -Raw -Encoding ASCII -LiteralPath "$PSScriptRoot\Smoke\Weapons.uc"
            Copy-Item -LiteralPath "$root\Benchmark\Route\HammRoute\Classes\Eye.uc" -Destination "$scratch\HammRoute\Classes"
        }
        if ($MirrorDriver) {
            $test=Get-Content -Raw -Encoding ASCII -LiteralPath "$PSScriptRoot\Smoke\Mirror.uc"
            Copy-Item -LiteralPath "$root\Benchmark\Route\HammRoute\Classes\Eye.uc" -Destination "$scratch\HammRoute\Classes"
            # The world BLAS reader opens the lab's package dependencies
            # directly. UE2's extra INI search paths do not apply to it.
            [void][IO.Directory]::CreateDirectory("$scratch\StaticMeshes")
            foreach ($line in (Get-Content -LiteralPath "$root\Benchmark\Map\build.txt" -Encoding ASCII)) {
                if ($line -match '^OBJ LOAD FILE="\.\.\\((?:Textures|StaticMeshes)\\[\w-]+\.(?:utx|usx))"$' -and
                    $Matches[1] -ne 'Textures\HammLabMaterials.utx') {
                    Copy-Item -LiteralPath "$game\$($Matches[1])" -Destination "$scratch\$($Matches[1])"
                }
            }
        }
        $test=$test.Replace('D3D11Drv.D3D11RenderDevice',$classes[$StartRenderer])
        Set-Content -LiteralPath "$scratch\HammRoute\Classes\Stills.uc" -Value $test -Encoding ASCII
        Copy-Item -LiteralPath "$root\Benchmark\Map\DM-VulkanLab.ut2" -Destination "$scratch\Maps"
        Copy-Item -LiteralPath "$root\Benchmark\Map\HammLabMaterials.utx" -Destination "$scratch\Textures"
        Copy-Item -LiteralPath "$root\Benchmark\Map\DM-VulkanLab.ucl" -Destination $sys
    }
    if ($AlphaRoot) {
        if ($SceneCheck -in 'Room','Contact','Court','Skin','Optics','Combat','Ammo','Seams','Rates','Sight','Joinery','Edges','Furniture','Interieur','Wohnwelt','Werkraum','Keller' -or $Performance) {
            if (Test-Path -LiteralPath "$AlphaRoot\LanDudes.u") {
                Copy-Item -LiteralPath "$AlphaRoot\LanDudes.u" -Destination $sys -Force
            }
            foreach ($package in 'PD6GeoBlick','PDWohnung','PDZaun') {
                Copy-Item -LiteralPath "$AlphaRoot\$package.usx" -Destination "$scratch\StaticMeshes" -Force
            }
            foreach ($package in 'PDKeller','PDWerkraum','PDAtelier','PDLinden','PDWohnwelt','PDInterieur','PDMobiliar','PDSicht','PD6GeoPassage','PDAussen','PDAbend','PaydorSteg','PDAnstieg','PDWege','PD6GeoAlphaBoden','PD6GeoHorizont') {
                if (Test-Path -LiteralPath "$AlphaRoot\$package.usx") {
                    Copy-Item -LiteralPath "$AlphaRoot\$package.usx" -Destination "$scratch\StaticMeshes" -Force
                }
            }
        }
        if ($SceneCheck -eq 'Pads') {
            Copy-Item -LiteralPath "$AlphaRoot\PD6GeoBlick.usx" -Destination "$scratch\StaticMeshes" -Force
        }
        Copy-Item -LiteralPath "$AlphaRoot\CTF-Paydor-Alpha-2.ut2" -Destination "$scratch\Maps" -Force
        Copy-Item -LiteralPath "$AlphaRoot\PaydorAlphaY.u" -Destination $sys -Force
        if ($SceneCheck -eq 'Wohnwelt') {
            foreach ($ext in 'int','det') {
                Copy-Item -LiteralPath "$AlphaRoot\CTF-Paydor-Alpha-2.$ext" -Destination $sys -Force
            }
        }
    }
    [IO.File]::WriteAllText("$scratch\.hamm-source",$game+'|'+(Get-FileHash -LiteralPath "$sys\UT2004.exe").Hash)
    $ini=Get-Content -LiteralPath "$sys\Default.ini" -Raw -Encoding Default
    # Disable mouse capture for both viewport clients in the private INIs.
    $ini=$ini -replace '(?im)^CaptureMouse=[^\r\n]*','CaptureMouse=False'
    $ini=$ini.Replace("GUIController=GUI2K4.UT2K4GUIController","GUIController=VulkanMenu.MenuController").Replace("FirstRun=0","FirstRun=3374").Replace("StartupFullscreen=True","StartupFullscreen=False").Replace("WindowedViewportX=640","WindowedViewportX=1920").Replace("WindowedViewportY=480","WindowedViewportY=1080").Replace("LocalMap=NvidiaLogo.ut2","LocalMap=NoIntro.ut2")
    $ini=[regex]::Replace($ini,'(?im)^(EditPackages|ServerActors|MasterServerList)=.*\r?\n','')
    $entry=[regex]::new('(?im)^RenderDevice=[^\r\n]*')
    if ($Travel) { $ini=$entry.Replace($ini,'RenderDevice=VulkanDrv.VulkanRenderDevice',1) }
    else { $ini=$entry.Replace($ini,"RenderDevice="+$classes[$StartRenderer],1) }
    $packages='Core','Engine','UnrealGame','XGame','XInterface','GUI2K4','VulkanMenu','HammRoute'
    if ($SceneCheck -in 'LabMatch','ReleaseLab','ReleaseMaps') {$packages='Core','Engine','UnrealGame','XGame','XInterface','GUI2K4','XEffects','XWeapons','VulkanMenu','HammRoute'}
    if ($SceneCheck -in 'TV','Furniture','Werkraum','Keller') {$packages='Core','Engine','UnrealGame','XGame','XInterface','GUI2K4','VulkanMenu','PaydorAlphaY','HammRoute'}
    $ini=$ini.Replace('[Editor.EditorEngine]',"[Editor.EditorEngine]"+[Environment]::NewLine+"EditPackages="+($packages -join ([Environment]::NewLine+"EditPackages=")))
    $original=$game.Replace('\','/')
    $extra='Maps/*.ut2','Textures/*.utx','Sounds/*.uax','Animations/*.ukx','StaticMeshes/*.usx','Music/*.umx','KarmaData/*.ka'|ForEach-Object {'Paths='+$original+'/'+$_}
    $ini=$ini.Replace('Paths=../Saves/*.uvx','Paths=../Saves/*.uvx'+[Environment]::NewLine+($extra -join [Environment]::NewLine))
    foreach ($path in 'KarmaData','Music','Speech') {$ini=$ini.Replace("Path=../$path","Path=$original/$path")}
    Set-Content -LiteralPath "$sys\MenuBench.ini" -Value $ini -Encoding Default
    Copy-Item -LiteralPath "$sys\DefUser.ini" -Destination "$sys\MenuUser.ini"
    Assert-Idle
    $ucc=Start-Process -FilePath "$sys\UCC.exe" -ArgumentList @('make','-ini=MenuBench.ini','-nosound','-unattended','-log=TestCompile.log') -WorkingDirectory $sys -WindowStyle Hidden -PassThru -Wait -RedirectStandardOutput "$scratch\TestCompile.txt"
    if($ucc.ExitCode -or !(Test-Path -LiteralPath "$sys\HammRoute.u")){Get-Content "$scratch\TestCompile.txt" -Tail 16;throw 'Kompilierung des Testmutators fehlgeschlagen.'}

    if ($ImpactSeries) {Test-Impacts; return}
    if ($StartupDriver) {Test-Startup; return}
    if ($SkyDriver) {Test-Sky; return}
    if ($Paydor) {Test-Paydor; return}
    $url='DM-VulkanLab?Game=XGame.xDeathMatch?Mutator=HammRoute.Stills?NumBots=0?MinPlayers=0?bAutoNumBots=False'
    if ($WeaponsDriver) {Test-Weapons; return}
    if ($MirrorDriver) {Test-Mirror; return}
    if ($Travel) {
        Assert-Idle
        & python.exe -B "$root\Tools\isolated.py" --timeout 55 --system "$sys" $url '-ini=MenuBench.ini' '-userini=MenuUser.ini' '-log=Travel.log'
        $rc=$LASTEXITCODE
        $events=Get-Content -LiteralPath "$sys\Travel.log"
        $events | Select-String 'TRAVELTEST|Critical:|Error:' | ForEach-Object {$_.Line} | Select-Object -Last 14
        $renderer=Get-Content -LiteralPath "$sys\VKDriver.log"
        $renderer | Select-String 'Start Vulkan|Stop Vulkan|failed' | ForEach-Object {$_.Line} | Select-Object -Last 12
        if($rc -or !($events -match 'TRAVELTEST DM-Rankin 5 VKM1') -or ($events -match 'Critical:') -or
          !($renderer -match 'Start Vulkan 1280x720') -or !($renderer -match 'Start Vulkan 1600x900') -or
          ($renderer -match 'failed')) {throw 'Karten- oder Auflösungswechsel fehlgeschlagen.'}
        return
    }
    $devices=@($StartRenderer)
    if ($NativeDriver) {
        $devices+='Vulkan'
        if ($VerifyRestart) {$devices+=$StartRenderer}
    } elseif ($VerifyRestart) {$devices+='D3D9'}
    foreach ($device in $devices) {
        $other=if ($device -ne $StartRenderer) {$StartRenderer} elseif ($NativeDriver) {'Vulkan'} else {'D3D9'}
        $current=$classes[$device]
        $target=$classes[$other]
        if ((Read-Device) -cne $current) {throw "Falscher Start-Renderer vor $device."}
        Assert-Idle
        $log="Menu-$device.log"
        if (Test-Path -LiteralPath "$sys\$log") {$log="Menu-Return$device.log"}
        & python.exe -B "$root\Tools\isolated.py" --timeout 28 --system "$sys" $url '-ini=MenuBench.ini' '-userini=MenuUser.ini' "-log=$log"
        $status=$LASTEXITCODE
        if (!(Test-Path -LiteralPath "$sys\$log")) {throw 'Isolierter Start nicht verfügbar.'}
        $lines=Get-Content -LiteralPath "$sys\$log"
        $lines|Select-String 'MENU_TEST|Warning:|Error:|Critical:'|ForEach-Object {$_.Line}
        if ($status -or ($lines -match 'MENU_TEST FAILED|Critical:')) {throw "Isolierter Test mit $device fehlgeschlagen."}
        $title=$titles[$device]
        $events=@("selected $current $title",'option Direct 3D 9','option Direct 3D 11','option OpenGL','option Anti (OpenGL 3.x)',"prompt $target","restored $current $current","END $target")
        if ($NativeDriver) {$events+=('option '+$titles.Vulkan)}
        foreach ($event in $events) {
            if (!($lines -cmatch ([regex]::Escape("MENU_TEST $event")+'$'))) {throw "Menütest unvollständig. Erwartet wurde $event."}
        }
        if ($device -eq 'Vulkan') {
            $reply=@($lines -cmatch 'MENU_TEST reply ')
            if ($reply.Count -ne 1 -or $reply[0] -cnotmatch 'MENU_TEST reply VKM2 (\d+) (\d+) ([0-5]) ([024]) ([01]) ([01]) ([01])$') {
                throw 'STATUS-Antwort des aktiven Vulkan-Treibers fehlt oder ist ungültig.'
            }
            $vendor=[int]$Matches[1]; $features=[int]$Matches[2]
            $apply=($features -band 384) -eq 384 -and $Matches[5] -eq '0' -and $Matches[6] -eq '0'
            $sr=if ($features -band 1) {1} else {$Matches[3]}
            $expected="VKM2 $vendor $features $sr $($Matches[4]) 1 1 0"
            if (!($lines -cmatch "MENU_TEST driver True $vendor $features ")) {throw 'STATUS-Werte im Menü weichen ab.'}
            $controls=@($lines -cmatch 'MENU_TEST controls ')
            if ($controls.Count -ne 1 -or $controls[0] -cnotmatch 'MENU_TEST controls (\d+) (\d+) (\d+) (\d+) (\d+) 4$') {throw 'Bedienelemente im Ausgangszustand fehlerhaft.'}
            $bits=31,96,128,256,512
            for ($i=0; $i -lt $bits.Count; ++$i) {
                if ((($features -band $bits[$i]) -ne 0) -ne ($Matches[($i+1)] -ne '4')) {throw "Freigabe der Option $i weicht von STATUS ab."}
            }
            if ($apply -and !($lines -cmatch "MENU_TEST applied $expected (?:Einstellungen aktiv|Settings applied)\.")) {
                throw 'RTGI und RTAO wurden nach dem Klick auf Anwenden nicht bestätigt.'
            }
            if ($apply) {
                $saved=(Get-Content -LiteralPath "$sys\VulkanDrv.ini" -Raw -Encoding ASCII).TrimEnd()
                # Check that the v3 menu retains the selected depth even
                # when the user turns reflections off before applying.
                $depth=if ($features -band 512) {4} else {2}
                if (!($lines -cmatch "MENU_TEST saved bounces $depth$")) {throw 'Reflection depth lost.'}
                $wanted='VULKANMENU APPLY 3 '+($expected -split ' ',4)[3]+" $depth"
                if ($saved -cne $wanted) {throw 'VulkanDrv.ini weicht von den bestätigten Menüwerten ab.'}
                Write-Output "VulkanDrv.ini $saved"
                if ($WithDLSS -and $sr -eq 1) {
                    $menuShots=@(Get-ChildItem -LiteralPath "$scratch\ScreenShots" -File -Filter 'Shot*.png' | Sort-Object Name)
                    if ($menuShots.Count -lt 7) {throw 'Missing DLSS menu capture.'}
                    $dest=Join-Path "$root\Results" ('Menu-'+(Get-FileHash "$sys\VulkanDrv.dll").Hash.Substring(0,12))
                    [void][IO.Directory]::CreateDirectory($dest)
                    # The final screenshot is the renderer switch prompt.
                    Copy-Item -LiteralPath $menuShots[-3].FullName -Destination "$dest\Settings.png"
                    Copy-Item -LiteralPath $menuShots[-2].FullName -Destination "$dest\Dropdown.png"
                    $backend=Get-Content -LiteralPath "$sys\VulkanBackend.log"
                    if (!($backend -match '^NVIDIA DLSS evaluations [1-9]\d*$')) {throw 'Keine DLSS-Auswertung nach Auswahl von Quality.'}
                }
            }
        } elseif (!($lines -match 'MENU_TEST locked .+')) {throw 'Hinweis zum fehlenden oder inaktiven Treiber fehlt.'}
        if ((Read-Device) -cne $target) {throw "RenderDevice wurde nicht als $target gespeichert."}
        Write-Output "OK. Wechsel von $current auf $target gespeichert."
    }
} finally {
    if (!$KeepScratch) {
        try { Clear-PrivateCopy } catch { Write-Warning "Testkopie verblieben in $scratch. $_" }
    }
}
