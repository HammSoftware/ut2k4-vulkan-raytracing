[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$compiler = Join-Path $env:SystemRoot 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
$out = Join-Path $PSScriptRoot 'out'
$null = New-Item -ItemType Directory -Force -Path $out
$exe=Join-Path $out 'Vulkan for UT2K4.exe'
$icon=Join-Path $out 'Vulkan for UT2K4.ico'
Add-Type -AssemblyName System.Drawing
$stream=[IO.MemoryStream]::new()
$ico=[IO.BinaryWriter]::new($stream)
try {
    $sizes=16,32,48,64,128,256
    $ico.Write([uint16]0)
    $ico.Write([uint16]1)
    $ico.Write([uint16]$sizes.Count)
    $offset=6+16*$sizes.Count
    $images=foreach($size in $sizes) {
        $bitmap=[Drawing.Bitmap]::new($size,$size)
        $g=[Drawing.Graphics]::FromImage($bitmap)
        $png=[IO.MemoryStream]::new()
        $fill=[Drawing.SolidBrush]::new([Drawing.Color]::FromArgb(78,232,193))
        $bg=[Drawing.SolidBrush]::new([Drawing.Color]::FromArgb(14,19,28))
        try {
            $g.ScaleTransform(($size/64.0),($size/64.0))
            $g.SmoothingMode=[Drawing.Drawing2D.SmoothingMode]::AntiAlias
            $g.FillEllipse($bg,0,0,64,64)
            $g.FillPolygon($fill,[Drawing.Point[]]@('8,14','18,14','32,42','46,14','56,14','37,52','27,52'))
            $fill.Color=[Drawing.Color]::FromArgb(78,150,178)
            $g.FillPolygon($fill,[Drawing.Point[]]@('25,14','39,14','32,28'))
            $bitmap.Save($png,[Drawing.Imaging.ImageFormat]::Png)
            $ico.Write([byte]($size%256))
            $ico.Write([byte]($size%256))
            $ico.Write([uint16]0)
            $ico.Write([uint16]1)
            $ico.Write([uint16]32)
            $ico.Write([uint32]$png.Length)
            $ico.Write([uint32]$offset)
            $offset+=$png.Length
            ,$png.ToArray()
        } finally {
            $png.Dispose();$g.Dispose();$bitmap.Dispose();$bg.Dispose();$fill.Dispose()
        }
    }
    foreach($image in $images){$ico.Write([byte[]]$image)}
    $ico.Flush()
    [IO.File]::WriteAllBytes($icon,$stream.ToArray())
} finally { $ico.Dispose();$stream.Dispose() }

$v=[IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\VERSION')).TrimEnd([char[]]"`r`n")
if($v -cnotmatch '\A(?:0|[1-9][0-9]{0,4})(?:\.(?:0|[1-9][0-9]{0,4})){2}\z' -or ($v.Split('.')|Where-Object {[int]$_ -gt 65534})){throw 'Invalid VERSION.'}
$manifest=Join-Path $out 'Vulkan.manifest'
$xml=[IO.File]::ReadAllText((Join-Path $PSScriptRoot 'Hamm.manifest'))
[IO.File]::WriteAllText($manifest,($xml -replace 'version="1\.0\.0\.0"',('version="'+$v+'.0"')),[Text.UTF8Encoding]::new($false))
$attrs=Join-Path $out 'Version.cs'
[IO.File]::WriteAllText($attrs,@"
[assembly: System.Reflection.AssemblyCompany("Hamm Software")]
[assembly: System.Reflection.AssemblyDescription("https://www.hamm-software.com")]
[assembly: System.Reflection.AssemblyCopyright("Copyright (c) Hamm Software")]
[assembly: System.Reflection.AssemblyVersion("$v.0")]
[assembly: System.Reflection.AssemblyFileVersion("$v.0")]
[assembly: System.Reflection.AssemblyInformationalVersion("$v")]
"@,[Text.Encoding]::ASCII)
# Opt in to the native Arm64 CLR on Windows 11 24H2+ via Hamm.manifest.
# The renderer must still match the x64 UT2004 process.
& $compiler /nologo /target:winexe /platform:anycpu /optimize+ /codepage:65001 /warn:4 `
    "/resource:$PSScriptRoot\..\README.md,README.md" "/win32icon:$icon" "/win32manifest:$manifest" "/out:$exe" `
    /reference:System.Drawing.dll /reference:System.Windows.Forms.dll /reference:System.Security.dll `
    /reference:System.IO.Compression.dll /reference:System.Net.Http.dll /reference:System.Web.Extensions.dll `
    "$PSScriptRoot\LocalInstall.cs" "$PSScriptRoot\GameBuild.cs" "$PSScriptRoot\Lease.cs" "$PSScriptRoot\InstallIni.cs" "$PSScriptRoot\InstallAuth.cs" `
    "$attrs" "$PSScriptRoot\Updates.cs" "$PSScriptRoot\Settings.cs" "$PSScriptRoot\Controls.cs" "$PSScriptRoot\Dialogs.cs" "$PSScriptRoot\ReadmeView.cs" "$PSScriptRoot\Activity.cs" "$PSScriptRoot\Launcher.cs"
if ($LASTEXITCODE) {throw 'Installer compilation failed.'}
& python.exe -B "$PSScriptRoot\test_startup.py" --selftest $exe
if ($LASTEXITCODE) {throw 'Installer self-test on the inactive desktop failed.'}
Write-Output "Installer built and tested. $exe"
