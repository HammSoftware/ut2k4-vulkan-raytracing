using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Text.RegularExpressions;
using Microsoft.Win32;

namespace Hamm {
    sealed class Component {
        internal readonly string Id, Title, Description;
        readonly string[] files;
        internal string State;
        internal bool CanInstall, CanRemove, Present, Owned, Available, LegacyLab, BackupOffered;

        Component(string id,string title,string description,params string[] paths) {
            Id=id; Title=title; Description=description; files=paths;
        }

        internal static Component[] List() {
            return new[] {
                new Component("Driver","Vulkan driver",
                    "For build 3374 Win64. Select Vulkan in the game's settings.",
                    @"System\VulkanDrv.dll",@"System\VulkanMenu.u"),
                new Component("DLSS","NVIDIA DLSS runtime","Enable DLSS, DLAA and NVIDIA Frame Generation.",
                    @"System\nvngx_dlss.dll",@"System\nvngx_dlssg.dll"),
                new Component("Scaling","AMD FSR and Intel XeSS","Enable temporal upscaling and FSR Frame Generation.",
                    @"System\amd_fidelityfx_vk.dll",
                    @"System\libxess.dll",
                    @"System\AMD-FSR-LICENSE.txt",
                    @"System\Intel-XeSS-LICENSE.txt",
                    @"System\Intel-XeSS-Third-Party.txt"),
                new Component("Lab","Test map","DM-VulkanLab, textures and camera route.",
                    @"Maps\DM-VulkanLab.ut2",@"Textures\HammLabMaterials.utx",@"System\HammRoute.u")
            };
        }

        // Fast display hints only. LocalInstall verifies identities, signatures and ownership.
        internal void Inspect(string root,string game,Func<string,bool> exists) {
            int found=0;
            Available=Id!="Driver" || exists(Path.Combine(root,"VERSION"));
            foreach(string relative in files) {
                if(game!="" && exists(Path.Combine(game,relative)))found++;
                Available &= exists(Path.Combine(root,Id,Path.GetFileName(relative)));
            }
            Present=found==files.Length;
            Owned=game!="" && exists(Path.Combine(game,"System",".ut2004-option-"+Id+".dat"));
            LegacyLab=Id=="Lab" && Owned && !exists(Path.Combine(game,files[0])) &&
                      exists(Path.Combine(game,@"Maps\DM-HammLab.ut2"));
            BackupOffered=Id=="Driver" && found>0 && !Owned;
            CanInstall=Available && game!="" && (!Present || BackupOffered);
            CanRemove=Owned;
            State=game==""?"Select a game folder":
                BackupOffered?(Available?"Existing files found · Install with a backup":"Package files missing"):
                Present?(Owned?"Installed":"Already present · Unmanaged"):
                !Available?"Package files missing":LegacyLab?"DM-HammLab installed. Upgrade available.":
                found>0||Owned?"Incomplete installation":"Not installed";
        }
    }

    static class Installer {
        // A background status check can still hold file handles when the
        // user clicks Update or Uninstall. Queue those operations in-process.
        static readonly object transaction=new object();

        internal static bool NonEmpty(string path) {
            try { var file=new FileInfo(path); return file.Exists && file.Length>0; }
            catch(IOException) {return false;}
            catch(UnauthorizedAccessException) {return false;}
        }

        internal static string GameRoot(string input) {
            if(String.IsNullOrWhiteSpace(input))return "";
            try {
                string p=input.Trim().Trim('"').Replace('/','\\').TrimEnd('\\');
                if(!Regex.IsMatch(p,@"^[A-Za-z]:\\") || p.Length<4 ||
                    Regex.IsMatch(p.Substring(2),@"[:*?""<>|\x00-\x1f]|[. ](?:\\|$)"))return "";
                p=Path.GetFullPath(p);
                if(Path.GetFileName(p).Equals("UT2004.exe",StringComparison.OrdinalIgnoreCase))p=Path.GetDirectoryName(p);
                if(Path.GetFileName(p).Equals("System",StringComparison.OrdinalIgnoreCase))p=Directory.GetParent(p).FullName;
                return p.Length>3 && NonEmpty(Path.Combine(p,"System","UT2004.exe")) ? p : "";
            } catch (Exception) { return ""; }
        }

