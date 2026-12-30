# Windows PowerShell 5.1. Only clone into a new folder. Never reset an existing checkout.
[CmdletBinding()]
param([switch]$VerifyOnly)

$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$external=Join-Path $root 'external'
$checkout=Join-Path $external 'UrGLDrv'
if (!(Test-Path -LiteralPath $external) -and !$VerifyOnly) {
    $null=New-Item -ItemType Directory -Path $external
}
$directory=Get-Item -LiteralPath $external -Force
if (!$directory.PSIsContainer -or ($directory.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
    throw 'Expected a local external directory.'
}
if (!(Test-Path -LiteralPath $checkout)) {
    if ($VerifyOnly) {throw 'Missing external/UrGLDrv. Run Packaging\bridge-deps.ps1 to fetch it.'}
    git.exe clone --branch v0.3.6 --depth 1 --single-branch --config core.autocrlf=false 'https://github.com/urpackage-org/UrGLDrv.git' $checkout
    if ($LASTEXITCODE) {throw 'Failed to fetch UrGLDrv v0.3.6.'}
}
$directory=Get-Item -LiteralPath $checkout -Force
if (!$directory.PSIsContainer -or ($directory.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
    throw 'Expected a local external/UrGLDrv directory.'
}
# Use the same commit and source digest pins as the distribution verifier.
python.exe -B (Join-Path $PSScriptRoot 'pack.py') --check-bridge
if ($LASTEXITCODE) {throw 'Failed to verify UrGLDrv sources.'}
