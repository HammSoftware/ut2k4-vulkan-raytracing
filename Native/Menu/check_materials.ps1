# SPDX-License-Identifier: MPL-2.0
# Paired views from Smoke/Materials.uc, 1920x1200 with a fixed camera.
param([Parameter(Mandatory)][string]$Folder)

$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$directory=(Get-Item -LiteralPath $Folder).FullName
function Measure-GlassColor([Drawing.Bitmap]$image,[int]$left,[int]$top,[int]$right,[int]$bottom) {
    $count=$sum=$squared=$tint=0.0
    for ($y=$top;$y -lt $bottom;$y+=3) {
        for ($x=$left;$x -lt $right;$x+=3) {
            $p=$image.GetPixel($x,$y)
            $l=($p.R+$p.G+$p.B)/3.0
            $sum+=$l
            $squared+=$l*$l
            $tint+=[int]$p.B-$p.R
            ++$count
        }
    }
    $mean=$sum/$count
    [pscustomobject]@{
        Brightness=$mean
        Contrast=[Math]::Sqrt([Math]::Max(0.0,$squared/$count-$mean*$mean))
        Tint=$tint/$count
    }
}
foreach ($name in 'Mirror','Shower','Table','Window','Bedroom','Shield','Vials','Health') {
    $health=$name -in 'Vials','Health'
    $suffix=if ($health) {'Hidden'} else {'Off'}
    $a=$b=$null
    try {
        $a=[Drawing.Bitmap]::new("$directory\$name.png")
        $b=[Drawing.Bitmap]::new("$directory\$name$suffix.png")
        foreach ($image in $a,$b) {
            if ($image.Width -ne 1920 -or $image.Height -ne 1200) {throw "Unexpected dimensions for $name"}
        }
        $sum=$changed=$total=0
        if ($health) {
            # Only the floor or plinth below the pickup. Compare the blue
            # component relative to red to reject exposure differences.
            for ($y=740;$y -lt 820;$y+=3) {
                for ($x=840;$x -lt 1080;$x+=3) {
                    $p=$a.GetPixel($x,$y)
                    $q=$b.GetPixel($x,$y)
                    $sum+=[int]$p.B-$p.R-$q.B+$q.R
                    ++$total
                }
            }
            Write-Output ("$name ambient blue delta {0:F2}" -f ($sum/$total))
            if ($sum/$total -lt 12) {throw "Missing ambient light from $name"}
        } else {
            $inside=$outside=0
            for ($y=320;$y -lt 880;$y+=8) {
                for ($x=580;$x -lt 1340;$x+=8) {
                    $p=$a.GetPixel($x,$y)
                    $q=$b.GetPixel($x,$y)
                    $diff=[Math]::Abs($p.R-$q.R)+[Math]::Abs($p.G-$q.G)+[Math]::Abs($p.B-$q.B)
                    if ($diff -gt 30) {
                        ++$changed
                        if ($x -ge 880 -and $x -lt 1040) {++$inside}
                        if ($x -lt 760 -or $x -gt 1160) {++$outside}
                    }
                    ++$total
                }
            }
            Write-Output "$name reflection differences $changed/$total"
            if ($changed -lt 350) {throw "Missing response to reflections on $name"}
            if ($name -eq 'Bedroom') {
                # The narrow metal insert should change, leaving adjacent
                # surfaces and the surrounding furniture alone.
                Write-Output "Bedroom reflection differences inside $inside and outside $outside"
                if ($inside -lt 700 -or $outside -gt 100) {throw 'Bedroom reflection outside the insert or missing'}
            } elseif ($name -eq 'Window') {
                # Check the cast and contrast of the transmitted street scene.
                $on=Measure-GlassColor $a 805 460 1160 790
                $off=Measure-GlassColor $b 805 460 1160 790
                Write-Output ('Window B-R {0:F1} vs {1:F1}, contrast {2:F1} vs {3:F1}' -f $on.Tint,$off.Tint,$on.Contrast,$off.Contrast)
                if ($on.Contrast -lt .75*$off.Contrast -or [Math]::Abs($on.Tint) -gt .65*$off.Tint) {
                    throw 'Washed-out view or excessive tint through the glass'
                }
            } elseif ($name -eq 'Table') {
                # The bright wall reflects over the sofa and the adjacent
                # patch covers carpet. Subtract their original contrast.
                $contrast=foreach ($image in $a,$b) {
                    $patch=Measure-GlassColor $image 1285 530 1335 565
                    $nearby=Measure-GlassColor $image 1090 530 1140 565
                    $patch.Brightness-$nearby.Brightness
                }
                $delta=$contrast[0]-$contrast[1]
                Write-Output ('Table brightness difference {0:F1} vs {1:F1}, added contrast {2:F1}' -f $contrast[0],$contrast[1],$delta)
                if ($delta -gt 24) {throw 'Table reflection too bright'}
            }
        }
    } finally {
        if ($a) {$a.Dispose()}
        if ($b) {$b.Dispose()}
    }
}
