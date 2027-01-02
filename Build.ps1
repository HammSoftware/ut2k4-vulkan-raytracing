# SPDX-License-Identifier: MPL-2.0
# Windows PowerShell 5.1. No gameplay or editor window is opened.
[CmdletBinding()]
param(
    [switch]$FetchDependencies,
    [switch]$Compile,
    [string]$OutDirectory=(Join-Path $PSScriptRoot 'Dist')
)
$ErrorActionPreference='Stop'
Push-Location -LiteralPath $PSScriptRoot
try {
    $archive=python.exe -B Packaging/pack.py --archive-name
    if($LASTEXITCODE -or !$archive){throw 'Cannot determine release archive from VERSION.'}
    if($FetchDependencies){
        & .\Packaging\bridge-deps.ps1
        & .\Packaging\deps.ps1
        & .\Packaging\dlss-deps.ps1
        & .\Packaging\providers.ps1
    }
    if($Compile){
        if(!$FetchDependencies){
            & .\Packaging\bridge-deps.ps1 -VerifyOnly
            & .\Packaging\dlss-deps.ps1 -VerifyOnly
            & .\Packaging\providers.ps1 -VerifyOnly
        }
        & .\Packaging\native.cmd
        if($LASTEXITCODE){throw 'Native Vulkan renderer compilation failed.'}
        & .\Packaging\bridge.cmd
        if($LASTEXITCODE){throw 'UT2004 Vulkan driver compilation failed.'}
        & .\Launcher\build.ps1
    }
    python.exe -B Benchmark/Map/verify.py
    if($LASTEXITCODE){throw 'Invalid benchmark map.'}
    python.exe -B Packaging/pack.py --out $OutDirectory
    if($LASTEXITCODE){throw 'Packaging failed.'}
    Get-FileHash -LiteralPath (Join-Path $OutDirectory $archive) -Algorithm SHA256
} finally {
    Pop-Location
}
