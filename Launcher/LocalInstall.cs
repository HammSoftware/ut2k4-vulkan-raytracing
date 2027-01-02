// SPDX-License-Identifier: MPL-2.0
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using UTLocalInstall;

namespace Hamm {
    // One operation owns its handles from preflight through commit or rollback.
    internal sealed partial class LocalInstall {
        sealed class Asset {
            internal readonly string Folder, Name, Source;
            internal readonly bool Optional, Legacy, Cache;
            internal Asset(string folder, string name, string source=null, bool optional=false,
                           bool legacy=false, bool cache=false) {
                Folder=folder; Name=name; Source=source??name;
                Optional=optional; Legacy=legacy; Cache=cache;
            }
        }

        // Slot numbers in existing receipts must keep their original meaning.
        // Destinations never come from the receipt, archive metadata or user input.
        static readonly Asset[] Driver={
            new Asset("System","VulkanDrv.dll"),
            new Asset("System","VulkanMenu.u")
        };
        static readonly Asset[] Lab={
            new Asset("Maps","DM-HammLab.ut2",legacy:true),
            new Asset("Textures","HammLabMaterials.utx"),
            new Asset("System","HammRoute.u"),
            new Asset("System","DM-HammLab.ucl",legacy:true,cache:true),
            new Asset("Maps","DM-VulkanLab.ut2"),
            new Asset("System","DM-VulkanLab.ucl",optional:true,cache:true)
        };
        static readonly Asset[] Scaling={
            new Asset("System","amd_fidelityfx_vk.dll"),
            new Asset("System","libxess.dll"),
            new Asset("System","AMD-FSR-LICENSE.txt"),
            new Asset("System","Intel-XeSS-LICENSE.txt"),
            new Asset("System","Intel-XeSS-Third-Party.txt")
        };
        static readonly Asset[] Dlss={
            new Asset("System","nvngx_dlss.dll"),
            new Asset("System","NVIDIA-DLSS-LICENSE.txt","LICENSE.txt",optional:true),
            new Asset("System","nvngx_dlssg.dll")
        };

        readonly List<Lease> leases=new List<Lease>();
        readonly Dictionary<string,string> directories=new Dictionary<string,string>(StringComparer.OrdinalIgnoreCase);
        readonly SortedDictionary<int,string> ownership=new SortedDictionary<int,string>();
        readonly Dictionary<string,string> savedIni=new Dictionary<string,string>(StringComparer.OrdinalIgnoreCase);
        readonly string component, mode, game, package, system, receiptPath;
        readonly Asset[] assets;
        readonly bool reinstall;
        readonly Func<string,bool> confirmBackup;
        string packageId, assetId, backupSuffix;
        Version installed, release;
        byte[] entropy;
        Lease receipt;
        int preserved;

        static void AssertGameClosed() {
            Process[] processes=Process.GetProcesses();
            try {
                foreach(var process in processes) {
                    string name;
                    try { name=process.ProcessName; }
                    catch(InvalidOperationException) { continue; } // Already exited.
                    if(name.StartsWith("UT2004",StringComparison.OrdinalIgnoreCase) ||
                       name.StartsWith("UnrealEd",StringComparison.OrdinalIgnoreCase))
                        throw new IOException("Close UT2004 and UnrealEd before changing installed files.");
                }
            } finally { foreach(var process in processes)process.Dispose(); }
        }

        static string LocalFolder(string path) {
            path=(path??"").Replace('/','\\');
            if(!Regex.IsMatch(path,@"\A[A-Za-z]:\\") ||
               Regex.IsMatch(path.Substring(2),@"[:*?""<>|\x00-\x1f]|[. ](?:\\|\z)"))
                throw new IOException("Select an absolute local path without directory traversal.");
            string full=Path.GetFullPath(path).TrimEnd('\\');
            if(full.Length<=3)throw new IOException("Select an installation folder below the drive root.");
            return full;
        }

