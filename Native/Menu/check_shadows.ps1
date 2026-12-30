# SPDX-License-Identifier: MPL-2.0
# Inspect the four fixed CTF-Magma views from Smoke/Materials.uc.
param([Parameter(Mandatory)][string]$Folder)

$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$directory=(Get-Item -LiteralPath $Folder).FullName

function Get-RedMean([Drawing.Bitmap]$image,[int]$x,[int]$y) {
    $sum=0
    for ($i=$x-4;$i -le $x+4;++$i) {
        for ($j=$y-4;$j -le $y+4;++$j) { $sum+=$image.GetPixel($i,$j).R }
    }
    return $sum/81
}

$images=@{}
try {
    foreach ($name in 'Banner','BannerSide','Horizon','HorizonSide') {
        $image=[Drawing.Bitmap]::new((Join-Path $directory "$name.png"))
        $images[$name]=$image
        if ($image.Width -ne 1920 -or $image.Height -ne 1200) {
            throw "Expected a 1920x1200 capture for $name."
        }
    }

    # Compare both sides of the old hard cutoff. Stay clear of the
    # narrow shadow of the banner's horizontal metal crossbar.
    $front=Get-RedMean $images.Banner 840 804
    $back=Get-RedMean $images.Banner 840 736
    $sideFront=Get-RedMean $images.BannerSide 850 872
    $sideBack=Get-RedMean $images.BannerSide 850 792
    Write-Output ('Magma bridge red means {0:F1}/{1:F1} and {2:F1}/{3:F1}' -f $front,$back,$sideFront,$sideBack)

    # The camera travels 12 UU. On the distant mountain this moves the
    # surface less than one pixel. Exclude the sky and animated lava.
    $changed=0
    for ($x=1620;$x -lt 1690;++$x) {
        for ($y=405;$y -lt 449;++$y) {
            $a=[int]$images.Horizon.GetPixel($x,$y).R
            $b=[int]$images.HorizonSide.GetPixel($x,$y).R
            if ([Math]::Abs($a-$b) -ge 20) { ++$changed }
        }
    }
    $ridge=Get-RedMean $images.Horizon 1655 436
    $sideRidge=Get-RedMean $images.HorizonSide 1655 436
    Write-Output ('Magma ridge red means {0:F1}/{1:F1}, {2}/3080 pixels changed by at least 20' -f $ridge,$sideRidge,$changed)
    if ($back -lt 50 -or $sideBack -lt 50 -or $front -lt .65*$back -or $sideFront -lt .65*$sideBack) {
        throw "Magma bridge illumination is cut off near the banner. See $directory"
    }
    if ($changed -gt 120 -or [Math]::Min($ridge,$sideRidge) -lt 80) {
        throw "Magma ridge has a dark patch or unstable shadows. See $directory"
    }
} finally {
    foreach ($image in $images.Values) { $image.Dispose() }
}
