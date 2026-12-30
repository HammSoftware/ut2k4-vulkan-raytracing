param([Parameter(Mandatory=$true)][string]$Path)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
# Camera 11, 13 and 14 look at the same spot in a wall mirror. Only
# the weapon is hidden for 13. Gold particles continue on all three.
$frames=@{}
try {
    foreach ($n in 11,12,13,14,16,18) {
        $frames[$n]=[Drawing.Bitmap]::FromFile((Join-Path $Path "$n.png"))
    }
    function Count-Region($n,$x,$y,$w,$h,$match) {
        $hit=0
        for ($v=$y; $v -lt $y+$h; $v+=3) {
            for ($u=$x; $u -lt $x+$w; $u+=3) {
                $c=$frames[$n].GetPixel($u,$v)
                if (& $match $c.R $c.G $c.B) {++$hit}
            }
        }
        $hit
    }
    $dark={param($r,$g,$b) $r -lt 31 -and $g -lt 31 -and $b -lt 31}
    $gold={param($r,$g,$b) $r -gt 74 -and $r -gt (1.45*$b) -and $g -gt $b}
    $blue={param($r,$g,$b) $b -gt 90 -and $b -gt (1.5*$r) -and $b -gt (1.2*$g)}
    $weapons=@{}
    foreach ($n in 11,13,14) {
        $gun=Count-Region $n 743 500 220 118 $dark
        $stand=Count-Region $n 712 688 274 42 $dark
        $ammo=Count-Region $n 1065 706 80 46 $dark
        $ring=Count-Region $n 690 678 320 66 $blue
        $weapons[$n]=$gun
        if ($stand -lt 100 -or $ammo -lt 60 -or $ring -lt 40) {throw "Missing reflected stand, ammo or light at shot $n"}
        "Shot $n weapon $gun stand $stand ammo $ammo spotlight $ring"
    }
    if ($weapons[11] -lt 95 -or $weapons[13] -gt 40 -or $weapons[14] -lt ($weapons[11]+85)) {
        throw 'Missing Link Gun, stale geometry or frozen rotation in the mirror'
    }
    $shield=Count-Region 12 638 516 110 190 $gold
    $health=Count-Region 16 1170 490 230 215 {param($r,$g,$b) $b -gt 142 -and $b -gt (1.65*$r) -and $b -gt (1.31*$g)}
    $damage=Count-Region 16 500 475 238 220 {param($r,$g,$b) $r -gt 60 -and $b -gt 80 -and $r -gt (1.4*$g)}
    $super=Count-Region 18 880 450 175 200 $gold
    if ($shield -lt 35 -or $health -lt 170 -or $damage -lt 100 -or $super -lt 65) {
        throw 'Missing or incorrectly shaded powerup in the mirror'
    }
    "Shield $shield health $health double damage $damage super shield $super"
} finally {
    foreach ($image in $frames.Values) {$image.Dispose()}
}