        LocalInstall(string root,string mode,string component,string game,bool reinstall,Func<string,bool> confirmBackup) {
            switch(component) {
                case "Driver": assets=Driver; break;
                case "Lab": assets=Lab; break;
                case "Scaling": assets=Scaling; break;
                case "DLSS": assets=Dlss; break;
                default: throw new ArgumentException("Unknown installer component.");
            }
            if(mode!="Install" && mode!="Uninstall" && mode!="Update" && mode!="Status")
                throw new ArgumentException("Unknown installer operation.");
            if(assets!=Driver && (mode=="Status" || mode=="Update"))
                throw new ArgumentException("Update and Status are available for Driver only.");
            if(reinstall && mode!="Update")
                throw new ArgumentException("Reinstall requires -Mode Update -Component Driver.");
            if(confirmBackup!=null && (assets!=Driver || mode!="Install"))
                throw new ArgumentException("BackupExisting requires -Mode Install -Component Driver.");
            this.confirmBackup=confirmBackup;
            this.component=component; this.mode=mode; this.reinstall=reinstall;
            this.game=LocalFolder(game);
            package=LocalFolder(root);
            if((this.game+"\\").StartsWith(package+"\\",StringComparison.OrdinalIgnoreCase) ||
               (package+"\\").StartsWith(this.game+"\\",StringComparison.OrdinalIgnoreCase))
                throw new IOException("Keep the portable package and game in separate folders.");
            system=Path.Combine(this.game,"System");
            receiptPath=Path.Combine(system,".ut2004-option-"+component+".dat");
        }

        internal static string Run(string root,string mode,string component,string game,bool reinstall,
                                   Func<string,bool> confirmBackup=null) {
            var op=new LocalInstall(root,mode,component,game,reinstall,confirmBackup);
            try { return op.Execute(); }
            catch(Exception e) {
                if(!op.Rollback())
                    throw new IOException(e.Message+" Rollback was incomplete. Check the game folder.",e);
                throw;
            } finally {
                for(int i=op.leases.Count-1;i>=0;i--)op.leases[i].Dispose();
            }
        }

        Lease Hold(Lease file) {
            if(file!=null)leases.Add(file);
            return file;
        }

        string LockFolder(string path) {
            string dir=Path.GetPathRoot(path);
            foreach(string part in path.Substring(dir.Length).Split('\\')) {
                dir=Path.Combine(dir,part);
                if(!directories.ContainsKey(dir))directories.Add(dir,Hold(Lease.Directory(dir)).Id);
            }
            return directories[dir];
        }

        Lease Open(string path,bool optional=false,bool deletable=false) {
            return Hold(Lease.Existing(path,optional,deletable));
        }

        internal static Version ParseVersion(string text,string error="Invalid VERSION. Expected a release version such as 0.1.0.") {
            Version v;
            if(text==null || !Regex.IsMatch(text,@"\A(?:0|[1-9][0-9]{0,4})(?:\.(?:0|[1-9][0-9]{0,4})){2}\z") ||
               !Version.TryParse(text,out v) || v.Major>65534 || v.Minor>65534 || v.Build>65534)
                throw new InvalidDataException(error);
            return v;
        }

        void CheckDriver() {
            // Pin the renderer ABI for installation. Removal also works after a game update.
            if(!MatchesGame(Open(Path.Combine(system,"Core.dll"),true),Open(Path.Combine(system,"Engine.dll"),true)))
                throw new IOException("Requires UT2004 3374 Win64 (185bad7f). See Patch info for the supported OldUnreal build.");
            var file=Open(Path.Combine(package,"VERSION"));
            if(file.Length<5 || file.Length>64)throw new InvalidDataException("Invalid VERSION length.");
            release=ParseVersion(Regex.Replace(Encoding.UTF8.GetString(file.ReadState()),@"\A\uFEFF|\r?\n\z",""));
            if(reinstall) {
                if(release!=installed)
                    throw new IOException("Reinstall requires exactly the installed release version.");
            } else if(mode=="Update") {
                if(installed!=null && release<=installed)
                    throw new IOException("Update requires a newer release than "+installed+".");
                if(installed==null && release<new Version(0,1,0))
                    throw new IOException("Legacy driver updates require version 0.1.0 or later.");
            } else if(receipt!=null && release!=installed) {
                throw new IOException("Install can only repair the same version. Use Update for a newer release.");
            }
        }

