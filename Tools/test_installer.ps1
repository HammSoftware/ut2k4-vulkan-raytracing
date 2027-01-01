# Windows PowerShell 5.1 developer test for the compiled installer engine.
# No real game paths or executables. Every install uses a synthetic folder.
[CmdletBinding()]
param()
$ErrorActionPreference='Stop'
[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false)
$project=Split-Path -LiteralPath $PSScriptRoot
$testBase=[IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd('\')
$testLeaf='UTLocalInstall.Tests-'+[guid]::NewGuid().ToString('N')
$sandbox=[IO.Path]::Combine($testBase,$testLeaf)
if ([IO.Directory]::Exists($sandbox) -or [IO.File]::Exists($sandbox)) { throw 'Test directory already exists.' }
[void][IO.Directory]::CreateDirectory($sandbox)
$pkg="$sandbox\Portable Copy"
$fake="$sandbox\Game Test ä [64]"
$system="$fake\System"
$map="$fake\Maps\DM-VulkanLab.ut2"
$legacyMap="$fake\Maps\DM-HammLab.ut2"
$texture="$fake\Textures\HammLabMaterials.utx"
$route="$system\HammRoute.u"
$cache="$system\DM-VulkanLab.ucl"
$legacyCache="$system\DM-HammLab.ucl"
$state="$system\.ut2004-option-Lab.dat"
$dll="$system\nvngx_dlss.dll"
$license="$system\NVIDIA-DLSS-LICENSE.txt"
$checks=[Collections.Generic.List[string]]::new()

function Assert-Case([bool]$Condition,[string]$Label) {
    if (!$Condition) { throw "Failed test. $Label" }
    $checks.Add($Label)
}
function New-InstallerFixture([switch]$SyntheticAbi) {
    # Compile a private copy of the same engine as the launcher. Inject the
    # process probe and fixture DLL pins here only, never into a shipped build.
    $sources=foreach ($name in 'Lease','InstallIni','InstallAuth','GameBuild','LocalInstall') {
        $code=[IO.File]::ReadAllText("$project\Launcher\$name.cs")
        if ($SyntheticAbi) {
            $code=$code.Replace('EB4EF5B451DA7DB3E4AC7F8242966578F481B98D8453E60768182B9AC54FAC88',(Get-FileHash -LiteralPath $core).Hash)
            $code=$code.Replace('1047054715E4429EFEF116C0FCD2D05CE9E523CB4A458F540BE4642D39238369',(Get-FileHash -LiteralPath $engine).Hash)
        }
        $code
    }
    $sources+=@'
namespace Hamm {
    // Resolve the unqualified Process type locally so the production
    // AssertGameClosed method checks a simulated process list.
    internal sealed class Process : System.IDisposable {
        public static Process[] GetProcesses() { return new[] {new Process()}; }
        public string ProcessName { get { return InstallFixture.Probe(); } }
        public void Dispose() {}
    }
    public static class InstallFixture {
        public static System.Func<string> Probe;
        public static string Run(string root,string mode,string component,string game,bool reinstall,
                                 System.Func<string,bool> confirmBackup) {
            return LocalInstall.Run(root,mode,component,game,reinstall,confirmBackup);
        }
        public static object InspectGame(string game) {
            var build=LocalInstall.InspectGame(game);
            return new {build.Compatible,build.Newer,build.Label,build.Advice};
        }
        public static string DirectoryId(string path) {
            using (var folder=UTLocalInstall.Lease.Directory(path)) return folder.Id;
        }
        public static string Identity(string path) {
            using (var file=UTLocalInstall.Lease.Existing(path,false,false)) return file.Id+"/"+file.Sha();
        }
    }
}
'@
    $options=[CodeDom.Compiler.CompilerParameters]::new()
    $options.GenerateInMemory=$true
    $options.ReferencedAssemblies.AddRange([string[]]@('System.dll','System.Core.dll','System.Security.dll'))
    $compiler=[Microsoft.CSharp.CSharpCodeProvider]::new()
    try {
        $result=$compiler.CompileAssemblyFromSource($options,[string[]]$sources)
        if ($result.Errors.HasErrors) { throw ($result.Errors -join [Environment]::NewLine) }
        return $result.CompiledAssembly.GetType('Hamm.InstallFixture',$true)
    } finally { $compiler.Dispose() }
}
function Invoke-SyntheticInstall([string]$Action,[string]$Selection='Lab',[int]$BusyAfter=0,
    [scriptblock]$BeforeCommit=$null,[switch]$Reinstall,[Func[string,bool]]$ConfirmBackup=$null) {
    if ($fake -cne "$sandbox\Game Test ä [64]" -or $pkg -cne "$sandbox\Portable Copy") { throw 'Unexpected test target.' }
    $probe=@{Calls=0}
    $fixture::Probe=[Func[string]]{
        $probe.Calls++
        if ($probe.Calls -eq 3 -and $BeforeCommit) { & $BeforeCommit }
        if ($BusyAfter -gt 0 -and $probe.Calls -ge $BusyAfter) {
            if ($BusyAfter -eq 1) { return 'UT2004-Win64' }
            return 'unrealed'
        }
        return 'explorer'
    }
    try { $message=$fixture::Run($pkg,$Action,$Selection,$fake,$Reinstall.IsPresent,$ConfirmBackup) }
    finally { $fixture::Probe=$null }
    if ($Action -eq 'Status') {
        if (!$message -or $message -cnotmatch '\A(NONE|LEGACY|[0-9]+\.[0-9]+\.[0-9]+)\z') {
            throw 'Status must return exactly one ASCII line.'
        }
    }
    if ($Action -eq 'Status' -or $ConfirmBackup) { return $message }
}
function Assert-Rejection([scriptblock]$Action,[string]$Expected) {
    $why=''
    try { & $Action } catch { $why=$_.Exception.Message }
    if (!$why -or $why -notmatch $Expected) { throw "Expected '$Expected', received '$why'." }
    $checks.Add($Expected)
}
function Set-LegacyReceipt([string]$Selection='Driver') {
    # Recreate the historical slot layout using the same hashes, file IDs
    # and DPAPI scope. Moving within a directory preserves file identity.
    $receipt=$driverState
    if ($Selection -eq 'Lab') {
        $receipt=$state
        [IO.File]::Move($map,$legacyMap)
        if ([IO.File]::Exists($cache)) { [IO.File]::Move($cache,$legacyCache) }
    }
    $entropy=[Text.Encoding]::UTF8.GetBytes("UTLocalInstall-v1|$Selection|$($fixture::DirectoryId($fake))|$($fixture::DirectoryId($system))")
    $cipher=[IO.File]::ReadAllBytes($receipt)
    $plain=[Security.Cryptography.ProtectedData]::Unprotect($cipher,$entropy,'CurrentUser')
    $text=[Text.Encoding]::ASCII.GetString($plain)
    if ($Selection -eq 'Lab') {
        $legacy=$text.Replace('4=','0=').Replace('5=','3=')
    } else {
        $assets="0=$($fixture::Identity($driver));1=$($fixture::Identity($menu))"
        $classes='GUIController=Other.MyGui;RenderDevice=AntiDrv.AntiRenderDevice'
        Assert-Case ($text -ceq "$assets;Version=0.1.0;$classes") 'Driver receipt matches the original DPAPI payload'
        $legacy="$assets;$classes"
    }
    if ($legacy -ceq $text) { throw 'Fixture already in legacy format.' }
    $encrypted=[Security.Cryptography.ProtectedData]::Protect([Text.Encoding]::ASCII.GetBytes($legacy),$entropy,'CurrentUser')
    [IO.File]::WriteAllBytes($receipt,$encrypted)
}
function Test-NoResidue {
    foreach ($path in "$fake\Maps","$fake\Textures",$system) {
        if ([IO.Directory]::GetFiles($path,'.ut-*.tmp').Length) { return $false }
    }
    return $true
}
function Remove-SyntheticDirectory([string]$Path) {
    # Only remove the exact directory allocated by this test. Never follow
    # a junction, even if an earlier assertion interrupted a junction test.
    $full=[IO.Path]::GetFullPath($Path)
    if ($sandbox -cne [IO.Path]::Combine($testBase,$testLeaf) -or
        $testLeaf -cnotmatch '^UTLocalInstall\.Tests-[a-f0-9]{32}$' -or
        ($full -cne $sandbox -and !$full.StartsWith($sandbox+'\',[StringComparison]::Ordinal))) {
        throw 'Unsafe test path. Cleanup aborted.'
    }
    if (!([IO.File]::GetAttributes($full) -band [IO.FileAttributes]::ReparsePoint)) {
        foreach ($child in [IO.Directory]::GetDirectories($full)) { Remove-SyntheticDirectory $child }
        foreach ($child in [IO.Directory]::GetFiles($full)) { [IO.File]::Delete($child) }
    }
    [IO.Directory]::Delete($full)
}
try {
    foreach ($dir in "$pkg\Driver","$pkg\Lab","$pkg\DLSS","$fake\Maps","$fake\Textures",$system,"$sandbox\Private") {
        [void][IO.Directory]::CreateDirectory($dir)
    }
    Add-Type -AssemblyName System.Security
    $fixture=New-InstallerFixture
    [IO.File]::WriteAllText("$system\UT2004.exe",'Synthetic test marker only.')
    [IO.File]::WriteAllText("$system\UT2004.ini",'Keep this intact.')
    [IO.File]::WriteAllText("$system\d3d11.dll",'Keep the existing renderer.')
    [IO.File]::WriteAllText("$pkg\Lab\DM-VulkanLab.ut2",'map bytes')
    [IO.File]::WriteAllText("$pkg\Lab\HammLabMaterials.utx",'texture bytes')
    [IO.File]::WriteAllText("$pkg\Lab\HammRoute.u",'route bytes')
    [IO.File]::WriteAllText("$pkg\Lab\DM-VulkanLab.ucl",'map browser entry')
    $private="$sandbox\Private\user.txt"
    [IO.File]::WriteAllText($private,'private')

    Assert-Rejection { Invoke-SyntheticInstall Install Lab 1 } 'UnrealEd'
    Assert-Rejection { Invoke-SyntheticInstall Install Lab 3 } 'UnrealEd'
    Assert-Rejection { Invoke-SyntheticInstall Install Lab 4 } 'UnrealEd'
    Assert-Case (!(Test-Path -LiteralPath $map) -and !(Test-Path -LiteralPath $state) -and
        ![IO.File]::Exists($cache) -and (Test-NoResidue)) 'Stop before commit'
    # A foreign file races the third publish. The first two files have
    # already been published, so this also exercises install rollback.
    Assert-Rejection {
        Invoke-SyntheticInstall Install Lab 0 { [IO.File]::WriteAllText($route,'race') }
    } 'Access failed'
    Assert-Case (![IO.File]::Exists($map) -and ![IO.File]::Exists($texture) -and ![IO.File]::Exists($state) -and
        [IO.File]::ReadAllText($route) -ceq 'race' -and ![IO.File]::Exists($cache) -and
        (Test-NoResidue)) 'Rollback after publication'
    [IO.File]::Delete($route)
    $probeDir=@{Locked=$false}
    Invoke-SyntheticInstall Install Lab 0 {
        try { [IO.Directory]::Move("$fake\Maps","$fake\Swapped") }
        catch [IO.IOException] { $probeDir.Locked=$true }
    }
    Assert-Case $probeDir.Locked 'Directory locked during writes'
    Assert-Case ([IO.File]::ReadAllText($cache) -ceq 'map browser entry') 'Fresh Lab installs the map cache'
    Assert-Case ([IO.File]::ReadAllText($map) -ceq 'map bytes' -and [IO.File]::ReadAllText($route) -ceq 'route bytes' -and [IO.File]::ReadAllText($texture) -ceq 'texture bytes') 'Lab files'
    $originalHash=(Get-FileHash -LiteralPath $state).Hash
    Invoke-SyntheticInstall Install
    Assert-Case ($originalHash -ceq (Get-FileHash -LiteralPath $state).Hash) 'Idempotent receipt'
    [IO.File]::WriteAllText("$pkg\Lab\DM-VulkanLab.ut2",'new map bytes')
    Invoke-SyntheticInstall Install
    Assert-Case ([IO.File]::ReadAllText($map) -ceq 'new map bytes' -and (Test-NoResidue)) 'Refresh owned test map'
    [IO.File]::WriteAllText("$pkg\Lab\DM-VulkanLab.ut2",'map bytes')
    [IO.File]::Delete($texture)
    Invoke-SyntheticInstall Install
    Assert-Case ([IO.File]::ReadAllText($texture) -ceq 'texture bytes' -and (Test-NoResidue)) 'Repair'
    Assert-Rejection { Invoke-SyntheticInstall Uninstall Lab 2 } 'UnrealEd'

    # A read-only second destination fails after the first deletion was marked.
    $readonly=[IO.File]::GetAttributes($texture)
    try {
        [IO.File]::SetAttributes($texture,($readonly -bor [IO.FileAttributes]::ReadOnly))
        Assert-Rejection { Invoke-SyntheticInstall Uninstall } 'Access failed'
    } finally { [IO.File]::SetAttributes($texture,$readonly) }
    Assert-Case ([IO.File]::Exists($map) -and [IO.File]::Exists($state) -and [IO.File]::Exists($route)) 'Deletion rolled back'

    [IO.Directory]::Move($system,"$fake\Backup")
    [void][IO.Directory]::CreateDirectory($system)
    [IO.File]::Copy("$fake\Backup\UT2004.exe","$system\UT2004.exe")
    [IO.File]::Copy("$fake\Backup\.ut2004-option-Lab.dat",$state)
    Assert-Rejection { Invoke-SyntheticInstall Uninstall } 'installation receipt'
    Assert-Case ([IO.File]::Exists($map) -and [IO.File]::Exists($texture)) 'Copied receipt rejected'
    [IO.File]::Delete("$system\UT2004.exe")
    [IO.File]::Delete($state)
    [IO.Directory]::Delete($system)
    [IO.Directory]::Move("$fake\Backup",$system)
    $saved=[IO.File]::ReadAllBytes($state)
    [IO.File]::WriteAllText($state,'{"files":["..\..\Private\user.txt","..\System\UT2004.ini"]}')
    Assert-Rejection { Invoke-SyntheticInstall Uninstall } 'installation receipt'
    Assert-Rejection { Invoke-SyntheticInstall Install } 'installation receipt'
    Assert-Case ([IO.File]::Exists($map) -and [IO.File]::ReadAllText($private) -ceq 'private') 'Tampered receipt'
    [IO.File]::WriteAllBytes($state,$saved)
    [IO.File]::WriteAllText($map,'user revision')
    [IO.File]::Move($route,"$sandbox\Private\old-route")
    [IO.File]::WriteAllText($route,'route bytes')
    Assert-Rejection { Invoke-SyntheticInstall Install } 'modified or replaced'
    Invoke-SyntheticInstall Uninstall
    Invoke-SyntheticInstall Uninstall
    Assert-Case (![IO.File]::Exists($cache)) 'Uninstall removes the unchanged owned cache'
    Assert-Case ([IO.File]::ReadAllText($map) -ceq 'user revision' -and [IO.File]::Exists($route) -and ![IO.File]::Exists($texture) -and ![IO.File]::Exists($state)) 'Preserve replacements and modifications'
    [IO.File]::Delete($map)
    [IO.File]::WriteAllText($texture,'older version')
    Assert-Rejection { Invoke-SyntheticInstall Install } 'different version'
    Assert-Case (![IO.File]::Exists($map) -and [IO.File]::ReadAllText($texture) -ceq 'older version') 'No partial installation on conflict'
    [IO.File]::Delete($texture)
    Invoke-SyntheticInstall Install
    Invoke-SyntheticInstall Uninstall
    Assert-Case (![IO.File]::Exists($map) -and ![IO.File]::Exists($texture) -and [IO.File]::Exists($route)) 'Pre-existing identical file remains unowned'
    [IO.File]::Delete($route)

    foreach ($text in 'old user cache','map browser entry') {
        [IO.File]::WriteAllText($cache,$text)
        Invoke-SyntheticInstall Install
        Invoke-SyntheticInstall Uninstall
        Assert-Case ([IO.File]::ReadAllText($cache) -ceq $text) 'Unowned cache stays unowned'
        [IO.File]::Delete($cache)
    }
    Invoke-SyntheticInstall Install Lab 0 { [IO.File]::WriteAllText($cache,'game cache created during setup') }
    Assert-Case ([IO.File]::Exists($map) -and [IO.File]::Exists($state)) 'Concurrent UCL creation does not block the map'
    Invoke-SyntheticInstall Uninstall
    Assert-Case ([IO.File]::ReadAllText($cache) -ceq 'game cache created during setup' -and (Test-NoResidue)) 'Concurrent cache retained'
    $locked=[IO.File]::Open($cache,'Open','ReadWrite','None')
    try {
        Invoke-SyntheticInstall Install
        Invoke-SyntheticInstall Uninstall
    } finally { $locked.Dispose() }
    Assert-Case ([IO.File]::ReadAllText($cache) -ceq 'game cache created during setup') 'Locked cache retained'
    [IO.File]::Delete($cache)

    # The cache is optional even in a package with the new name.
    [IO.File]::Delete("$pkg\Lab\DM-VulkanLab.ucl")
    Invoke-SyntheticInstall Install
    Assert-Case ([IO.File]::Exists($map) -and ![IO.File]::Exists($cache)) 'Lab without optional UCL'
    [IO.File]::WriteAllText("$pkg\Lab\DM-VulkanLab.ucl",'map browser entry')
    Invoke-SyntheticInstall Install
    Assert-Case ([IO.File]::ReadAllText($cache) -ceq 'map browser entry') 'Seed missing cache on legacy repair'
    [IO.File]::WriteAllText($cache,'recreated by UT2004')
    Invoke-SyntheticInstall Install
    Invoke-SyntheticInstall Uninstall
    Assert-Case ([IO.File]::ReadAllText($cache) -ceq 'recreated by UT2004') 'Preserve rewritten UCL during repair and uninstall'
    [IO.File]::Delete($cache)
    Invoke-SyntheticInstall Install
    [IO.File]::SetAttributes($cache,[IO.FileAttributes]::ReadOnly)
    try { Invoke-SyntheticInstall Uninstall }
    finally { [IO.File]::SetAttributes($cache,[IO.FileAttributes]::Normal) }
    Assert-Case ([IO.File]::Exists($cache) -and ![IO.File]::Exists($map)) 'Read-only map cache does not block uninstall'
    [IO.File]::Delete($cache)
    Invoke-SyntheticInstall Install
    [IO.File]::Move($cache,"$sandbox\Private\previous.ucl")
    [IO.File]::Copy("$pkg\Lab\DM-VulkanLab.ucl",$cache)
    Invoke-SyntheticInstall Uninstall
    Assert-Case ([IO.File]::ReadAllText($cache) -ceq 'map browser entry') 'Identical replacement has a new file ID'
    [IO.File]::Delete($cache)
    $null=New-Item -ItemType HardLink -Path $cache -Target $private
    Invoke-SyntheticInstall Install
    Invoke-SyntheticInstall Uninstall
    Assert-Case ([IO.File]::ReadAllText($cache) -ceq 'private' -and [IO.File]::ReadAllText($private) -ceq 'private') 'Never write through a linked cache'
    [IO.File]::Delete($cache)

    # A previous release managed four files. The new route checks the new
    # level name, but the texture package keeps its name and file identity.
    Invoke-SyntheticInstall Install
    Set-LegacyReceipt Lab
    $prior=(Get-FileHash -LiteralPath $state).Hash
    [IO.File]::WriteAllText("$pkg\Lab\DM-VulkanLab.ut2",'new map')
    [IO.File]::WriteAllText("$pkg\Lab\DM-VulkanLab.ucl",'new map browser entry')
    [IO.File]::WriteAllText("$pkg\Lab\HammRoute.u",'new route')
    [IO.File]::WriteAllText($legacyMap,'customized old map')
    Assert-Rejection { Invoke-SyntheticInstall Install } 'modified or replaced'
    Assert-Case ([IO.File]::ReadAllText($legacyMap) -ceq 'customized old map' -and
        ![IO.File]::Exists($map) -and ![IO.File]::Exists($cache)) 'No migration of a customized map'
    [IO.File]::WriteAllText($legacyMap,'map bytes')
    [IO.File]::WriteAllText($legacyCache,'custom map browser entry')
    Assert-Rejection { Invoke-SyntheticInstall Install } 'modified or replaced'
    Assert-Case ([IO.File]::ReadAllText($legacyCache) -ceq 'custom map browser entry') 'Do not replace an edited old cache'
    [IO.File]::WriteAllText($legacyCache,'map browser entry')
    [IO.File]::WriteAllText($route,'customized route')
    Assert-Rejection { Invoke-SyntheticInstall Install } 'modified or replaced'
    [IO.File]::WriteAllText($route,'route bytes')
    Assert-Rejection {
        Invoke-SyntheticInstall Install Lab 0 { [IO.File]::WriteAllText($map,'foreign map') }
    } 'Access failed'
    Assert-Case ([IO.File]::ReadAllText($map) -ceq 'foreign map' -and ![IO.File]::Exists($cache) -and
        [IO.File]::ReadAllText($route) -ceq 'route bytes' -and [IO.File]::Exists($legacyMap) -and
        [IO.File]::Exists($legacyCache) -and $prior -ceq (Get-FileHash -LiteralPath $state).Hash -and
        (Test-NoResidue)) 'Failed upgrade restores the old route, receipt and map browser'
    [IO.File]::Delete($map)
    [IO.File]::SetAttributes($legacyCache,[IO.FileAttributes]::ReadOnly)
    try { Assert-Rejection { Invoke-SyntheticInstall Install } 'Access failed' }
    finally { [IO.File]::SetAttributes($legacyCache,[IO.FileAttributes]::Normal) }
    Assert-Case ([IO.File]::Exists($legacyMap) -and ![IO.File]::Exists($map) -and ![IO.File]::Exists($cache) -and
        [IO.File]::ReadAllText($route) -ceq 'route bytes' -and $prior -ceq (Get-FileHash -LiteralPath $state).Hash -and
        (Test-NoResidue)) 'Failed retirement rolls back the new map, cache, shared files and receipt'
    Invoke-SyntheticInstall Install
    Invoke-SyntheticInstall Install
    Assert-Case (![IO.File]::Exists($legacyMap) -and ![IO.File]::Exists($legacyCache) -and
        [IO.File]::ReadAllText($map) -ceq 'new map' -and [IO.File]::ReadAllText($cache) -ceq 'new map browser entry' -and
        [IO.File]::ReadAllText($route) -ceq 'new route' -and [IO.File]::ReadAllText($texture) -ceq 'texture bytes' -and
        (Test-NoResidue)) 'Upgrade leaves only VulkanLab in the map browser'
    [IO.File]::WriteAllText($legacyMap,'personal copy')
    [IO.File]::WriteAllText($legacyCache,'personal entry')
    Invoke-SyntheticInstall Uninstall
    Assert-Case (![IO.File]::Exists($map) -and ![IO.File]::Exists($cache) -and ![IO.File]::Exists($texture) -and
        ![IO.File]::Exists($route) -and ![IO.File]::Exists($state) -and [IO.File]::ReadAllText($legacyMap) -ceq 'personal copy' -and
        [IO.File]::ReadAllText($legacyCache) -ceq 'personal entry') 'New receipt never owns old paths'
    [IO.File]::Delete($legacyMap)
    [IO.File]::Delete($legacyCache)
    Invoke-SyntheticInstall Install
    Set-LegacyReceipt Lab
    Invoke-SyntheticInstall Uninstall
    Assert-Case (![IO.File]::Exists($legacyMap) -and ![IO.File]::Exists($legacyCache) -and
        ![IO.File]::Exists($state)) 'Remove legacy map and cache without upgrading'

    # Older receipts predate the optional UCL. UE2 or a user owns that cache.
    [IO.File]::Delete("$pkg\Lab\DM-VulkanLab.ucl")
    Invoke-SyntheticInstall Install
    Set-LegacyReceipt Lab
    [IO.File]::WriteAllText($legacyCache,'external cache')
    [IO.File]::WriteAllText("$pkg\Lab\DM-VulkanLab.ucl",'new map browser entry')
    Invoke-SyntheticInstall Install
    Assert-Case (![IO.File]::Exists($legacyMap) -and [IO.File]::Exists($map) -and
        [IO.File]::ReadAllText($cache) -ceq 'new map browser entry') 'Migrate a three-slot Lab receipt'
    Invoke-SyntheticInstall Uninstall
    Assert-Case ([IO.File]::ReadAllText($legacyCache) -ceq 'external cache' -and
        ![IO.File]::Exists($cache)) 'Preserve an unowned old UCL even after uninstall'
    [IO.File]::Delete($legacyCache)

    # A user may already have copied the new map manually. If every target
    # is unowned, retire the old receipt instead of signing an empty one.
    [IO.File]::Copy("$pkg\Lab\HammRoute.u",$route)
    [IO.File]::Copy("$pkg\Lab\HammLabMaterials.utx",$texture)
    Invoke-SyntheticInstall Install
    Set-LegacyReceipt Lab
    [IO.File]::Copy("$pkg\Lab\DM-VulkanLab.ut2",$map)
    [IO.File]::Copy("$pkg\Lab\DM-VulkanLab.ucl",$cache)
    Invoke-SyntheticInstall Install
    Invoke-SyntheticInstall Uninstall
    Assert-Case (![IO.File]::Exists($state) -and ![IO.File]::Exists($legacyMap) -and
        ![IO.File]::Exists($legacyCache) -and [IO.File]::Exists($map) -and [IO.File]::Exists($cache) -and
        [IO.File]::Exists($route) -and [IO.File]::Exists($texture)) 'Migration never adopts manually installed copies'
    foreach ($file in $map,$cache,$texture,$route) { [IO.File]::Delete($file) }

    # Links, including those passed as the manifest itself, must be refused.
    $null=New-Item -ItemType HardLink -Path $map -Target $private
    Assert-Rejection { Invoke-SyntheticInstall Install } 'Link'
    [IO.File]::Delete($map)
    $null=New-Item -ItemType HardLink -Path $state -Target $private
    Assert-Rejection { Invoke-SyntheticInstall Uninstall } 'Link'
    [IO.File]::Delete($state)
    [IO.Directory]::Delete("$fake\Maps")
    $null=New-Item -ItemType Junction -Path "$fake\Maps" -Target "$sandbox\Private"
    try {
        Assert-Rejection { Invoke-SyntheticInstall Install } 'Link'
        Assert-Case (![IO.File]::Exists("$sandbox\Private\DM-VulkanLab.ut2")) 'No writes through junctions'
    } finally {
        [IO.Directory]::Delete("$fake\Maps")
        [void][IO.Directory]::CreateDirectory("$fake\Maps")
    }
    Assert-Case ([IO.File]::ReadAllText($private) -ceq 'private') 'Link target unchanged'

    [IO.File]::WriteAllText("$pkg\DLSS\nvngx_dlss.dll",'unsigned test binary')
    Assert-Rejection { Invoke-SyntheticInstall Install DLSS } 'checksum'
    Assert-Case (![IO.File]::Exists($dll)) 'Reject tampered DLL'
    $source="$project\external\DLSS\lib\Windows_x86_64\rel\nvngx_dlss.dll"
    if ([IO.File]::Exists($source)) {
        [IO.File]::Copy($source,"$pkg\DLSS\nvngx_dlss.dll",$true)
        [IO.File]::Copy($source,"$pkg\DLSS\nvngx_dlssg.dll",$true)
        Assert-Rejection { Invoke-SyntheticInstall Install DLSS } 'checksum'
        Assert-Case (![IO.File]::Exists($dll)) 'Reject swapped FG library before installing either DLL'
        [IO.File]::Copy("$project\external\DLSS\lib\Windows_x86_64\rel\nvngx_dlssg.dll","$pkg\DLSS\nvngx_dlssg.dll",$true)
        Invoke-SyntheticInstall Install DLSS
        Assert-Case ([IO.File]::Exists("$system\nvngx_dlssg.dll")) 'Frame Generation library installed'
        Assert-Case ([IO.File]::Exists($dll) -and ![IO.File]::Exists($license)) 'Optional license'
        Invoke-SyntheticInstall Uninstall DLSS
        [IO.File]::Copy("$project\external\DLSS\LICENSE.txt","$pkg\DLSS\LICENSE.txt")
        Invoke-SyntheticInstall Install
        Invoke-SyntheticInstall Install DLSS
        Assert-Case ([IO.File]::Exists($dll) -and [IO.File]::Exists($license) -and [IO.File]::Exists($state)) 'Both components'
        Invoke-SyntheticInstall Uninstall
        Assert-Case ([IO.File]::Exists($dll) -and [IO.File]::Exists($license) -and ![IO.File]::Exists($map)) 'Independent uninstall'
        [IO.File]::Delete("$pkg\DLSS\LICENSE.txt")
        [IO.File]::Delete("$pkg\DLSS\nvngx_dlss.dll")
        [IO.File]::Delete("$pkg\DLSS\nvngx_dlssg.dll")
        Invoke-SyntheticInstall Uninstall DLSS
        Assert-Case (![IO.File]::Exists("$system\nvngx_dlssg.dll")) 'Frame Generation library removed'
        Assert-Case (![IO.File]::Exists($dll) -and ![IO.File]::Exists($license)) 'Uninstall without package files'
    } else { Write-Warning 'Signed DLL missing. Skipped the positive DLSS test.' }

    # Test the production guard, then pin only the sandbox copy to two inert
    # fixture files. No command-line switch bypasses the project's ABI check.
    $versionPath="$pkg\VERSION"
    [IO.File]::WriteAllText($versionPath,"0.1.0")
    $driver="$system\VulkanDrv.dll"
    $menu="$system\VulkanMenu.u"
    $driverState="$system\.ut2004-option-Driver.dat"
    $ini="$system\UT2004.ini"
    $options="$system\VulkanDrv.ini"
    $core="$system\Core.dll"
    $engine="$system\Engine.dll"
    $buildIni="$system\Build.ini"
    $supported="[BuildVersion]`r`nLabel=UT2004_v3374_[2026-10-20_19.13]_185bad7f`r`n"
    $older=$supported.Replace('3374','3369').Replace('185bad7f','12345678')
    $newer=$supported.Replace('3374','3375').Replace('185bad7f','abcdef12')
    $build=$fixture::InspectGame($fake)
    Assert-Case (!$build.Compatible -and $build.Label -and $build.Advice) 'Missing game binaries give an actionable diagnostic'
    [IO.File]::WriteAllText("$pkg\Driver\VulkanDrv.dll",'driver fixture')
    [IO.File]::WriteAllText("$pkg\Driver\VulkanMenu.u",'menu fixture')
    [IO.File]::WriteAllText($core,'dummy Core')
    [IO.File]::WriteAllText($engine,'dummy Engine')
    [IO.File]::WriteAllText($options,'Keep Vulkan preferences.')
    $build=$fixture::InspectGame($fake)
    Assert-Case (!$build.Compatible -and !$build.Newer -and $build.Label -match 'unknown') 'Unknown game build without metadata'
    $gameLog="$system\UT2004.log"
    [IO.File]::WriteAllText($gameLog,"Init: Version: 3369 (128.29)`r`n")
    try {
        $build=$fixture::InspectGame($fake)
        Assert-Case (!$build.Compatible -and !$build.Newer -and $build.Label -match 'Last run.*3369') 'A game log only identifies the last run'
    } finally { [IO.File]::Delete($gameLog) }
    [IO.File]::WriteAllText($buildIni,$supported)
    $build=$fixture::InspectGame($fake)
    Assert-Case (!$build.Compatible -and !$build.Newer -and $build.Label -match '3374.*185bad7f' -and
        $build.Advice) 'A spoofed 3374 Build.ini cannot approve unsupported DLLs'
    Assert-Rejection { Invoke-SyntheticInstall Install Driver } '3374 Win64'
    [IO.File]::WriteAllText($buildIni,$older)
    $build=$fixture::InspectGame($fake)
    Assert-Case (!$build.Compatible -and !$build.Newer -and $build.Label -match '3369' -and
        $build.Advice -match '3374') 'Recognize 3369 and recommend the supported patch'
    [IO.File]::WriteAllText($buildIni,$newer)
    $build=$fixture::InspectGame($fake)
    Assert-Case (!$build.Compatible -and $build.Newer -and $build.Label -match '3375' -and
        $build.Advice -match 'compatible driver' -and $build.Advice -notmatch '3374') 'A newer build does not prompt a blind downgrade'
    [IO.File]::Delete($buildIni)
    $fixture=New-InstallerFixture -SyntheticAbi
    $build=$fixture::InspectGame($fake)
    Assert-Case ($build.Compatible -and $build.Label -match '3374') 'Verified DLLs identify 3374 without Build.ini'
    [IO.File]::WriteAllText($buildIni,$older)
    $build=$fixture::InspectGame($fake)
    Assert-Case ($build.Compatible -and $build.Label -match '3374' -and $build.Label -notmatch '3369') 'Verified DLLs override a stale build label'
    [IO.File]::WriteAllText($buildIni,$supported)
    foreach ($binary in $core,$engine) {
        $bytes=[IO.File]::ReadAllBytes($binary)
        try {
            [IO.File]::WriteAllText($binary,'mismatched DLL')
            Assert-Case (!$fixture::InspectGame($fake).Compatible) "Build detection requires the correct $(Split-Path -Leaf $binary)"
            Assert-Rejection { Invoke-SyntheticInstall Install Driver } '3374 Win64'
        } finally { [IO.File]::WriteAllBytes($binary,$bytes) }
    }
    [IO.File]::Delete($buildIni)
    Assert-Rejection { Invoke-SyntheticInstall Install Driver } 'Engine.Engine'
    $original=('[Engine.Engine]','RenderDevice=AntiDrv.AntiRenderDevice',';RenderDevice=Other.Comment',
        ' GUIController = "Other.MyGui"  ; äöü','[Editor.EditorEngine]','RenderDevice=Other.OutOfScope',
        'GUIController=Other.OutOfScope','CustomValue=17') -join "`r`n"
    $activated=$original.Replace('Other.MyGui','VulkanMenu.MenuController')
    $vulkan=$activated.Replace('AntiDrv.AntiRenderDevice','VulkanDrv.VulkanRenderDevice')
    [IO.File]::WriteAllText($ini,"[Engine.Engine]`r`n"+$original)
    Assert-Rejection { Invoke-SyntheticInstall Install Driver } 'exactly one'
    [IO.File]::WriteAllText($ini,$original.Replace('[Editor.EditorEngine]',"guicontroller=Other.Duplicate`n[Editor.EditorEngine]"))
    Assert-Rejection { Invoke-SyntheticInstall Install Driver } 'duplicate setting'
    Assert-Case (![IO.File]::Exists($driver) -and ![IO.File]::Exists($driverState) -and
        (Test-NoResidue)) 'Duplicate setting rejected before any changes'
    $ansi=[Text.Encoding]::GetEncoding(1252)
    [IO.File]::WriteAllText($ini,$original,$ansi)
    Assert-Rejection { Invoke-SyntheticInstall Update Lab } 'Driver only'
    Assert-Rejection { Invoke-SyntheticInstall Status DLSS } 'Driver only'
    Assert-Case ((Invoke-SyntheticInstall Status Driver 1) -ceq 'NONE') 'No driver receipt while game running'
    Assert-Rejection { Invoke-SyntheticInstall Update Driver } 'No driver installation receipt'
    Assert-Rejection { Invoke-SyntheticInstall Update Driver -Reinstall } 'No driver installation receipt'
    Assert-Rejection { Invoke-SyntheticInstall Update Lab -Reinstall } 'Driver only'
    Assert-Rejection { Invoke-SyntheticInstall Update DLSS -Reinstall } 'Driver only'
    foreach ($invalidMode in 'Install','Uninstall','Status') {
        Assert-Rejection { Invoke-SyntheticInstall $invalidMode Driver -Reinstall } 'Reinstall requires -Mode Update'
    }
    foreach ($bad in '1.2','01.1.1','0.1.2-beta','1.2.3.4','1.2.3+build','1.2.3 extra') {
        [IO.File]::WriteAllText($versionPath,$bad)
        Assert-Rejection { Invoke-SyntheticInstall Install Driver } 'VERSION'
    }
    [IO.File]::WriteAllText($versionPath,'0.1.0')
    [IO.File]::Copy("$pkg\Driver\VulkanDrv.dll",$driver)
    Assert-Rejection { Invoke-SyntheticInstall Install Driver } 'outside this installation'
    [IO.File]::Delete($driver)

    # A local DLL rebuild survives removal of the old driver and its menu.
    # Only a new installation without a receipt can offer to save this file.
    $prompts=[Collections.Generic.List[string]]::new()
    $approve=[Func[string,bool]]{ param($names) $prompts.Add($names); return $true }
    Invoke-SyntheticInstall Install Driver
    [IO.File]::WriteAllText($driver,'local renderer build')
    $oldDriver=$fixture::Identity($driver)
    Assert-Rejection { Invoke-SyntheticInstall Install Driver -ConfirmBackup $approve } 'modified or replaced'
    Invoke-SyntheticInstall Uninstall Driver
    $oldIni=$fixture::Identity($ini)
    Assert-Case ($prompts.Count -eq 0 -and $fixture::Identity($driver) -ceq $oldDriver -and
        ![IO.File]::Exists($menu) -and ![IO.File]::Exists($driverState) -and
        [IO.File]::ReadAllText($ini,$ansi) -ceq $original) 'Modified DLL left behind by uninstall'
    Assert-Rejection { Invoke-SyntheticInstall Install Driver } 'outside this installation'
    Assert-Rejection { Invoke-SyntheticInstall Install Driver -ConfirmBackup { return $false } } 'cancel'
    Assert-Case ($fixture::Identity($driver) -ceq $oldDriver -and $fixture::Identity($ini) -ceq $oldIni -and
        ![IO.File]::Exists($menu) -and ![IO.File]::Exists($driverState) -and
        ![IO.Directory]::GetFiles($system,'*.bak').Length -and (Test-NoResidue)) 'Cancelled recovery changes nothing'

    # Deleting the prior INI fails after both replacements and the receipt
    # have been published. Even the original file identities must be restored.
    $readonly=[IO.File]::GetAttributes($ini)
    try {
        [IO.File]::SetAttributes($ini,($readonly -bor [IO.FileAttributes]::ReadOnly))
        Assert-Rejection { Invoke-SyntheticInstall Install Driver -ConfirmBackup $approve } 'Access failed'
    } finally { [IO.File]::SetAttributes($ini,$readonly) }
    Assert-Case ($prompts.Count -eq 1 -and $fixture::Identity($driver) -ceq $oldDriver -and
        $fixture::Identity($ini) -ceq $oldIni -and ![IO.File]::Exists($menu) -and ![IO.File]::Exists($driverState) -and
        ![IO.Directory]::GetFiles($system,'*.bak').Length -and (Test-NoResidue)) 'Failed recovery restores the original DLL and INI'
    $prompts.Clear()
    $result=Invoke-SyntheticInstall Install Driver -ConfirmBackup $approve
    $savedDll=[IO.Directory]::GetFiles($system,'VulkanDrv.dll.*.bak')
    Assert-Case ($prompts.Count -eq 1 -and $prompts[0].Contains('VulkanDrv.dll') -and !$prompts[0].Contains('VulkanMenu.u') -and
        $savedDll.Length -eq 1 -and $result.Contains($savedDll[0]) -and $fixture::Identity($savedDll[0]) -ceq $oldDriver) 'Confirm and log the preserved DLL'
    Assert-Case ((Invoke-SyntheticInstall Status Driver) -ceq '0.1.0' -and [IO.File]::ReadAllText($driver) -ceq 'driver fixture' -and
        [IO.File]::ReadAllText($menu) -ceq 'menu fixture' -and [IO.File]::ReadAllText($ini,$ansi) -ceq $activated) 'Recovered driver and menu have a valid receipt'
    Invoke-SyntheticInstall Uninstall Driver
    Invoke-SyntheticInstall Install Driver
    Invoke-SyntheticInstall Uninstall Driver
    Assert-Case ($fixture::Identity($savedDll[0]) -ceq $oldDriver -and ![IO.File]::Exists($driver) -and
        ![IO.File]::Exists($menu) -and ![IO.File]::Exists($driverState) -and [IO.File]::ReadAllText($ini,$ansi) -ceq $original -and
        [IO.File]::ReadAllText($options) -ceq 'Keep Vulkan preferences.') 'Clean reinstall leaves the backup and game preferences intact'

    # Unmanaged files with identical bytes still belong to their original owner.
    [IO.File]::Copy("$pkg\Driver\VulkanDrv.dll",$driver)
    [IO.File]::Copy("$pkg\Driver\VulkanMenu.u",$menu)
    $matchingDriver=$fixture::Identity($driver)
    $matchingMenu=$fixture::Identity($menu)
    $prompts.Clear()
    $result=Invoke-SyntheticInstall Install Driver -ConfirmBackup $approve
    Assert-Case ($prompts.Count -eq 1 -and $prompts[0].Contains('VulkanDrv.dll') -and $prompts[0].Contains('VulkanMenu.u') -and
        (Invoke-SyntheticInstall Status Driver) -ceq '0.1.0') 'One confirmation covers both existing files'
    Invoke-SyntheticInstall Uninstall Driver
    $secondDll=@([IO.Directory]::GetFiles($system,'VulkanDrv.dll.*.bak') | Where-Object { $_ -cne $savedDll[0] })
    $savedMenu=[IO.Directory]::GetFiles($system,'VulkanMenu.u.*.bak')
    Assert-Case ($secondDll.Length -eq 1 -and $savedMenu.Length -eq 1 -and $result.Contains($secondDll[0]) -and
        $result.Contains($savedMenu[0]) -and $fixture::Identity($savedMenu[0]) -ceq $matchingMenu -and
        $fixture::Identity($secondDll[0]) -ceq $matchingDriver -and $fixture::Identity($savedDll[0]) -ceq $oldDriver -and
        ![IO.File]::Exists($driver) -and ![IO.File]::Exists($menu) -and (Test-NoResidue)) 'Another recovery keeps each original under a unique name'
    foreach ($backup in $savedDll[0],$secondDll[0],$savedMenu[0]) { [IO.File]::Delete($backup) }

    Invoke-SyntheticInstall Install Driver
    # Simulate the game's read handles and exclusive INI access. Status
    # should never ask for write/delete access or try to read the live INI.
    $readers=[Collections.Generic.List[IDisposable]]::new()
    try {
        foreach ($asset in $driver,$menu,$driverState) {
            $readers.Add([IO.File]::Open($asset,'Open','Read','Read'))
        }
        $readers.Add([IO.File]::Open($ini,'Open','ReadWrite','None'))
        Assert-Case ((Invoke-SyntheticInstall Status Driver 1) -ceq '0.1.0') 'Read-only status while game running'
    } finally { foreach ($reader in $readers) { $reader.Dispose() } }
    [IO.File]::WriteAllText($ini,$vulkan,$ansi)
    Set-LegacyReceipt
    [IO.File]::Delete($versionPath)
    Assert-Case ((Invoke-SyntheticInstall Status Driver 1) -ceq 'LEGACY') 'No package needed for status'
    [IO.File]::WriteAllText($versionPath,'0.0.9')
    Assert-Rejection { Invoke-SyntheticInstall Update Driver } '0.1.0 or later'
    [IO.File]::WriteAllText($versionPath,'0.1.0')
    [IO.File]::WriteAllText("$pkg\Driver\VulkanDrv.dll",'new driver')
    [IO.File]::WriteAllText("$pkg\Driver\VulkanMenu.u",'new menu')
    Assert-Rejection { Invoke-SyntheticInstall Update Driver -Reinstall } 'exactly the installed release'
    Assert-Rejection { Invoke-SyntheticInstall Install Driver } 'Use Update'
    [IO.File]::WriteAllText($driver,'user change')
    Assert-Rejection { Invoke-SyntheticInstall Status Driver 1 } 'modified or replaced'
    Assert-Rejection { Invoke-SyntheticInstall Update Driver } 'modified or replaced'
    [IO.File]::WriteAllText($driver,'driver fixture')
    [IO.File]::Move($menu,"$system\saved.u")
    Assert-Rejection { Invoke-SyntheticInstall Update Driver } 'Missing installed driver file'
    [IO.File]::Copy("$system\saved.u",$menu)
    Assert-Rejection { Invoke-SyntheticInstall Update Driver } 'modified or replaced'
    [IO.File]::Delete($menu)
    [IO.File]::Move("$system\saved.u",$menu)
    $legacyHash=(Get-FileHash -LiteralPath $driverState).Hash
    Assert-Rejection { Invoke-SyntheticInstall Update Driver 3 } 'UnrealEd'
    $readonly=[IO.File]::GetAttributes($menu)
    try {
        [IO.File]::SetAttributes($menu,($readonly -bor [IO.FileAttributes]::ReadOnly))
        Assert-Rejection { Invoke-SyntheticInstall Update Driver } 'Access failed'
    } finally { [IO.File]::SetAttributes($menu,$readonly) }
    Assert-Case ((Invoke-SyntheticInstall Status Driver) -ceq 'LEGACY' -and
        (Get-FileHash -LiteralPath $driverState).Hash -ceq $legacyHash -and
        [IO.File]::ReadAllText($ini,$ansi) -ceq $vulkan -and (Test-NoResidue)) 'Recover both files and receipt on failed update'
    Invoke-SyntheticInstall Update Driver
    Assert-Case ((Invoke-SyntheticInstall Status Driver 1) -ceq '0.1.0' -and
        [IO.File]::ReadAllText($driver) -ceq 'new driver' -and [IO.File]::ReadAllText($menu) -ceq 'new menu' -and
        [IO.File]::ReadAllText($ini,$ansi) -ceq $vulkan) 'Legacy upgrade replaces owned binaries and preserves the active renderer'
    Assert-Rejection { Invoke-SyntheticInstall Update Driver } 'newer release'

    # Explicit, same-release rebuild. Reject unowned changes and preserve
    # both the current renderer and the original classes in the receipt.
    $iniHash=(Get-FileHash -LiteralPath $ini).Hash
    $optionsHash=(Get-FileHash -LiteralPath $options).Hash
    $receiptHash=(Get-FileHash -LiteralPath $driverState).Hash
    [IO.File]::WriteAllText("$pkg\Driver\VulkanDrv.dll",'rebuilt driver')
    [IO.File]::WriteAllText($driver,'user change')
    Assert-Rejection { Invoke-SyntheticInstall Update Driver -Reinstall } 'modified or replaced'
    [IO.File]::WriteAllText($driver,'new driver')
    Assert-Rejection { Invoke-SyntheticInstall Update Driver 3 -Reinstall } 'UnrealEd'
    $readonly=[IO.File]::GetAttributes($menu)
    try {
        [IO.File]::SetAttributes($menu,($readonly -bor [IO.FileAttributes]::ReadOnly))
        Assert-Rejection { Invoke-SyntheticInstall Update Driver -Reinstall } 'Access failed'
    } finally { [IO.File]::SetAttributes($menu,$readonly) }
    Assert-Case ((Get-FileHash -LiteralPath $driverState).Hash -ceq $receiptHash -and
        [IO.File]::ReadAllText($driver) -ceq 'new driver' -and (Test-NoResidue)) 'Reinstall rolls back both assets and receipt'
    $locked=[IO.File]::Open($ini,'Open','ReadWrite','None')
    try { Invoke-SyntheticInstall Update Driver -Reinstall }
    finally { $locked.Dispose() }
    Assert-Case ((Invoke-SyntheticInstall Status Driver) -ceq '0.1.0' -and
        [IO.File]::ReadAllText($driver) -ceq 'rebuilt driver' -and [IO.File]::ReadAllText($menu) -ceq 'new menu' -and
        (Get-FileHash -LiteralPath $driverState).Hash -cne $receiptHash -and
        (Get-FileHash -LiteralPath $ini).Hash -ceq $iniHash -and
        (Get-FileHash -LiteralPath $options).Hash -ceq $optionsHash) 'Same-release reinstall without accessing the INI'
    [IO.File]::WriteAllText("$pkg\Driver\VulkanDrv.dll",'new driver')
    Assert-Rejection { Invoke-SyntheticInstall Update Driver } 'newer release'
    Invoke-SyntheticInstall Update Driver -Reinstall
    Assert-Case ((Invoke-SyntheticInstall Status Driver) -ceq '0.1.0' -and [IO.File]::ReadAllText($driver) -ceq 'new driver' -and
        (Get-FileHash -LiteralPath $ini).Hash -ceq $iniHash -and (Test-NoResidue)) 'Restore same-release driver with a fresh receipt'
    [IO.File]::WriteAllText($versionPath,'0.0.9')
    Assert-Rejection { Invoke-SyntheticInstall Update Driver -Reinstall } 'exactly the installed release'
    Assert-Rejection { Invoke-SyntheticInstall Install Driver } 'same version'
    Assert-Rejection { Invoke-SyntheticInstall Update Driver } 'newer release'
    $oldRelease=[IO.File]::ReadAllBytes($driverState)
    [IO.File]::WriteAllText($versionPath,'0.2.0')
    Assert-Rejection { Invoke-SyntheticInstall Update Driver -Reinstall } 'exactly the installed release'
    Invoke-SyntheticInstall Update Driver
    $currentRelease=[IO.File]::ReadAllBytes($driverState)
    [IO.File]::WriteAllBytes($driverState,$oldRelease)
    Assert-Rejection { Invoke-SyntheticInstall Status Driver 1 } 'modified or replaced'
    Assert-Rejection { Invoke-SyntheticInstall Update Driver } 'modified or replaced'
    [IO.File]::WriteAllBytes($driverState,$currentRelease)
    [IO.File]::WriteAllText($versionPath,"0.10.0`r`n",[Text.UTF8Encoding]::new($true))
    Invoke-SyntheticInstall Update Driver
    Assert-Case ((Invoke-SyntheticInstall Status Driver 1) -ceq '0.10.0') 'Compare numeric release components'
    [IO.File]::WriteAllText($versionPath,'0.9.9')
    Assert-Rejection { Invoke-SyntheticInstall Update Driver } 'newer release'
    $versioned=[IO.File]::ReadAllBytes($driverState)
    [IO.File]::WriteAllText($driverState,'Version=9.9.9')
    Assert-Rejection { Invoke-SyntheticInstall Status Driver 1 } 'installation receipt'
    Assert-Rejection { Invoke-SyntheticInstall Update Driver } 'installation receipt'
    [IO.File]::WriteAllBytes($driverState,$versioned)
    [IO.File]::Delete($versionPath)
    Invoke-SyntheticInstall Uninstall Driver
    Assert-Case ((Invoke-SyntheticInstall Status Driver 1) -ceq 'NONE' -and
        [IO.File]::ReadAllText($ini,$ansi) -ceq $original -and
        ![IO.File]::Exists($driver) -and ![IO.File]::Exists($menu) -and (Test-NoResidue)) 'Entire upgrade chain keeps the original controller and renderer'
    [IO.File]::WriteAllText($versionPath,'0.1.0')
    [IO.File]::WriteAllText("$pkg\Driver\VulkanDrv.dll",'driver fixture')
    [IO.File]::WriteAllText("$pkg\Driver\VulkanMenu.u",'menu fixture')
    Assert-Rejection { Invoke-SyntheticInstall Install Driver 3 } 'UnrealEd'
    Assert-Case (![IO.File]::Exists($menu) -and ![IO.File]::Exists($driver) -and ![IO.File]::Exists($driverState) -and
        [IO.File]::ReadAllText($ini,$ansi) -ceq $original -and (Test-NoResidue)) 'Abort before menu activation'
    Invoke-SyntheticInstall Install Driver
    Assert-Case ([IO.File]::ReadAllText($ini,$ansi) -ceq $activated -and
        [IO.File]::ReadAllText($driver) -ceq 'driver fixture' -and [IO.File]::ReadAllText($menu) -ceq 'menu fixture') 'Driver and menu without changing renderer'
    $savedDriverHash=(Get-FileHash -LiteralPath $driverState).Hash
    [IO.File]::WriteAllText($ini,$vulkan.Replace('CustomValue=17','CustomValue=42'),$ansi)
    Invoke-SyntheticInstall Install Driver
    Assert-Case ($savedDriverHash -ceq (Get-FileHash -LiteralPath $driverState).Hash) 'Repeated install preserves original settings'
    [IO.File]::Delete($menu)
    [IO.File]::WriteAllText("$pkg\Driver\VulkanMenu.u",'different same-version build')
    Assert-Rejection { Invoke-SyntheticInstall Install Driver } 'original package files'
    [IO.File]::WriteAllText("$pkg\Driver\VulkanMenu.u",'menu fixture')
    Invoke-SyntheticInstall Install Driver
    Assert-Case ([IO.File]::ReadAllText($menu) -ceq 'menu fixture') 'Repair menu with Vulkan active'
    $readonly=[IO.File]::GetAttributes($menu)
    try {
        [IO.File]::SetAttributes($menu,($readonly -bor [IO.FileAttributes]::ReadOnly))
        Assert-Rejection { Invoke-SyntheticInstall Uninstall Driver } 'Access failed'
    } finally { [IO.File]::SetAttributes($menu,$readonly) }
    Assert-Case ([IO.File]::ReadAllText($ini,$ansi) -ceq $vulkan.Replace('CustomValue=17','CustomValue=42') -and
        [IO.File]::Exists($driver) -and [IO.File]::Exists($driverState) -and (Test-NoResidue)) 'INI and driver rolled back on failure'
    [IO.File]::WriteAllText($core,'dummy after game update')
    Invoke-SyntheticInstall Uninstall Driver
    Assert-Case ([IO.File]::ReadAllText($ini,$ansi) -ceq $original.Replace('CustomValue=17','CustomValue=42') -and
        ![IO.File]::Exists($driver) -and ![IO.File]::Exists($menu) -and ![IO.File]::Exists($driverState)) 'Restore only owned settings after a game update'
    [IO.File]::WriteAllText($core,'dummy Core')
    [IO.File]::WriteAllText($ini,$original,$ansi)
    Invoke-SyntheticInstall Install Driver
    Set-LegacyReceipt
    Invoke-SyntheticInstall Uninstall Driver
    Assert-Case ([IO.File]::ReadAllText($ini,$ansi) -ceq $original -and
        (Invoke-SyntheticInstall Status Driver) -ceq 'NONE') 'Uninstall legacy receipt without migration'
    foreach ($encoding in [Text.Encoding]::Unicode,[Text.Encoding]::BigEndianUnicode,[Text.Encoding]::UTF8,$ansi) {
        [IO.File]::WriteAllText($ini,$original,$encoding)
        $before=(Get-FileHash -LiteralPath $ini).Hash
        Invoke-SyntheticInstall Install Driver
        Invoke-SyntheticInstall Uninstall Driver
        Assert-Case ((Get-FileHash -LiteralPath $ini).Hash -ceq $before) "Byte-exact INI $($encoding.WebName)"
    }
    $mixed=$original.Replace('GUIController','guiController').Replace('Engine.Engine','ENGINE.engine').Replace("`r`n","`n")
    $utf8=[Text.UTF8Encoding]::new($false)
    [IO.File]::WriteAllText($ini,$mixed,$utf8)
    $before=(Get-FileHash -LiteralPath $ini).Hash
    Invoke-SyntheticInstall Install Driver
    Assert-Case ([IO.File]::ReadAllText($ini,$utf8) -ceq $mixed.Replace('Other.MyGui','VulkanMenu.MenuController')) 'Mixed-case INI keys with bare LF'
    Invoke-SyntheticInstall Uninstall Driver
    Assert-Case ((Get-FileHash -LiteralPath $ini).Hash -ceq $before) 'Byte-exact UTF-8 without BOM'
    [IO.File]::WriteAllText($ini,$original,$ansi)
    Invoke-SyntheticInstall Install Driver
    $foreign=$activated.Replace('AntiDrv.AntiRenderDevice','Other.MyRenderer').Replace('VulkanMenu.MenuController','Other.NewMenu')
    [IO.File]::WriteAllText($ini,$foreign,$ansi)
    [IO.File]::WriteAllText($menu,'new foreign menu')
    Invoke-SyntheticInstall Uninstall Driver
    Assert-Case ([IO.File]::ReadAllText($ini,$ansi) -ceq $foreign -and [IO.File]::ReadAllText($menu) -ceq 'new foreign menu' -and
        ![IO.File]::Exists($driver) -and [IO.File]::ReadAllText($options) -ceq 'Keep Vulkan preferences.') 'Preserve foreign renderer, menu and options'
    foreach ($item in $core,$engine,$menu,$options) { [IO.File]::Delete($item) }
    [IO.File]::WriteAllText($ini,'Keep this intact.')

    Assert-Case ([IO.Directory]::GetFiles($system).Length -eq 3 -and (Test-NoResidue) -and
        [IO.File]::ReadAllText("$system\UT2004.ini") -ceq 'Keep this intact.' -and
        [IO.File]::ReadAllText("$system\d3d11.dll") -ceq 'Keep the existing renderer.') 'No additional changes'
    Write-Output "$($checks.Count) installer checks passed."
} finally {
    Remove-SyntheticDirectory $sandbox
}
