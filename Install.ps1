# SPDX-License-Identifier: MPL-2.0
# Vulkan for UT2K4 by Hamm Software | https://www.hamm-software.com
# Windows PowerShell 5.1. Install only the explicitly selected, game-local assets.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('Install','Uninstall','Update','Status')][string]$Mode,
    [Parameter(Mandatory)][ValidateSet('Lab','DLSS','Driver')][string]$Component,
    [Parameter(Mandatory)][string]$Game,
    [switch]$Reinstall
)
$ErrorActionPreference='Stop'
[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false)

function Assert-GameClosed {
    if (Get-Process -Name UT2004*,UnrealEd* -ErrorAction SilentlyContinue) {
        throw 'Close UT2004 and UnrealEd before changing installed files.'
    }
}
if ($Component -ne 'Driver' -and $Mode -in 'Update','Status') {
    throw 'Update and Status are available for Driver only.'
}
if ($Reinstall -and ($Mode -ne 'Update' -or $Component -ne 'Driver')) {
    throw 'Reinstall requires -Mode Update -Component Driver.'
}
if ($Mode -ne 'Status') { Assert-GameClosed }

# Keep directory and file handles open for the entire transaction. Check link
# count, identity and content on the very handle used for deletion or rename.
# No path-based overwrite, recursive removal or list of paths from a manifest.
if (-not ('UTLocalInstall.Lease' -as [type])) {
Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using Microsoft.Win32.SafeHandles;

namespace UTLocalInstall {
    public sealed class Lease : IDisposable {
        const uint Read=0x80000000, Write=0x40000000, Delete=0x10000;
        const uint BackupSemantics=0x02000000, OpenReparsePoint=0x00200000;
        [StructLayout(LayoutKind.Sequential)] struct Info {
            public uint Attributes;
            public uint CreatedLow, CreatedHigh, AccessLow, AccessHigh, LastLow, LastHigh;
            public uint Volume, SizeHigh, SizeLow, Links, IndexHigh, IndexLow;
        }
        [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)]
        static extern SafeFileHandle CreateFileW(string name,uint access,uint share,
            IntPtr sec,uint disposition,uint flags,IntPtr template);
        [DllImport("kernel32.dll",SetLastError=true)]
        static extern bool GetFileInformationByHandle(SafeFileHandle h,out Info info);
        [DllImport("kernel32.dll",SetLastError=true)]
        static extern bool SetFileInformationByHandle(SafeFileHandle h,int kind,IntPtr data,uint size);

        SafeFileHandle handle;
        FileStream stream;
        bool directory;
        public string Name { get; private set; }
        public string Id { get; private set; }
        public bool ReadOnly { get; private set; }
        public long Length { get { return stream.Length; } }
        private Lease() {}
        static Exception Failure(string name) {
            var code=Marshal.GetLastWin32Error();
            return new IOException("Access failed (Windows error "+code+"). Check the path, permissions and file locks. "+name);
        }
        public void Check() {
            Info i;
            if(!GetFileInformationByHandle(handle,out i))throw Failure(Name);
            if((i.Attributes&0x400)!=0 || ((i.Attributes&0x10)!=0)!=directory ||
               (!directory && i.Links!=1) || (i.IndexHigh==0 && i.IndexLow==0))
                throw new IOException("Link or unsupported file type. "+Name);
            Id=i.Volume.ToString("X8")+i.IndexHigh.ToString("X8")+i.IndexLow.ToString("X8");
            ReadOnly=(i.Attributes&1)!=0;
        }
        static Lease Open(string name,bool dir,bool optional,bool create,bool mayDelete) {
            uint access=dir?0x81u:(Read|(create?Write:0)|(mayDelete?Delete:0));
            var h=CreateFileW(name,access,dir?3u:(create?0u:1u),IntPtr.Zero,create?1u:3u,
                OpenReparsePoint|(dir?BackupSemantics:0),IntPtr.Zero);
            if(h.IsInvalid) {
                if(optional && Marshal.GetLastWin32Error()==2)return null;
                throw Failure(name);
            }
            var lease=new Lease{handle=h,Name=name,directory=dir};
            try {
                lease.Check();
                if(!dir)lease.stream=new FileStream(h,create?FileAccess.ReadWrite:FileAccess.Read);
                return lease;
            } catch {
                if(create)try{lease.Disposition(true);}catch{}
                h.Dispose();throw;
            }
        }
        public static Lease Directory(string name){return Open(name,true,false,false,false);}
        public static Lease Existing(string name,bool optional,bool deletable){
            return Open(name,false,optional,false,deletable);
        }
        public static string Temporary(string target){
            return Path.Combine(Path.GetDirectoryName(target),".ut-"+Guid.NewGuid().ToString("N")+".tmp");
        }
        public static Lease Stage(string target){return Open(Temporary(target),false,false,true,true);}
        public string Sha() {
            stream.Position=0;
            using(var sha=SHA256.Create())return BitConverter.ToString(sha.ComputeHash(stream)).Replace("-","");
        }
        public byte[] ReadState(){
            if(stream.Length==0 || stream.Length>4096)throw new IOException("Invalid installation receipt.");
            return ReadBytes();
        }
        public byte[] ReadIni(){
            if(stream.Length<3 || stream.Length>8388608)throw new IOException("Invalid UT2004.ini.");
            return ReadBytes();
        }
        private byte[] ReadBytes(){
            stream.Position=0;
            using(var ms=new MemoryStream()){stream.CopyTo(ms);return ms.ToArray();}
        }
        public void WriteState(byte[] data){stream.Write(data,0,data.Length);stream.Flush(true);}
        public void CopyFrom(Lease source){source.stream.Position=0;source.stream.CopyTo(stream);stream.Flush(true);}
        public void Move(string destination) {
            Check();
            // FILE_RENAME_INFO, ReplaceIfExists=FALSE and RootDirectory=NULL.
            var name=Encoding.Unicode.GetBytes(destination);
            int lengthOffset=2*IntPtr.Size;
            var bytes=new byte[lengthOffset+4+name.Length+4];
            Buffer.BlockCopy(BitConverter.GetBytes(name.Length),0,bytes,lengthOffset,4);
            Buffer.BlockCopy(name,0,bytes,lengthOffset+4,name.Length);
            var p=Marshal.AllocHGlobal(bytes.Length);
            try {
                Marshal.Copy(bytes,0,p,bytes.Length);
                if(!SetFileInformationByHandle(handle,3,p,(uint)bytes.Length))throw Failure(destination);
                Name=destination;
            } finally {Marshal.FreeHGlobal(p);}
        }
        public void Disposition(bool delete) {
            if(delete)Check();
            var p=Marshal.AllocHGlobal(4);
            try {
                Marshal.WriteInt32(p,delete?1:0);
                if(!SetFileInformationByHandle(handle,4,p,4))throw Failure(Name);
            } finally {Marshal.FreeHGlobal(p);}
        }
        public void Dispose(){
            if(stream!=null)stream.Dispose();
            handle.Dispose();
        }
    }
}
'@
}
Add-Type -AssemblyName System.Security