        // Retain the original per-user DPAPI format, including unversioned receipts.
        void ReadReceipt() {
            try {
                byte[] plain=ProtectedData.Unprotect(receipt.ReadState(),entropy,DataProtectionScope.CurrentUser);
                foreach(string entry in Encoding.ASCII.GetString(plain).Split(';')) {
                    if(assets==Driver) {
                        if(entry.StartsWith("Version=",StringComparison.Ordinal)) {
                            if(installed!=null)throw new InvalidDataException();
                            installed=ParseVersion(entry.Substring(8));
                            continue;
                        }
                        var ini=Regex.Match(entry,@"\A(GUIController|RenderDevice)=("+ClassName+@")\z");
                        if(ini.Success) {
                            savedIni.Add(ini.Groups[1].Value,ini.Groups[2].Value);
                            continue;
                        }
                    }
                    var slot=Regex.Match(entry,@"\A([0-5])=([A-F0-9]{24}/[A-F0-9]{64})\z");
                    if(!slot.Success)throw new InvalidDataException();
                    int index=slot.Groups[1].Value[0]-'0';
                    if(index>=assets.Length)throw new InvalidDataException();
                    ownership.Add(index,slot.Groups[2].Value);
                }
                if(assets==Driver && savedIni.Count!=2)throw new InvalidDataException();
                if(LegacyLab && (ownership.ContainsKey(4) || ownership.ContainsKey(5)))throw new InvalidDataException();
            } catch(Exception e) {
                throw new InvalidDataException("Invalid installation receipt or wrong Windows account or game folder. No files were changed.",e);
            }
        }

        bool LegacyLab { get { return assets==Lab && (ownership.ContainsKey(0) || ownership.ContainsKey(3)); } }

        byte[] WriteReceipt() {
            var fields=new List<string>();
            foreach(var pair in ownership)fields.Add(pair.Key+"="+pair.Value);
            if(assets==Driver) {
                fields.Add("Version="+release);
                fields.Add("GUIController="+savedIni["GUIController"]);
                fields.Add("RenderDevice="+savedIni["RenderDevice"]);
            }
            return ProtectedData.Protect(Encoding.ASCII.GetBytes(String.Join(";",fields)),entropy,DataProtectionScope.CurrentUser);
        }

        string DriverStatus() {
            for(int i=0;i<assets.Length;i++) {
                string dest=Path.Combine(system,assets[i].Name);
                var file=Open(dest,true);
                if(file==null || ownership[i]!=file.Id+"/"+file.Sha())
                    throw new IOException("Driver file missing, modified or replaced. "+dest);
            }
            return installed==null?"LEGACY":installed.ToString();
        }

        sealed class Change {
            internal string Dest, Hash, Backup;
            internal Lease Prior, Source, Staged;
            internal int Index;
            internal bool Published, Moved;
        }

        readonly List<Change> pending=new List<Change>();
        readonly List<Lease> deletePlan=new List<Lease>();
        readonly List<Lease> removed=new List<Lease>();