        public static string FindGame(string root) {
            var candidates = new List<string> {root, Path.GetDirectoryName(root.TrimEnd('\\'))};
            var libs = new List<string>();
            foreach (var env in new[]{Environment.SpecialFolder.ProgramFilesX86,Environment.SpecialFolder.ProgramFiles}) {
                string folder = Environment.GetFolderPath(env);
                candidates.Add(Path.Combine(folder,@"GOG Galaxy\Games\Unreal Tournament 2004"));
                libs.Add(Path.Combine(folder,"Steam"));
            }
            try {
                var steam = Registry.GetValue(@"HKEY_CURRENT_USER\Software\Valve\Steam","SteamPath",null) as string;
                if (!String.IsNullOrWhiteSpace(steam)) {
                    libs.Insert(0,steam);
                    var list = Path.Combine(steam,@"steamapps\libraryfolders.vdf");
                    if (File.Exists(list)) foreach (var line in File.ReadLines(list)) {
                        var field = Regex.Match(line,"^\\s*\"path\"\\s*\"([^\"]+)\"",RegexOptions.IgnoreCase);
                        if(field.Success) libs.Add(field.Groups[1].Value.Replace(@"\\",@"\"));
                    }
                }
            } catch (Exception) { /* Steam is optional. */ }
            foreach (var drive in DriveInfo.GetDrives()) {
                if (drive.DriveType!=DriveType.Fixed) continue;
                foreach(var name in new[]{"UT2004",@"Games\UT2004",@"Games\Unreal Tournament 2004",@"GOG Games\Unreal Tournament 2004"})
                    candidates.Add(Path.Combine(drive.Name,name));
                foreach(var name in new[]{"Steam","SteamLibrary",@"Games\Steam"}) libs.Add(Path.Combine(drive.Name,name));
            }
            foreach (var lib in libs) candidates.Add(Path.Combine(lib,@"steamapps\common\Unreal Tournament 2004"));
            foreach (var path in candidates) {
                var p = GameRoot(path);
                if(p.Length>0) return p;
            }
            return "";
        }


        // The benchmark route is optional for playing the map directly.
        internal static bool LabReady(string game,Func<string,bool> exists) {
            return game!="" && exists(Path.Combine(game,@"Maps\DM-VulkanLab.ut2")) &&
                exists(Path.Combine(game,@"Textures\HammLabMaterials.utx"));
        }

        internal static ProcessStartInfo GameCommand(string game,bool lab=false) {
            string system=Path.Combine(game,"System");
            return new ProcessStartInfo {
                FileName=Path.Combine(system,"UT2004.exe"), WorkingDirectory=system, UseShellExecute=false,
                // Override a saved spectator role for this match only. NumBots overrides the map's automatic count.
                Arguments=lab?"DM-VulkanLab?Game=XGame.xDeathMatch?SpectatorOnly=0?NumBots=3?QuickStart=true":""
            };
        }

        internal static string Run(string root,string mode,string component,string game,
                                   Func<string,bool> confirmBackup=null) {
            lock(transaction) {
                if(GameRoot(game)!=game || game=="")throw new IOException("Please select the game folder again.");
                return LocalInstall.Run(root,mode,component,game,false,confirmBackup);
            }
        }

        internal static int Check() {
            const string root=@"T:\Package", game=@"T:\Games & Tests\Ünicode";
            var start=GameCommand(game);
            if(start.FileName!=game+@"\System\UT2004.exe" || start.WorkingDirectory!=game+@"\System" ||
               start.UseShellExecute || start.Arguments!="")return 18;
            var play=GameCommand(game,true);
            if(play.FileName!=start.FileName || play.WorkingDirectory!=start.WorkingDirectory ||
               play.UseShellExecute ||
               play.Arguments!="DM-VulkanLab?Game=XGame.xDeathMatch?SpectatorOnly=0?NumBots=3?QuickStart=true")return 26;
            var assets=new HashSet<string>{game+@"\Maps\DM-VulkanLab.ut2",game+@"\Textures\HammLabMaterials.utx"};
            if(LabReady("",file=>true) || !LabReady(game,assets.Contains) ||
               LabReady(game,file=>file.EndsWith(".ut2")) || LabReady(game,file=>file.EndsWith(".utx")))return 27;
            var items=Component.List();
            if(items.Length!=4 || items[0].Id!="Driver" || items[1].Id!="DLSS" || items[2].Id!="Scaling" || items[3].Id!="Lab")return 8;
            var package=new HashSet<string>{
                root+@"\VERSION",root+@"\Driver\VulkanDrv.dll",root+@"\Driver\VulkanMenu.u",
                root+@"\DLSS\nvngx_dlss.dll",root+@"\DLSS\nvngx_dlssg.dll",
                root+@"\Scaling\amd_fidelityfx_vk.dll",
                root+@"\Scaling\libxess.dll",
                root+@"\Scaling\AMD-FSR-LICENSE.txt",
                root+@"\Scaling\Intel-XeSS-LICENSE.txt",
                root+@"\Scaling\Intel-XeSS-Third-Party.txt",
                root+@"\Lab\DM-VulkanLab.ut2",root+@"\Lab\HammLabMaterials.utx",root+@"\Lab\HammRoute.u"
            };
            foreach(var item in items) {
                item.Inspect(root,"",file=>true);
                if(item.CanInstall || item.CanRemove)return 3;
                item.Inspect(root,game,package.Contains);
                if(!item.CanInstall || item.CanRemove || item.Present)return 4;
                item.Inspect(root,game,file=>file.StartsWith(game));
                if(item.Available || item.CanInstall || !item.CanRemove)return 19;
                item.Inspect(root,game,file=>!file.EndsWith(".dat"));
                if(item.CanInstall!=(item.Id=="Driver") || item.CanRemove || !item.Present)return 5;
                item.Inspect(root,game,file=>true);
                if(item.CanInstall || !item.CanRemove || !item.Present)return 6;
            }
            var driver=items[0];
            var lab=items[3];
            lab.Inspect(root,game,path=>path!=game+@"\Maps\DM-VulkanLab.ut2");
            if(!lab.LegacyLab || !lab.CanInstall || !lab.CanRemove || lab.Present)return 24;
            lab.Inspect(root,game,path=>path!=game+@"\Maps\DM-HammLab.ut2");
            if(lab.LegacyLab || lab.CanInstall || !lab.CanRemove || !lab.Present)return 25;
            var inventory=new HashSet<string>(package){
                game+@"\System\VulkanDrv.dll",game+@"\System\.ut2004-option-Driver.dat"
            };
            driver.Inspect(root,game,inventory.Contains);
            if(!driver.CanInstall || !driver.CanRemove || driver.Present)return 15;
            driver.Inspect(root,game,file=>inventory.Contains(file) && !file.EndsWith(@"\VERSION"));
            if(driver.CanInstall || !driver.CanRemove)return 23;
            inventory.Add(game+@"\System\VulkanMenu.u");
            driver.Inspect(root,game,inventory.Contains);
            if(driver.CanInstall || !driver.CanRemove || !driver.Present)return 16;
            inventory.Remove(root+@"\Driver\VulkanMenu.u");
            inventory.Remove(game+@"\System\VulkanDrv.dll");
            driver.Inspect(root,game,inventory.Contains);
            if(driver.CanInstall || !driver.CanRemove || driver.Present)return 17;
            if(GameRoot("relative")!="")return 7;
            return 0;
        }
    }
}