function Get-LocalFolder([string]$Path) {
    $Path=$Path.Replace('/','\')
    if ($Path -notmatch '^[A-Za-z]:\\' -or $Path.Substring(2) -match '[:*?"<>|\x00-\x1f]|[. ](?:\\|$)') {
        throw 'Select an absolute local path without directory traversal.'
    }
    $full=[IO.Path]::GetFullPath($Path).TrimEnd('\')
    if ($full.Length -le 3) { throw 'Select an installation folder below the drive root.' }
    return $full
}
$leases=[Collections.Generic.List[IDisposable]]::new()
$directories=@{}
function Lock-InstallFolder([string]$Path) {
    $dir=[IO.Path]::GetPathRoot($Path)
    foreach ($part in $Path.Substring($dir.Length).Split('\')) {
        $dir=[IO.Path]::Combine($dir,$part)
        if (!$directories.ContainsKey($dir)) {
            $lease=[UTLocalInstall.Lease]::Directory($dir)
            $leases.Add($lease)
            $directories[$dir]=$lease
        }
    }
    return $directories[$dir].Id
}
function Open-InstallFile([string]$Path,[bool]$Optional=$false,[bool]$Delete=$false) {
    $item=[UTLocalInstall.Lease]::Existing($Path,$Optional,$Delete)
    if ($null -ne $item) { $leases.Add($item) }
    return $item
}
function Assert-Asset($File,[string]$Hash) {
    if ($File.Length -eq 0) { throw "Empty package file. $($File.Name)" }
    if ($Component -ne 'DLSS') { return }
    if ([IO.Path]::GetExtension($File.Name) -eq '.dll') {
        $expected=if ([IO.Path]::GetFileName($File.Name) -eq 'nvngx_dlssg.dll') {
            '8D59D49B36410DD6B62FEF2503A5871D347415BD85D943FA0848563A95DD50C7'
        } else {
            'D00B5B0AB29C3CA101B70C3A5ECB3A01B7EF33766A3383A28A18623083E6123E'
        }
        if ($Hash -cne $expected) {
            throw 'DLSS library checksum does not match the approved release.'
        }
        $signature=Get-AuthenticodeSignature -LiteralPath $File.Name
        if ($signature.Status -ne 'Valid' -or
            $signature.SignerCertificate.Thumbprint -ne '7B7B0B6697AFB438CF6F65A155F00E86676FB186' -or
            $signature.SignerCertificate.GetNameInfo('SimpleName',$false) -ne 'NVIDIA Corporation') {
            throw 'Could not verify the DLSS library publisher signature.'
        }
    } elseif ($Hash -cne 'D4216E39EBEF5F9B50A6712EBB37BEEB5379862A67733A9999C651F21592AAF0') {
        throw 'DLSS license checksum mismatch.'
    }
}

# Pin the native ABI to the target Win64 v3374 build.
# Uninstallation also works after a game update.
function Assert-DriverVersion([string]$System) {
    $core=Open-InstallFile "$System\Core.dll"
    $engine=Open-InstallFile "$System\Engine.dll"
    if ($core.Sha() -cne 'EB4EF5B451DA7DB3E4AC7F8242966578F481B98D8453E60768182B9AC54FAC88' -or
        $engine.Sha() -cne '1047054715E4429EFEF116C0FCD2D05CE9E523CB4A458F540BE4642D39238369') {
        throw 'This experimental driver requires UT2004 3374 Win64 (185bad7f).'
    }
}

# Keep the original encoding, BOM, newlines, comments and spacing. A Latin-1
# round trip preserves every byte in ANSI and UTF-8 files. Class names are ASCII.
$className='[A-Za-z0-9_-]{1,128}\.[A-Za-z0-9_-]{1,128}'
function Get-DriverIniChange($File,[hashtable]$Saved) {
    $raw=$File.ReadIni()
    $encoding=[Text.Encoding]::GetEncoding(28591)
    $start=0
    if (($raw[0] -eq 255 -and $raw[1] -eq 254) -or ($raw[0] -eq 254 -and $raw[1] -eq 255)) {
        $encoding=[Text.UnicodeEncoding]::new(($raw[0] -eq 254),$true,$true)
        $start=2
    } elseif ($raw[0] -eq 239 -and $raw[1] -eq 187 -and $raw[2] -eq 191) { $start=3 }
    $text=$encoding.GetString($raw,$start,$raw.Length-$start)
    $lines=[regex]::Split($text,'(\r\n|\r|\n)')
    $inEngine=$false
    $sections=0
    $keys=@{}
    for ($i=0;$i -lt $lines.Length;$i+=2) {
        $line=$lines[$i]
        if ($line -match '^\s*\[') {
            $inEngine=$line -match '^\s*\[Engine\.Engine\]\s*(?:;.*)?$'
            if ($inEngine) { $sections++ }
        } elseif ($inEngine -and $line -match '^\s*(GUIController|RenderDevice)\s*=') {
            $key=$Matches[1]
            if ($keys.ContainsKey($key) -or $line -notmatch ('^(\s*\w+\s*=\s*("?))(' + $className + ')(\2\s*(?:;.*)?)$')) {
                throw "Invalid or duplicate setting in UT2004.ini [Engine.Engine] $key."
            }
            $keys[$key]=@{Index=$i; Prefix=$Matches[1]; Value=$Matches[3]; Suffix=$Matches[4]}
        }
    }
    if ($sections -ne 1 -or $keys.Count -ne 2) {
        throw 'UT2004.ini requires exactly one [Engine.Engine] section with GUIController and RenderDevice.'
    }
    $target=@{GUIController='VulkanMenu.MenuController'; RenderDevice='VulkanDrv.VulkanRenderDevice'}
    if (!$Saved.Count) {
        foreach ($key in $target.Keys) {
            if ($keys[$key].Value -eq $target[$key]) {
                throw "UT2004.ini already refers to Vulkan. The original $key value is unknown."
            }
            $Saved[$key]=$keys[$key].Value
        }
    }
    $changed=$false
    foreach ($key in $target.Keys) {
        $entry=$keys[$key]
        if ($Mode -eq 'Install') {
            if ($key -eq 'RenderDevice' -or $entry.Value -eq $target[$key]) { continue }
            if ($entry.Value -ne $Saved[$key]) { throw 'A different GUIController is active. It will remain unchanged.' }
            $value=$target[$key]
        } else {
            if ($entry.Value -ne $target[$key]) { continue }
            $value=$Saved[$key]
        }
        $lines[$entry.Index]=$entry.Prefix+$value+$entry.Suffix
        $changed=$true
    }
    if ($changed) {
        $body=$encoding.GetBytes(($lines -join ''))
        $result=[byte[]]::new($start+$body.Length)
        [Array]::Copy($raw,$result,$start)
        [Array]::Copy($body,0,$result,$start,$body.Length)
        return ,$result
    }
}

# VERSION may use UTF-8 with an optional BOM and a final line break. Only
# canonical three-part stable releases are accepted. Compare numbers, not text.
function ConvertTo-Release([string]$Text) {
    if ($Text -cnotmatch '\A(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\z') {
        throw 'Invalid VERSION. Expected a release version such as 0.1.0.'
    }
    try { return [version]::Parse($Text) } catch { throw 'VERSION component out of range.' }
}
function Read-PackageRelease([string]$PackageRoot) {
    $file=Open-InstallFile "$PackageRoot\VERSION"
    if ($file.Length -lt 5 -or $file.Length -gt 64) { throw 'Invalid VERSION length.' }
    $text=[Text.Encoding]::UTF8.GetString($file.ReadState())
    $text=$text -creplace '\A\uFEFF','' -creplace '\r?\n\z',''
    return ConvertTo-Release $text
}

# DPAPI authenticates the ownership record for this Windows account. Bind it
# to this component and installation. Payload entries contain slot IDs, file
# identities and digests. Driver receipts also save the original class names
# and an optional release version. Destinations always come from this table.
$assets=@(
    if ($Component -eq 'Lab') {
        $Component='Lab'
        # Never reinterpret a previously signed slot as a different path.
        # Slots 0 and 3 are retired on upgrade and still support uninstall.
        @{Dir='Maps';     File='DM-HammLab.ut2'; Legacy=$true}
        @{Dir='Textures'; File='HammLabMaterials.utx'}
        @{Dir='System';   File='HammRoute.u'}
        @{Dir='System';   File='DM-HammLab.ucl'; Legacy=$true; Cache=$true}
        @{Dir='Maps';     File='DM-VulkanLab.ut2'}
        # UE2 also creates this cache itself. Never replace or adopt a pre-existing copy.
        @{Dir='System';   File='DM-VulkanLab.ucl'; Optional=$true; Cache=$true}
    } elseif ($Component -eq 'Driver') {
        $Component='Driver'
        @{Dir='System'; File='VulkanDrv.dll'}
        @{Dir='System'; File='VulkanMenu.u'}
    } else {
        $Component='DLSS'
        @{Dir='System'; File='nvngx_dlss.dll'}
        @{Dir='System'; File='NVIDIA-DLSS-LICENSE.txt'; Source='LICENSE.txt'; Optional=$true}
        @{Dir='System'; File='nvngx_dlssg.dll'}
    }
)
$pending=[Collections.Generic.List[object]]::new()
$removed=[Collections.Generic.List[object]]::new()
$savedIni=@{}
$iniBytes=$null
$installedVersion=$null
$committed=$false
try {
    $gamePath=Get-LocalFolder $Game
    $package=Get-LocalFolder $PSScriptRoot
    if (($gamePath+'\').StartsWith($package+'\',[StringComparison]::OrdinalIgnoreCase) -or
        ($package+'\').StartsWith($gamePath+'\',[StringComparison]::OrdinalIgnoreCase)) {
        throw 'Keep the portable package and game in separate folders.'
    }
    $gameId=Lock-InstallFolder $gamePath
    $systemId=Lock-InstallFolder "$gamePath\System"
    $exe=Open-InstallFile "$gamePath\System\UT2004.exe"
    if ($exe.Length -eq 0) { throw 'Select the game folder containing System\UT2004.exe.' }
    $oldPath="$gamePath\System\.ut2004-option-$Component.dat"
    $old=Open-InstallFile $oldPath $true ($Mode -ne 'Status')
    if ($Mode -eq 'Status' -and !$old) { Write-Output 'NONE'; return }
    if ($Mode -eq 'Update' -and !$old) { throw 'No driver installation receipt. Install the driver first.' }
    if ($Mode -eq 'Uninstall' -and !$old) {
        Write-Output 'No files managed by this installer.'
        return
    }
    $entropy=[Text.Encoding]::UTF8.GetBytes("UTLocalInstall-v1|$Component|$gameId|$systemId")
    $ownership=@{}
    if ($old) {
        try {
            $bytes=[Security.Cryptography.ProtectedData]::Unprotect($old.ReadState(),$entropy,'CurrentUser')
            foreach ($entry in ([Text.Encoding]::ASCII.GetString($bytes)).Split(';')) {
                if ($Component -eq 'Driver' -and $entry -cmatch '\AVersion=(.*)\z') {
                    if ($installedVersion) { throw 'Duplicate' }
                    $installedVersion=ConvertTo-Release $Matches[1]
                    continue
                }
                if ($Component -eq 'Driver' -and $entry -cmatch ('\A(GUIController|RenderDevice)=('+$className+')\z')) {
                    if ($savedIni.ContainsKey($Matches[1])) { throw 'Duplicate' }
                    $savedIni[$Matches[1]]=$Matches[2]
                    continue
                }
                if ($entry -cnotmatch '\A([0-5])=([A-F0-9]{24}/[A-F0-9]{64})\z') { throw 'Format' }
                $idx=[int]$Matches[1]
                if ($idx -ge $assets.Length -or $ownership.ContainsKey($idx)) { throw 'Index' }
                $ownership[$idx]=$Matches[2]
            }
            if ($Component -eq 'Driver' -and $savedIni.Count -ne 2) { throw 'INI' }
            if ($Component -eq 'Lab' -and ($ownership.ContainsKey(0) -or $ownership.ContainsKey(3)) -and
                ($ownership.ContainsKey(4) -or $ownership.ContainsKey(5))) { throw 'Mixed Lab layouts' }
        } catch {
            throw 'Invalid installation receipt or wrong Windows account or game folder. No files were changed.'
        }
    }
    # Status does not depend on a package, an unlocked INI or a particular
    # game build. Verify both file IDs and hashes, including legacy receipts.
    if ($Mode -in 'Status','Update' -and $ownership.Count -ne $assets.Length) {
        throw 'Incomplete driver ownership. A complete installation receipt is required.'
    }
    if ($Mode -eq 'Status') {
        for ($i=0;$i -lt $assets.Length;$i++) {
            $dest="$gamePath\System\$($assets[$i].File)"
            $current=Open-InstallFile $dest $true
            if (!$current -or $ownership[$i] -cne "$($current.Id)/$($current.Sha())") {
                throw "Driver file missing, modified or replaced. $dest"
            }
        }
        if ($installedVersion) { Write-Output $installedVersion.ToString() } else { Write-Output 'LEGACY' }
        return
    }

    $writePlan=[Collections.Generic.List[object]]::new()
    $deletePlan=[Collections.Generic.List[object]]::new()
    $upgradeLab=$Mode -eq 'Install' -and $Component -eq 'Lab' -and
        ($ownership.ContainsKey(0) -or $ownership.ContainsKey(3))
    $preserved=0
    if ($Mode -in 'Install','Update') {
        $packageId=Lock-InstallFolder $package
        $assetId=Lock-InstallFolder "$package\$Component"
        if ($gameId -eq $packageId -or $gameId -eq $assetId) { throw 'Use separate game and package folders.' }
        if ($Component -eq 'Driver') {
            Assert-DriverVersion "$gamePath\System"
            $release=Read-PackageRelease $package
            # An explicit same-release reinstall shares the update transaction,
            # including both file identity checks and preservation of the live INI.
            if ($Reinstall) {
                if (!$installedVersion -or $release -ne $installedVersion) {
                    throw 'Reinstall requires exactly the installed release version.'
                }
            } elseif ($Mode -eq 'Update') {
                if ($installedVersion -and $release -le $installedVersion) {
                    throw "Update requires a newer release than $installedVersion."
                }
                if (!$installedVersion -and $release -lt [version]'0.1.0') {
                    throw 'Legacy driver updates require version 0.1.0 or later.'
                }
            } elseif ($old -and (!$installedVersion -or $release -ne $installedVersion)) {
                throw 'Install can only repair the same version. Use Update for a newer release.'
            }
        }
    }
    # Updates keep both the current INI and the two original class names in
    # the receipt intact, even if a different menu or renderer is now active.
    if ($Component -eq 'Driver' -and $Mode -ne 'Update') {
        $iniPath="$gamePath\System\UT2004.ini"
        $ini=Open-InstallFile $iniPath ($Mode -eq 'Uninstall') $true
        if ($ini) { $iniBytes=Get-DriverIniChange $ini $savedIni }
    }
    # Preflight every asset before creating even a temporary file.
    for ($i=0;$i -lt $assets.Length;$i++) {
        $a=$assets[$i]
        $owned=$ownership.ContainsKey($i)
        if (($Mode -eq 'Uninstall' -or $a.Legacy) -and !$owned) { continue }
        $folder="$gamePath\$($a.Dir)"
        $folderId=Lock-InstallFolder $folder
        if ($Mode -ne 'Uninstall' -and $folderId -in $packageId,$assetId) { throw 'Use separate game and package folders.' }
        $dest="$folder\$($a.File)"
        # The route contains a map-name check. Upgrade shared files only
        # during migration and only after checking their original ID and hash.
        # A refreshed test map keeps the same name. Only replace the managed
        # UT2 after verifying its original receipt and bytes below.
        $replaceLab=$owned -and (($upgradeLab -and $i -in 1,2) -or
            ($Component -eq 'Lab' -and $Mode -eq 'Install' -and $i -eq 4))
        try { $current=Open-InstallFile $dest $true ($Mode -in 'Uninstall','Update' -or $a.Legacy -or $replaceLab) }
        catch [IO.IOException] {
            if (!$a.Cache -or ($a.Legacy -and $upgradeLab)) { throw }
            # A locked cache or a link is always left to its owner.
            $preserved++
            continue
        }
        if ($a.Cache -and $current -and (($Mode -eq 'Install' -and !$a.Legacy) -or
            ($Mode -eq 'Uninstall' -and $current.ReadOnly))) {
            $preserved++
            continue
        }
        if ($Mode -eq 'Update' -and !$current) { throw "Missing installed driver file. $dest" }
        if ($Component -eq 'Driver' -and !$owned -and $current) {
            throw "Driver file exists outside this installation. $dest"
        }
        if ($current) {
            $hash=$current.Sha()
            $same=$owned -and $ownership[$i] -ceq "$($current.Id)/$hash"
            if ($Mode -eq 'Uninstall') {
                if ($same) { $deletePlan.Add($current) } else { $preserved++ }
                continue
            }
            if ($owned -and !$same) {
                throw "Installed file was modified or replaced and will be preserved. $dest"
            }
            if ($a.Legacy) { $deletePlan.Add($current); continue }
        } elseif ($Mode -eq 'Uninstall') { continue }
        if ($a.Legacy) { continue }
        $name=if ($a.Source) {$a.Source} else {$a.File}
        $source=Open-InstallFile "$package\$Component\$name" ([bool]$a.Optional)
        if (!$source) { continue }
        $digest=$source.Sha()
        Assert-Asset $source $digest
        if ($Mode -eq 'Install' -and $Component -eq 'Driver' -and $owned -and
            !$ownership[$i].EndsWith('/'+$digest,[StringComparison]::Ordinal)) {
            throw 'Repair requires the original package files for the installed version.'
        }
        if ($current -and $Mode -ne 'Update') {
            # Never claim an identical file already installed by someone else.
            if ($hash -ceq $digest) { continue }
            if (!$replaceLab) { throw "A different version already exists. Back it up or uninstall it before proceeding. $dest" }
        }
        # Always stage both owned files during updates, even if one stayed
        # byte-identical. Old receipts then fail the file identity check.
        $writePlan.Add(@{Index=$i; File=$source; Hash=$digest; Dest=$dest; Prior=$current; Cache=$a.Cache})
    }
    if ($upgradeLab) {
        $ownership.Remove(0)
        $ownership.Remove(3)
    }
    if ($Mode -eq 'Uninstall') {
        $deletePlan.Add($old)
    } elseif ($Mode -ne 'Update' -and !$writePlan.Count -and !$iniBytes -and !$upgradeLab) {
        Write-Output 'All files are present. No changes were required.'
        return
    } else {
        Assert-GameClosed
        foreach ($job in $writePlan) {
            $temp=[UTLocalInstall.Lease]::Stage($job.Dest)
            $leases.Add($temp)
            $pending.Add(@{File=$temp; Dest=$job.Dest; Prior=$job.Prior})
            $temp.CopyFrom($job.File)
            if ($temp.Sha() -cne $job.Hash) { throw 'Staged file checksum mismatch.' }
            if ($job.Cache) {
                # Resolve any race with a newly created cache before signing
                # the receipt. Move never overwrites. Keep a successful move
                # in the rollback list until the whole transaction commits.
                Assert-GameClosed
                try { $temp.Move($job.Dest) }
                catch [IO.IOException] {
                    $temp.Disposition($true)
                    $pending.RemoveAt($pending.Count-1)
                    $ownership.Remove($job.Index)
                    continue
                }
                $pending[$pending.Count-1].Published=$true
            }
            $ownership[$job.Index]="$($temp.Id)/$($job.Hash)"
        }
        $written=$pending.Count
        if (!$written -and !$iniBytes -and !$upgradeLab) { Write-Output 'Existing cache preserved.'; return }
        if ($upgradeLab -and !$ownership.Count) {
            # Every new destination already belonged to the user.
            $deletePlan.Add($old)
        } else {
            $payload=@(
                $ownership.Keys | Sort-Object | ForEach-Object {"$_=$($ownership[$_])"}
                if ($Component -eq 'Driver') { "Version=$release" }
                $savedIni.Keys | Sort-Object | ForEach-Object {"$_=$($savedIni[$_])"}
            ) -join ';'
            $protected=[Security.Cryptography.ProtectedData]::Protect([Text.Encoding]::ASCII.GetBytes($payload),$entropy,'CurrentUser')
            $fresh=[UTLocalInstall.Lease]::Stage($oldPath)
            $leases.Add($fresh)
            $pending.Add(@{File=$fresh; Dest=$oldPath; Prior=$old})
            $fresh.WriteState($protected)
        }
    }
    # Activate after the binaries and ownership record are published. On
    # uninstall restore the live INI before making any binary unavailable.
    if ($iniBytes) {
        $freshIni=[UTLocalInstall.Lease]::Stage($iniPath)
        $leases.Add($freshIni)
        $pending.Add(@{File=$freshIni; Dest=$iniPath; Prior=$ini})
        $freshIni.WriteState($iniBytes)
    }
    Assert-GameClosed
    foreach ($job in $pending) {
        if ($job.Published) { continue }
        if ($job.Prior) {
            $job.Prior.Move([UTLocalInstall.Lease]::Temporary($job.Dest))
            $job.Moved=$true
            $deletePlan.Add($job.Prior)
        }
        $job.File.Move($job.Dest)
    }
    # Deletion is reversible while all handles are open.
    foreach ($file in $deletePlan) {
        $file.Disposition($true)
        $removed.Add($file)
    }
    $committed=$true
    if ($Mode -eq 'Uninstall') {
        $count=$deletePlan.Count-1-$pending.Count
        Write-Output "Uninstalled. Removed $count files. Preserved $preserved modified or replaced files."
    } else {
        Write-Output "$Mode complete. Wrote $written files."
    }
} catch {
    $reason=$_.Exception.GetBaseException().Message
    $rollbackFailed=$false
    if (!$committed) {
        foreach ($file in $removed) {
            try { $file.Disposition($false) } catch { $rollbackFailed=$true }
        }
        for ($i=$pending.Count-1;$i -ge 0;$i--) {
            $job=$pending[$i]
            try {
                if ($job.Moved) {
                    if ($job.File.Name -eq $job.Dest) {
                        $job.File.Move([UTLocalInstall.Lease]::Temporary($job.Dest))
                    }
                    $job.Prior.Move($job.Dest)
                }
                $job.File.Disposition($true)
            } catch { $rollbackFailed=$true }
        }
    }
    if ($rollbackFailed) { $reason+=' Rollback was incomplete. Check the game folder.' }
    throw $reason
} finally {
    for ($i=$leases.Count-1;$i -ge 0;$i--) { $leases[$i].Dispose() }
}