        // Validate every source and destination before creating any staged file.
        Change PlanAsset(int i,bool upgradeLab) {
            var a=assets[i];
            string id;
            bool owned=ownership.TryGetValue(i,out id);
            bool uninstall=mode=="Uninstall", update=mode=="Update";
            if((uninstall || a.Legacy) && !owned)return null;
            string folder=Path.Combine(game,a.Folder);
            string folderId=LockFolder(folder);
            if(!uninstall && (folderId==packageId || folderId==assetId))
                throw new IOException("Use separate game and package folders.");
            string dest=Path.Combine(folder,a.Name);
            bool replaceLab=owned && ((upgradeLab && (i==1 || i==2)) || (assets==Lab && mode=="Install" && i==4));
            bool canBackup=confirmBackup!=null && receipt==null;
            Lease current;
            try { current=Open(dest,true,uninstall || update || a.Legacy || replaceLab || canBackup); }
            catch(IOException) {
                if(!a.Cache || (a.Legacy && upgradeLab))throw;
                // The game can create its own cache. Never take ownership of it.
                preserved++;
                return null;
            }
            if(a.Cache && current!=null && ((mode=="Install" && !a.Legacy) || (uninstall && current.ReadOnly))) {
                preserved++;
                return null;
            }
            if(current==null && update)throw new IOException("Missing installed driver file. "+dest);
            if(current!=null && assets==Driver && !owned && !canBackup)
                throw new IOException("Driver file exists outside this installation. "+dest+
                    " Use the installer's backup option or move this file to a safe location first.");
            string hash=null;
            if(current!=null && !canBackup) {
                hash=current.Sha();
                bool same=owned && id==current.Id+"/"+hash;
                if(uninstall) {
                    if(same)deletePlan.Add(current);
                    else preserved++;
                    return null;
                }
                if(owned && !same)
                    throw new IOException("Installed file was modified or replaced and will be preserved. "+dest);
                if(a.Legacy)deletePlan.Add(current);
            }
            if(a.Legacy || uninstall)return null;
            var source=Open(Path.Combine(package,component,a.Source),a.Optional);
            if(source==null)return null;
            string digest=source.Sha();
            if(assets==Scaling)AssertProvider(a.Name,digest);
            else AssertAsset(source,digest,assets==Dlss);
            // Even a byte-identical unmanaged file belongs to the user. Move the
            // original aside and record only the newly staged file in the receipt.
            if(current!=null && canBackup) {
                if(backupSuffix==null)
                    backupSuffix="."+DateTime.Now.ToString("yyyy-MM-dd_HHmmss",System.Globalization.CultureInfo.InvariantCulture)+
                        "_"+Guid.NewGuid().ToString("N").Substring(0,6)+".bak";
                return new Change{Index=i,Source=source,Hash=digest,Dest=dest,Prior=current,
                                  Backup=dest+backupSuffix};
            }
            if(mode=="Install" && assets==Driver && owned && !id.EndsWith("/"+digest,StringComparison.Ordinal))
                throw new IOException("Repair requires the original package files for the installed version.");
            if(current!=null && !update) {
                if(hash==digest)return null;
                if(!replaceLab)
                    throw new IOException("A different version already exists. Back it up or uninstall it before proceeding. "+dest);
            }
            // Update both owned driver files together even when one has identical bytes.
            return new Change{Index=i,Source=source,Hash=digest,Dest=dest,Prior=current};
        }

        Lease Stage(Change change) {
            change.Staged=Hold(Lease.Stage(change.Dest));
            pending.Add(change);
            return change.Staged;
        }

        void StageAsset(Change change) {
            var file=Stage(change);
            file.CopyFrom(change.Source);
            if(file.Sha()!=change.Hash)throw new IOException("Staged file checksum mismatch.");
            if(assets[change.Index].Cache) {
                // A cache created after preflight wins. Only sign a file we published.
                AssertGameClosed();
                try { file.Move(change.Dest); }
                catch(IOException) {
                    file.Disposition(true);
                    pending.RemoveAt(pending.Count-1);
                    ownership.Remove(change.Index);
                    return;
                }
                change.Published=true;
            }
            ownership[change.Index]=file.Id+"/"+change.Hash;
        }

        void Commit() {
            AssertGameClosed();
            foreach(var change in pending) {
                if(change.Published)continue;
                if(change.Prior!=null) {
                    change.Prior.Move(change.Backup??Lease.Temporary(change.Dest));
                    change.Moved=true;
                    if(change.Backup==null)deletePlan.Add(change.Prior);
                }
                change.Staged.Move(change.Dest);
                change.Published=true;
            }
            // Deletion can still be cancelled until the held handles close.
            foreach(var file in deletePlan) {
                file.Disposition(true);
                removed.Add(file);
            }
        }

