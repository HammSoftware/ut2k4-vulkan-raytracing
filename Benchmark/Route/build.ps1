# Rebuild the mutator from this directory, independent of the installed map.
# Example: .\build.ps1 -GameRoot 'D:\Games\UT2004'
[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$GameRoot)
$ErrorActionPreference = 'Stop'
$game = (Resolve-Path -LiteralPath $GameRoot).Path.TrimEnd('\')
$system = Join-Path $game 'System'
foreach ($name in @('UCC.exe', 'Engine.u', 'Core.u', 'Default.ini')) {
    if (!(Test-Path -LiteralPath (Join-Path $system $name) -PathType Leaf)) {
        throw "Missing $name in UT2004 System"
    }
}
$base = Join-Path ([System.IO.Path]::GetTempPath()) 'HammRouteScratch'
$null = New-Item -ItemType Directory -Force -Path $base
$base = (Resolve-Path -LiteralPath $base).Path
if ((Get-Item -LiteralPath $base).Attributes -band [IO.FileAttributes]::ReparsePoint) {
    throw 'The scratch folder must not be a link.'
}
$id = [guid]::NewGuid().ToString('N')
$temp = Join-Path $base $id
$work = Join-Path $temp 'System'
$null = New-Item -ItemType Directory -Path $work
$null = New-Item -ItemType Directory -Path (Join-Path $temp 'HammRoute\Classes')
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'HammRoute\Classes\Eye.uc'),(Join-Path $PSScriptRoot 'HammRoute\Classes\Run.uc'),(Join-Path $PSScriptRoot 'HammRoute\Classes\Stills.uc') -Destination (Join-Path $temp 'HammRoute\Classes')
$files = Get-ChildItem -LiteralPath $system -File -Force
$files | Where-Object {
    $_.Name -in @('ucc.exe','Default.ini','DefUser.ini') -or
    ($_.Extension -in @('.dll','.int','.u') -and $_.BaseName -notin @('HammRoute','dxgi','d3d9','d3d11'))
} | ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $work }
$ini = Get-Content -LiteralPath (Join-Path $work 'Default.ini') -Encoding Default -Raw
$ini = [regex]::Replace($ini,'(?im)^EditPackages=.*\r?\n','')
if ($ini -notmatch '\[Editor.EditorEngine\]') {throw 'Expected [Editor.EditorEngine] in Default.ini'}
$ini = $ini.Replace('[Editor.EditorEngine]',"[Editor.EditorEngine]`r`nEditPackages=Core`r`nEditPackages=Engine`r`nEditPackages=UnrealGame`r`nEditPackages=XGame`r`nEditPackages=HammRoute")
foreach ($folder in 'Textures','Animations','Sounds','StaticMeshes') {
    $ini = $ini.Replace("Paths=../$folder/","Paths=$($game.Replace('\','/'))/$folder/")
}
Set-Content -LiteralPath (Join-Path $work 'RouteBuild.ini') -Value $ini -Encoding Default
$stdout = Join-Path $temp 'output.txt'
$ucc = Start-Process -FilePath (Join-Path $work 'UCC.exe') -ArgumentList @('make','-ini=RouteBuild.ini','-nosound','-unattended','-log=RouteBuild.log') -WorkingDirectory $work -WindowStyle Hidden -PassThru -Wait -RedirectStandardOutput $stdout
Get-Content -LiteralPath $stdout | Select-String -Pattern 'error|warning|Mutator exported|Compiling Run' | ForEach-Object {$_.Line}

$output = Join-Path $work 'HammRoute.u'
if ($ucc.ExitCode -ne 0 -or !(Test-Path -LiteralPath $output -PathType Leaf)) {
    throw "UCC failed. See $work\RouteBuild.log"
}
$dest = Join-Path $PSScriptRoot 'System'
$null = New-Item -ItemType Directory -Force -Path $dest
Copy-Item -LiteralPath $output -Destination $dest -Force
if ((Get-FileHash -LiteralPath $output).Hash -ne (Get-FileHash -LiteralPath (Join-Path $dest 'HammRoute.u')).Hash) {throw 'Package checksum mismatch'}
$real = (Resolve-Path -LiteralPath $temp).Path
if (($real -ne (Join-Path $base $id)) -or ((Get-Item -LiteralPath $real).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
    throw 'Unexpected scratch path'
}
Remove-Item -LiteralPath $real -Recurse -Force
Write-Output "Built $dest\HammRoute.u"
