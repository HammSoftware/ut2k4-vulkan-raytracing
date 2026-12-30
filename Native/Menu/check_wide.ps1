# SPDX-License-Identifier: MPL-2.0
# Smoke/Wide.uc keeps the view height and camera fixed across SETRES.
param([Parameter(Mandatory)][string]$Folder)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$directory=(Get-Item -LiteralPath $Folder).FullName

function Test-HudRegion([string]$name,[int]$left,[int]$top,[int]$right,[int]$bottom) {
    # Compare signed edges rather than raw colours. The backdrop and the
    # transparent tint can change. Every glyph must keep its pixel width.
    $edges=$matched=0
    for ($y=$top;$y -lt $bottom;++$y) {
        for ($x=$left;$x -lt $right;$x+=2) {
            $a=$reference.GetPixel($x,$y)
            $b=$reference.GetPixel($x+2,$y)
            $gradient=[int]$a.R+$a.G+$a.B-$b.R-$b.G-$b.B
            if ([Math]::Abs($gradient) -lt 180) {continue}
            $a=$wide.GetPixel($x+$shift,$y)
            $b=$wide.GetPixel($x+$shift+2,$y)
            $actual=[int]$a.R+$a.G+$a.B-$b.R-$b.G-$b.B
            if ($actual*$gradient -gt .4*$gradient*$gradient) {++$matched}
            ++$edges
        }
    }
    Write-Output "$($wide.Width)x1080 $name edges $matched/$edges"
    if ($edges -lt 10 -or $matched -lt .65*$edges) {throw "Misaligned or missing $name at width $($wide.Width)"}
}

$reference=[Drawing.Bitmap]::new("$directory\1.png")
try {
    foreach ($index in 2,3) {
        $wide=[Drawing.Bitmap]::new("$directory\$index.png")
        try {
            $shift=($wide.Width-$reference.Width)/2
            Test-HudRegion Clock 4 4 64 62
            Test-HudRegion Minutes 68 20 124 44
            Test-HudRegion Adrenaline 1856 10 1918 68
            Test-HudRegion AdrenalineValue 1810 20 1854 56
            Test-HudRegion Health 6 1020 64 1076
            Test-HudRegion HealthValue 68 1024 192 1066
            Test-HudRegion Shield 6 950 72 1012
            Test-HudRegion ShieldValue 106 968 191 1008
            Test-HudRegion Ammo 1856 1018 1916 1074
            Test-HudRegion AmmoValue 1730 1024 1856 1066
            Test-HudRegion Grenades 1810 928 1918 966
            Test-HudRegion Score 802 22 1118 56
            Test-HudRegion Weapons 464 1022 1440 1068
        } finally {$wide.Dispose()}
    }
} finally {$reference.Dispose()}
