# SPDX-License-Identifier: MPL-2.0
# Windows PowerShell 5.1. Exercise the compiled updater without starting the
# launcher, accessing GitHub, loading the driver or touching a game installation.
[CmdletBinding()]
param([string]$LauncherPath)

$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.Web.Extensions
Add-Type -AssemblyName System.Net.Http
$project=Split-Path -Parent $PSScriptRoot
if (!$LauncherPath) { $LauncherPath=Join-Path $PSScriptRoot 'out\Vulkan for UT2K4.exe' }
$exe=(Resolve-Path -LiteralPath $LauncherPath).ProviderPath
$assembly=[Reflection.Assembly]::Load([IO.File]::ReadAllBytes($exe))
$updates=$assembly.GetType('Hamm.Updates',$true)
$installer=$assembly.GetType('Hamm.Installer',$true)
$flags=[Reflection.BindingFlags]'Static,NonPublic'
$release=[IO.File]::ReadAllText("$project\VERSION").TrimEnd([char[]]"`r`n")
$driver=[IO.File]::ReadAllBytes("$project\build\Native\VulkanDrv.dll")
$menu=[IO.File]::ReadAllBytes("$project\Native\Menu\System\VulkanMenu.u")
$prefix='Vulkan for UT2K4/'
$encoding=[Text.UTF8Encoding]::new($false)
$checks=[Collections.Generic.List[string]]::new()

function Invoke-Updater([string]$Method,[object[]]$Values) {
    # Unwrap pipeline output such as ConvertTo-Json before reflection.
    for ($i=0;$i -lt $Values.Count;$i++) { $Values[$i]=$Values[$i].PSObject.BaseObject }
    $updates.GetMethod($Method,$flags).Invoke($null,$Values)
}

function Assert-UpdateTest([bool]$Pass,[string]$Name) {
    if (!$Pass) {throw "Failed update test. $Name"}
    $checks.Add($Name)
}

function Assert-UpdateRejected([scriptblock]$Operation,[string]$Pattern,[string]$Name) {
    $reason=$null
    try { $null=& $Operation } catch { $reason=$_.Exception.GetBaseException().Message }
    if (!$reason -or $reason -notmatch $Pattern) {
        throw "$Name expected '$Pattern', received '$reason'."
    }
    $checks.Add($Name)
}

function Get-AssetDigest([byte[]]$Bytes) {
    $hash=[Security.Cryptography.SHA256]::Create()
    try { 'sha256:'+([BitConverter]::ToString($hash.ComputeHash($Bytes))).Replace('-','').ToLowerInvariant() }
    finally { $hash.Dispose() }
}

function New-ReleaseMetadata([byte[]]$Bytes,[string]$Version=$release) {
    $name="Vulkan-for-UT2K4-v$Version-Win64.zip"
    $uri="https://github.com/HammSoftware/ut2k4-vulkan-raytracing/releases/download/v$Version/$name"
    @{ tag_name="v$Version";draft=$false;prerelease=$false;assets=@(
        @{name=$name;size=$Bytes.Length;digest=(Get-AssetDigest $Bytes);browser_download_url=$uri}
    )}
}

function Read-TestRelease([hashtable]$Metadata) {
    $json=ConvertTo-Json -InputObject $Metadata -Depth 5 -Compress
    Invoke-Updater ReadRelease @($json)
}

function Add-TestEntry([IO.Compression.ZipArchive]$Zip,[string]$Name,[byte[]]$Bytes) {
    $file=$Zip.CreateEntry($Name,[IO.Compression.CompressionLevel]::Fastest)
    $stream=$file.Open()
    try { $stream.Write($Bytes,0,$Bytes.Length) } finally { $stream.Dispose() }
}

function New-TestArchive([string]$Case='valid',[string]$Version=$release) {
    $buf=[IO.MemoryStream]::new()
    try {
        $zip=[IO.Compression.ZipArchive]::new($buf,[IO.Compression.ZipArchiveMode]::Create,$true)
        try {
            $text=$encoding.GetBytes($Version)
            if ($Case -eq 'long-version') { $text=$encoding.GetBytes('0'*65) }
            Add-TestEntry $zip ($prefix+'VERSION') $text
            if ($Case -eq 'duplicate') { Add-TestEntry $zip ($prefix+'VERSION') $text }
            $path=switch ($Case) {
                'traversal' {'Driver/../Driver/VulkanDrv.dll'}
                'backslash' {'Driver\VulkanDrv.dll'}
                'case' {'driver/vulkandrv.dll'}
                default {'Driver/VulkanDrv.dll'}
            }
            Add-TestEntry $zip ($prefix+$path) $driver
            if ($Case -eq 'empty') {
                Add-TestEntry $zip ($prefix+'Driver/VulkanMenu.u') ([byte[]]@())
            } elseif ($Case -ne 'missing') {
                Add-TestEntry $zip ($prefix+'Driver/VulkanMenu.u') $menu
            }
            # Neither a remote install script nor extra assets can be staged.
            Add-TestEntry $zip ($prefix+'Install.ps1') $text
            Add-TestEntry $zip ($prefix+'Lab/DM-VulkanLab.ut2') $text
            Add-TestEntry $zip '../ignored.txt' $text
            if ($Case -eq 'many') {
                foreach ($i in 1..123) { Add-TestEntry $zip "extra-$i" $text }
            }
        } finally { $zip.Dispose() }
        return ,$buf.ToArray()
    } finally { $buf.Dispose() }
}