        bool Rollback() {
            bool ok=true;
            foreach(var file in removed) {
                try { file.Disposition(false); } catch { ok=false; }
            }
            for(int i=pending.Count-1;i>=0;i--) {
                var job=pending[i];
                try {
                    if(job.Moved) {
                        if(job.Published)job.Staged.Move(Lease.Temporary(job.Dest));
                        job.Prior.Move(job.Dest);
                    }
                    job.Staged.Disposition(true);
                } catch { ok=false; }
            }
            return ok;
        }

        string Execute() {
            bool status=mode=="Status", uninstall=mode=="Uninstall";
            if(!status)AssertGameClosed();
            string gameId=LockFolder(game), systemId=LockFolder(system);
            if(Open(Path.Combine(system,"UT2004.exe")).Length==0)
                throw new IOException(@"Select the game folder containing System\UT2004.exe.");
            receipt=Open(receiptPath,true,!status);
            if(receipt==null) {
                if(status)return "NONE";
                if(uninstall)return "No files managed by this installer.";
                if(mode=="Update")throw new IOException("No driver installation receipt. Install the driver first.");
            }
            entropy=Encoding.UTF8.GetBytes("UTLocalInstall-v1|"+component+"|"+gameId+"|"+systemId);
            if(receipt!=null)ReadReceipt();
            if((status || mode=="Update") && ownership.Count!=assets.Length)
                throw new IOException("Incomplete driver ownership. A complete installation receipt is required.");
            if(status)return DriverStatus();

            if(!uninstall) {
                packageId=LockFolder(package);
                assetId=LockFolder(Path.Combine(package,component));
                if(gameId==packageId || gameId==assetId)throw new IOException("Use separate game and package folders.");
                if(assets==Driver)CheckDriver();
            }

            // Updates preserve the live settings and carry the original class names forward.
            string iniPath=Path.Combine(system,"UT2004.ini");
            Lease ini=null;
            byte[] iniBytes=null;
            if(assets==Driver && mode!="Update") {
                ini=Open(iniPath,uninstall,true);
                if(ini!=null)iniBytes=DriverIniChange(ini,savedIni,!uninstall);
            }

            bool upgradeLab=mode=="Install" && LegacyLab;
            var writes=new List<Change>();
            for(int i=0;i<assets.Length;i++) {
                Change change=PlanAsset(i,upgradeLab);
                if(change!=null)writes.Add(change);
            }
            // Confirm once, after preflight and before any writes. The leases
            // keep the exact files shown in the prompt pinned through commit.
            var backups=new List<string>();
            foreach(var change in writes)if(change.Backup!=null)backups.Add(change.Backup);
            string paths=String.Join(Environment.NewLine,backups);
            if(backups.Count!=0 && !confirmBackup(paths))
                throw new OperationCanceledException("Installation cancelled. No files were changed.");
            if(upgradeLab) {
                ownership.Remove(0);
                ownership.Remove(3);
            }
            int written=0;
            if(uninstall) {
                deletePlan.Add(receipt);
            } else {
                if(writes.Count==0 && iniBytes==null && !upgradeLab)
                    return "All files are present. No changes were required.";
                AssertGameClosed();
                foreach(var change in writes)StageAsset(change);
                written=pending.Count;
                if(written==0 && iniBytes==null && !upgradeLab)return "Existing cache preserved.";
                if(upgradeLab && ownership.Count==0)deletePlan.Add(receipt);
                else Stage(new Change{Dest=receiptPath,Prior=receipt}).WriteState(WriteReceipt());
            }
            // Publish the INI last on install, restore it before removing binaries on uninstall.
            if(iniBytes!=null)Stage(new Change{Dest=iniPath,Prior=ini}).WriteState(iniBytes);
            Commit();
            if(!uninstall)return mode+" complete. Wrote "+written+" files."+
                (backups.Count==0?"":Environment.NewLine+"Original files saved in"+Environment.NewLine+paths);
            return "Uninstalled. Removed "+(deletePlan.Count-1-pending.Count)+
                   " files. Preserved "+preserved+" modified or replaced files.";
        }
    }
}
