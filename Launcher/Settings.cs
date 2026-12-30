using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;
using Microsoft.Win32;

namespace Hamm {
    sealed class Component {
        internal readonly string Id, Title, Description;
        readonly string[] files;
        internal string State;
        internal bool CanInstall, CanRemove, Present, Owned, Available, LegacyLab;

        Component(string id,string title,string description,params string[] paths) {
            Id=id; Title=title; Description=description; files=paths;
        }

        internal static Component[] List() {
            return new[] {
                new Component("Driver","Vulkan driver",
                    "For build 3374 Win64. Select Vulkan in the game's settings.",
                    @"System\VulkanDrv.dll",@"System\VulkanMenu.u"),
                new Component("DLSS","NVIDIA DLSS runtime","Enable DLSS and Frame Generation in the game's Vulkan settings.",
                    @"System\nvngx_dlss.dll",@"System\nvngx_dlssg.dll"),
                new Component("Lab","Test map","DM-VulkanLab, textures and camera route.",
                    @"Maps\DM-VulkanLab.ut2",@"Textures\HammLabMaterials.utx",@"System\HammRoute.u")
            };
        }

        // Fast display hints only. Install.ps1 verifies file identities, signatures and ownership.
        internal void Inspect(string root,string game,Func<string,bool> exists) {
            int found=0;
            bool available=Id!="Driver" || exists(Path.Combine(root,"VERSION"));
            bool script=exists(Path.Combine(root,"Install.ps1"));
            foreach(string relative in files) {
                if(game!="" && exists(Path.Combine(game,relative)))found++;
                available &= exists(Path.Combine(root,Id,Path.GetFileName(relative)));
            }
            Present=found==files.Length;
            Owned=game!="" && exists(Path.Combine(game,"System",".ut2004-option-"+Id+".dat"));
            LegacyLab=Id=="Lab" && Owned && !exists(Path.Combine(game,files[0])) &&
                      exists(Path.Combine(game,@"Maps\DM-HammLab.ut2"));
            Available=script && available;
            CanInstall=Available && game!="" && !Present;
            CanRemove=script && Owned;
            State=game==""?"Select a game folder":!script?"Installer script missing":
                Present?(Owned?"Installed":"Already present · Unmanaged"):
                !available?"Package files missing":LegacyLab?"DM-HammLab installed. Upgrade available.":
                found>0||Owned?"Incomplete installation":"Not installed";
        }
    }

    static class Installer {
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

        internal static ProcessStartInfo Command(string root,string mode,string component,string game) {
            if(mode!="Install" && mode!="Uninstall" && !(component=="Driver" && (mode=="Status" || mode=="Update")))
                throw new ArgumentOutOfRangeException("mode");
            if(component!="Driver" && component!="Lab" && component!="DLSS")throw new ArgumentOutOfRangeException("component");
            if(String.IsNullOrWhiteSpace(game) || !Regex.IsMatch(game,@"^[A-Za-z]:\\") ||
                game.IndexOfAny(new[]{'"','\r','\n','\0'})>=0 || game.EndsWith("\\"))
                throw new ArgumentException("Invalid game folder.");
            var script=Path.Combine(root,"Install.ps1");
            return new ProcessStartInfo {
                FileName=Path.Combine(Environment.SystemDirectory, @"WindowsPowerShell\v1.0\powershell.exe"),
                Arguments="-NoProfile -File \""+script+"\" -Mode "+mode+" -Component "+component+" -Game \""+game+"\"",
                WorkingDirectory=root,
                CreateNoWindow=true, WindowStyle=ProcessWindowStyle.Hidden, UseShellExecute=false,
                RedirectStandardOutput=true, RedirectStandardError=true,
                StandardOutputEncoding=Encoding.UTF8, StandardErrorEncoding=Encoding.UTF8
            };
        }

        internal static string Apply(string root,bool remove,string component,string game) {
            return Run(root,remove?"Uninstall":"Install",component,game);
        }

        internal static string Run(string root,string mode,string component,string game) {
            if(GameRoot(game)!=game || game=="")throw new IOException("Please select the game folder again.");
            if(!NonEmpty(Path.Combine(root,"Install.ps1")))throw new FileNotFoundException("Install.ps1 is missing from the package.");
            using(var p=new Process {StartInfo=Command(root,mode,component,game)}) {
                p.Start();
                var stdout=p.StandardOutput.ReadToEndAsync();
                var stderr=p.StandardError.ReadToEndAsync();
                p.WaitForExit();
                var message=(stdout.Result+"\n"+stderr.Result).Trim();
                if(p.ExitCode!=0)throw new IOException(message.Length>0?message:"Installer exit code "+p.ExitCode);
                return message;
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
            if(items.Length!=3 || items[0].Id!="Driver" || items[1].Id!="DLSS" || items[2].Id!="Lab")return 8;
            foreach(var item in items) {
                foreach(string mode in new[]{"Install","Uninstall","Update","Status"}) {
                    if(item.Id!="Driver" && (mode=="Status" || mode=="Update")) {
                        try { Command(root,mode,item.Id,game); return 19; }
                        catch(ArgumentOutOfRangeException) {continue;}
                    }
                    var cmd=Command(root,mode,item.Id,game);
                    if(cmd.UseShellExecute || !cmd.CreateNoWindow || !cmd.RedirectStandardError ||
                       cmd.Arguments!="-NoProfile -File \""+root+@"\Install.ps1"" -Mode "+mode+
                            " -Component "+item.Id+" -Game \""+game+"\"")return 2;
                }
                item.Inspect(root,"",file=>true);
                if(item.CanInstall || item.CanRemove)return 3;
                item.Inspect(root,game,file=>file.StartsWith(root));
                if(!item.CanInstall || item.CanRemove || item.Present)return 4;
                item.Inspect(root,game,file=>!file.EndsWith(".dat"));
                if(item.CanInstall || item.CanRemove || !item.Present)return 5;
                item.Inspect(root,game,file=>true);
                if(item.CanInstall || !item.CanRemove || !item.Present)return 6;
            }
            var driver=items[0];
            var lab=items[2];
            lab.Inspect(root,game,path=>path!=game+@"\Maps\DM-VulkanLab.ut2");
            if(!lab.LegacyLab || !lab.CanInstall || !lab.CanRemove || lab.Present)return 24;
            lab.Inspect(root,game,path=>path!=game+@"\Maps\DM-HammLab.ut2");
            if(lab.LegacyLab || lab.CanInstall || !lab.CanRemove || !lab.Present)return 25;
            var inventory=new HashSet<string>{
                root+@"\Install.ps1",root+@"\VERSION",root+@"\Driver\VulkanDrv.dll",root+@"\Driver\VulkanMenu.u",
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