function Invoke-TestStage($Asset,[byte[]]$Bytes,[string]$Name) {
    $dir=Join-Path $sandbox $Name
    [void][IO.Directory]::CreateDirectory("$dir\Driver")
    Invoke-Updater Stage @($Asset,$Bytes,$dir)
}

Assert-UpdateTest ($updates.GetField('VersionText',$flags).GetValue($null) -ceq $release) 'Installer version matches VERSION'
Assert-UpdateTest ((Invoke-Updater Parse @('0.12.0')) -gt (Invoke-Updater Parse @('0.9.99'))) 'Numeric version comparison'
Assert-UpdateTest ((Invoke-Updater Installed @('')) -ceq 'NONE') 'No game selected'
foreach ($old in 'NONE',$release,'65534.65534.65534') {
    Assert-UpdateTest (!(Invoke-Updater CanUpdate @($old))) "No local upgrade for $old"
}
foreach ($old in 'LEGACY','0.0.0') {
    Assert-UpdateTest (Invoke-Updater CanUpdate @($old)) "Allow local upgrade for $old"
}
foreach ($bad in '1','1.2','1.2.3.4','1.2.03','v1.0.0','1.2.0-beta','65535.0.0','1.2.3 ') {
    Assert-UpdateRejected {Invoke-Updater Parse @($bad)} 'Invalid release version' "Version $bad"
}

# The original standalone .NET Framework host negotiated TLS 1.0, while
# Windows PowerShell normally uses the OS protocol selection.
$defaults=[Net.ServicePointManager]::SecurityProtocol
$standard=[Net.Http.HttpClientHandler]::new()
try {
    foreach ($protocols in 'Ssl3,Tls','Tls11','SystemDefault','Tls12') {
        $handler=Invoke-Updater CreateHandler @([Net.SecurityProtocolType]$protocols)
        try {
            $expected=if ($protocols -in 'SystemDefault','Tls12') { $standard.SslProtocols }
                else { [Security.Authentication.SslProtocols]::Tls12 }
            Assert-UpdateTest ($handler.SslProtocols -eq $expected) "TLS policy for $protocols"
            Assert-UpdateTest (!$handler.AllowAutoRedirect -and !$handler.UseCookies -and
                $null -eq $handler.ServerCertificateCustomValidationCallback) "Transport restrictions for $protocols"
        } finally { $handler.Dispose() }
    }
} finally { $standard.Dispose() }
Assert-UpdateTest ($defaults -eq [Net.ServicePointManager]::SecurityProtocol) 'No process-wide protocol changes'

# Exercise the compiled HTTP handling without opening a socket or showing a dialog.
if (!('UpdateHttpFixture' -as [type])) {
    Add-Type -ReferencedAssemblies 'System.Net.Http.dll','System.dll' -TypeDefinition @'
using System;
using System.Net.Http;
using System.Threading;
using System.Threading.Tasks;
public sealed class UpdateHttpFixture : HttpMessageHandler {
    public int Status;
    public string Body;
    protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage req, CancellationToken cancel) {
        if (req.Method != HttpMethod.Get || req.RequestUri.Host != "api.github.com" ||
            req.Headers.Authorization != null || req.Headers.UserAgent.Count == 0)
            throw new InvalidOperationException("Unexpected request");
        return Task.FromResult(new HttpResponseMessage((System.Net.HttpStatusCode)Status) {
            Content = new StringContent(Body)
        });
    }
}
'@
}
function Invoke-UpdateResponse([int]$Status,[bool]$Metadata,[string]$Body='{}',[int]$Limit=1024) {
    $handler=[UpdateHttpFixture]::new()
    $handler.Status=$Status
    $handler.Body=$Body
    $api=$updates.GetField('Api',$flags).GetRawConstantValue()
    $task=Invoke-Updater Download @($handler,$api,$Limit,$Metadata,[Threading.CancellationToken]::None)
    return ,$task.GetAwaiter().GetResult()
}
Assert-UpdateTest ($null -eq (Invoke-UpdateResponse 404 $true)) 'Missing latest release'
Assert-UpdateRejected {Invoke-UpdateResponse 404 $false} 'HTTP 404' 'Missing asset'
Assert-UpdateRejected {Invoke-UpdateResponse 403 $true} 'HTTP 403' 'API denied request'
Assert-UpdateRejected {Invoke-UpdateResponse 200 $true '{}' 1} 'too large' 'Oversized metadata'
Assert-UpdateTest ($encoding.GetString((Invoke-UpdateResponse 200 $true)) -ceq '{}') 'Read API payload'

