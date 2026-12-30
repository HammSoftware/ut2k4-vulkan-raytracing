# SPDX-License-Identifier: MPL-2.0
# Offline check of three corresponding Paydor captures. No game launch.
param(
    [Parameter(Mandatory)][string]$Reference,
    [Parameter(Mandatory)][string]$Candidate,
    [ValidateRange(0,65535)][int]$ExpectedGrassInstances=0
)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$views=@(Import-Csv -LiteralPath (Join-Path $Reference 'Timing.csv') | Select-Object -ExpandProperty View -Unique)
$current=@(Import-Csv -LiteralPath (Join-Path $Candidate 'Timing.csv') | Select-Object -ExpandProperty View -Unique)
if ($views.Count -ne 3 -or ($views -join ',') -ne ($current -join ',')) {throw 'Expected three corresponding views'}
if ($ExpectedGrassInstances) {
    if ($current -notcontains 'Grass') {throw 'Use the -Performance -Grass route to check instancing.'}
    # Check the fixed park view. At 24-frame logging intervals the two
    # timed passes are separated by 384 frames. Skip transitions.
    $dense=0
    foreach ($line in Get-Content -LiteralPath (Join-Path $Candidate 'VulkanBackend.log')) {
        if ($line -match '^Cover frame (\d+): (\d+) instances in (\d+) indexed draws' -and
            [int]$Matches[1] -in 384,408,432,768,792,816) {
            if ([int]$Matches[2] -ne $ExpectedGrassInstances -or [int]$Matches[3] -ne 1) {
                throw "Expected $ExpectedGrassInstances patches in one indexed draw. Found $line"
            }
            ++$dense
        }
    }
    if ($dense -ne 6) {throw 'Missing repeated dense grass submissions. Check profiling and the test map.'}
}
$failures=@()
foreach($view in $views){
    if ($view -notmatch '^[a-zA-Z]+$') {throw 'Invalid view name'}
    $a=$b=$null
    try {
        $a=[Drawing.Bitmap]::new((Resolve-Path -LiteralPath (Join-Path $Reference "$view.png")).Path)
        $b=[Drawing.Bitmap]::new((Resolve-Path -LiteralPath (Join-Path $Candidate "$view.png")).Path)
        if ($a.Width -ne $b.Width -or $a.Height -ne $b.Height) {throw "Resolution mismatch $view"}
        # Allow particle motion and animated sky details. A swapped texture
        # changes large regions even when all draw counts are correct.
        $count=$changed=0
        $sum=0.0
        for($y=1;$y -lt $a.Height;$y+=8){
            for($x=1;$x -lt $a.Width;$x+=8){
                $u=$a.GetPixel($x,$y)
                $v=$b.GetPixel($x,$y)
                $d=([Math]::Abs([int]$u.R-$v.R)+[Math]::Abs([int]$u.G-$v.G)+[Math]::Abs([int]$u.B-$v.B))/3
                if ($d -gt 30) {++$changed}
                $sum+=$d
                ++$count
            }
        }
        if (!$count -or $sum -gt 6*$count -or $changed -gt .05*$count) {$failures+=$view}
        [pscustomobject]@{View=$view; Samples=$count; MeanRGBError=[Math]::Round($sum/$count,2); Over30=$changed}
    } finally {
        if ($a) {$a.Dispose()}
        if ($b) {$b.Dispose()}
    }
}
if ($failures.Count) {throw "Inspect changed materials in $($failures -join ', ')"}
