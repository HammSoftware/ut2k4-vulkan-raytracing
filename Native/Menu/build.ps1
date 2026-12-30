# SPDX-License-Identifier: MPL-2.0
# Windows PowerShell 5.1. Build on a detached copy, never in the game folder.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$GameRoot)
$ErrorActionPreference='Stop'
$release=[IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\..\VERSION')).TrimEnd([char[]]"`r`n")
if ($release -cnotmatch '\A(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\z') {throw 'Expected VERSION x.y.z.'}
$caption="Vulkan $release"
function Assert-CompilerIdle {
    if (Get-Process -Name UT2004*,UnrealEd*,UCC -ErrorAction SilentlyContinue) {throw 'Wait for UT2004, UnrealEd and UCC to exit.'}
}
Assert-CompilerIdle
$game=(Resolve-Path -LiteralPath $GameRoot).ProviderPath.TrimEnd('\')
if ($game -match '[\r\n]') {throw 'Invalid game path.'}
$system=Join-Path $game 'System'
$base=[IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd('\')
$name='UT2004-Menu-'+[guid]::NewGuid().ToString('N')
$scratch=Join-Path $base $name
$work=Join-Path $scratch 'System'
$dest=Join-Path $PSScriptRoot 'System'
foreach ($path in $scratch,$dest) {
    if (($path+'\').StartsWith($game+'\',[StringComparison]::OrdinalIgnoreCase)) {throw 'The build must be outside the game folder.'}
}
$null=New-Item -ItemType Directory -Path $scratch
try {
    $null=New-Item -ItemType Directory -Path $work
    foreach ($package in 'VulkanMenu','MenuTest') {
        $to=Join-Path $scratch "$package\Classes"
        $null=New-Item -ItemType Directory -Path $to
        Get-ChildItem -LiteralPath "$PSScriptRoot\$package\Classes" -File -Filter '*.uc' | ForEach-Object {
            Copy-Item -LiteralPath $_.FullName -Destination $to
        }
    }
    # Keep version substitutions local to the detached build.
    $panel=Join-Path $scratch 'VulkanMenu\Classes\DisplayPanel.uc'
    $source=[IO.File]::ReadAllText($panel).Replace('@VERSION@',$release)
    if (!$source.Contains('"'+$caption+'",,"VulkanDrv.VulkanRenderDevice"')) {throw 'Missing driver caption in DisplayPanel.'}
    [IO.File]::WriteAllText($panel,$source,[Text.Encoding]::ASCII)
    $allow=@('UCC.exe','Default.ini','DefUser.ini','Core.dll','Engine.dll','Editor.dll','Fire.dll',
        'IpDrv.dll','Onslaught.dll','UWeb.dll','XGame.dll','XInterface.dll','Window.dll','WinDrv.dll')
    Get-ChildItem -LiteralPath $system -File | Where-Object {
        $_.Name -in $allow -or ($_.Extension -in '.int','.u' -and $_.BaseName -notin 'VulkanMenu','MenuTest','VulkanDrv')
    } | ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $work }
    $ini=Get-Content -LiteralPath "$work\Default.ini" -Raw -Encoding Default
    foreach ($folder in 'Textures','Animations','Sounds','StaticMeshes') {
        $ini=$ini.Replace("Paths=../$folder/","Paths=$($game.Replace('\','/'))/$folder/")
    }
    if (!$ini.Contains('[Editor.EditorEngine]')) { throw 'Unexpected Default.ini' }
    $ini=[regex]::Replace($ini,'(?im)^EditPackages=.*\r?\n','')
    $packages='Core','Engine','UnrealGame','XGame','XInterface','GUI2K4','VulkanMenu','MenuTest'
    $lines=$packages | ForEach-Object { "EditPackages=$_" }
    $ini=$ini.Replace('[Editor.EditorEngine]',('[Editor.EditorEngine]'+[Environment]::NewLine+($lines -join [Environment]::NewLine)))
    Set-Content -LiteralPath "$work\MenuBuild.ini" -Value $ini -Encoding Default
    foreach ($command in 'make','MenuTest.MenuCheckCommandlet') {
        $report=Join-Path $scratch "$command.txt"
        Assert-CompilerIdle
        $ucc=Start-Process -FilePath "$work\UCC.exe" -WorkingDirectory $work -PassThru -WindowStyle Hidden -Wait -RedirectStandardOutput $report -ArgumentList @(
            $command,'-ini=MenuBuild.ini','-nosound','-unattended',"-log=$command.log"
        )
        $lines=Get-Content -LiteralPath $report
        if ($ucc.ExitCode -ne 0 -or !($lines -match 'Success - 0 error\(s\), 0 warning\(s\)') -or
            ($command -ne 'make' -and !($lines -match 'VulkanMenu checks [1-9][0-9]* failures 0'))) {
            $lines | Select-Object -Last 35
            throw "UCC failed running $command."
        }
        $lines | Select-String 'Success -|VulkanMenu checks' | ForEach-Object {$_.Line}
    }
    $compiled=[Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes("$work\VulkanMenu.u"))
    if (!$compiled.Contains($caption+[char]0) -or $compiled.Contains('@VERSION@')) {throw 'Compiled renderer caption mismatch.'}
    Write-Output "Verified $caption"
    if (!(Test-Path -LiteralPath $dest)) { $null=New-Item -ItemType Directory -Path $dest }
    if ((Get-Item -LiteralPath $dest -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) {throw 'Invalid output directory.'}
    $out=Join-Path $dest 'VulkanMenu.u'
    if (Test-Path -LiteralPath $out) {
        $item=Get-Item -LiteralPath $out -Force
        if ($item.LinkType -or $item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw 'Invalid output file.'
        }
    }
    Copy-Item -LiteralPath "$work\VulkanMenu.u" -Destination $out -Force
    if ((Get-FileHash -LiteralPath $out).Hash -ne (Get-FileHash -LiteralPath "$work\VulkanMenu.u").Hash) {
        throw 'Package checksum mismatch'
    }
    Write-Output "Built $out"
} finally {
    $real=(Resolve-Path -LiteralPath $scratch).ProviderPath
    if ($real -ne [IO.Path]::Combine($base,$name) -or ((Get-Item -LiteralPath $real).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'Unexpected scratch path.'
    }
    Remove-Item -LiteralPath $real -Recurse -Force
}