$valid=New-TestArchive
$metadata=New-ReleaseMetadata $valid
$asset=Read-TestRelease $metadata
Assert-UpdateTest ($asset.size -eq $valid.Length -and $asset.digest -ceq (Get-AssetDigest $valid)) 'Read a stable release'
# A missing API response, an empty release and incomplete assets provide no
# staged update. Do not call Check or Fetch, both of which require a network.
foreach ($json in 'null','{}','{"message":"Not Found"}') {
    Assert-UpdateRejected {Invoke-Updater ReadRelease @($json)} 'not a stable release' "No release from $json"
}
foreach ($bad in 'draft','prerelease','version','absent','duplicate','no-digest','short-digest','host','path','size') {
    $info=New-ReleaseMetadata $valid
    $first=$info.assets[0]
    $why='release asset'
    switch ($bad) {
        'draft' {$info.draft=$true; $why='not a stable release'}
        'prerelease' {$info.prerelease=$true; $why='not a stable release'}
        'version' {$info.tag_name='v0.1.00'; $why='Invalid release version'}
        'absent' {$info.assets=@(); $why='does not contain'}
        'duplicate' {$info.assets+=@($first)}
        'no-digest' {$first.Remove('digest')}
        'short-digest' {$first.digest='sha256:123'}
        'host' {$first.browser_download_url=$first.browser_download_url.Replace('github.com','example.invalid')}
        'path' {$first.browser_download_url=$first.browser_download_url.Replace('/download/','/download/../')}
        'size' {$first.size=128MB+1}
    }
    Assert-UpdateRejected {Read-TestRelease $info} $why "Release metadata $bad"
}

$base=[IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd('\')
$leaf='UT2K4-Updates-'+[guid]::NewGuid().ToString('N')
$sandbox=[IO.Path]::Combine($base,$leaf)
$null=New-Item -ItemType Directory -Path $sandbox
try {
    Invoke-TestStage $asset $valid 'valid'
    $staged=Get-ChildItem -LiteralPath $sandbox -File -Recurse -Force
    Assert-UpdateTest ($staged.Count -eq 3) 'Only the three allowed entries were extracted'
    foreach ($pair in @(@('Driver\VulkanDrv.dll',$driver),@('Driver\VulkanMenu.u',$menu))) {
        $copy=[IO.File]::ReadAllBytes("$sandbox\valid\$($pair[0])")
        Assert-UpdateTest ((Get-AssetDigest $copy) -ceq (Get-AssetDigest $pair[1])) "Exact copy of $($pair[0])"
    }
    $broken=[byte[]]$valid.Clone()
    $broken[20]=$broken[20] -bxor 1
    Assert-UpdateRejected {Invoke-TestStage $asset $broken 'digest'} 'verification failed' 'Wrong SHA-256'
    $asset.size++
    Assert-UpdateRejected {Invoke-TestStage $asset $valid 'size'} 'verification failed' 'Wrong download length'
    $asset.size--
    foreach ($bad in 'traversal','backslash','case','missing','empty','duplicate','long-version','many') {
        $bytes=New-TestArchive $bad
        $candidate=Read-TestRelease (New-ReleaseMetadata $bytes)
        $why=switch ($bad) {
            'duplicate' {'Duplicate file'}
            'many' {'Too many files'}
            default {'Missing or invalid'}
        }
        Assert-UpdateRejected {Invoke-TestStage $candidate $bytes $bad} $why "ZIP $bad"
    }
    $other='9.8.7'
    $bytes=New-TestArchive 'valid' $other
    $candidate=Read-TestRelease (New-ReleaseMetadata $bytes)
    Assert-UpdateRejected {Invoke-TestStage $candidate $bytes 'wrong-text'} 'does not match' 'VERSION differs from tag'
    $candidate=Read-TestRelease (New-ReleaseMetadata $bytes $other)
    Assert-UpdateRejected {Invoke-TestStage $candidate $bytes 'wrong-dll'} 'does not match' 'DLL differs from tag'

    # Use the staged package as-is. The fake game has no install receipt.
    $fake="$sandbox\Game & Tests"
    $null=New-Item -ItemType Directory -Path "$fake\System"
    [IO.File]::WriteAllText("$fake\System\UT2004.exe",'Not an executable')
    $run=$installer.GetMethod('Run',$flags)
    Assert-UpdateTest ($run.Invoke($null,@("$sandbox\valid",'Status','Driver',$fake,$null)) -ceq 'NONE') 'Status with staged files only'
    Assert-UpdateRejected {
        $run.Invoke($null,@("$sandbox\valid",'Update','Driver',$fake,$null))
    } 'No driver installation receipt|Close UT2004 and UnrealEd' 'Update rejects unowned game'
    Assert-UpdateRejected {Invoke-Updater Apply @($fake)} 'No local upgrade available' 'Local update requires an installed driver'
    Assert-UpdateTest ([IO.Directory]::GetFiles("$fake\System").Length -eq 1) 'No files installed without a receipt'
    Write-Output "Passed $($checks.Count) offline update checks for v$release."
} finally {
    $actual=(Resolve-Path -LiteralPath $sandbox).ProviderPath
    if ($actual -cne [IO.Path]::Combine($base,$leaf) -or
        ((Get-Item -LiteralPath $actual -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'Unexpected temporary test path.'
    }
    Remove-Item -LiteralPath $actual -Recurse -Force
}
