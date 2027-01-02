// SPDX-License-Identifier: MPL-2.0
using System;
using System.IO;
using System.Text.RegularExpressions;
using UTLocalInstall;

namespace Hamm {
    internal sealed class GameBuild {
        internal readonly string Label, Advice;
        internal readonly bool Compatible, Newer;

        internal GameBuild(string label,string advice,bool compatible=false,bool newer=false) {
            Label=label; Advice=advice; Compatible=compatible; Newer=newer;
        }

        internal static readonly GameBuild Supported=new GameBuild(
            "UT2004 3374 RC3  ·  Windows x64  ·  185bad7f  ·  Compatible",
            "Core.dll and Engine.dll match. No game patch is needed.",true);
    }

    internal sealed partial class LocalInstall {
        // A label can describe a different build after a partial patch. Recheck
        // both binaries on held handles when starting the real transaction.
        static bool MatchesGame(Lease core,Lease engine) {
            return core!=null && engine!=null &&
                core.Sha()=="EB4EF5B451DA7DB3E4AC7F8242966578F481B98D8453E60768182B9AC54FAC88" &&
                engine.Sha()=="1047054715E4429EFEF116C0FCD2D05CE9E523CB4A458F540BE4642D39238369";
        }

        static string GameHeader(string folder,string name) {
            try {
                using(var file=Lease.Existing(Path.Combine(folder,name),true,false))
                    return file==null?"":file.ReadHeader();
            } catch(IOException) { return ""; }
        }

        static string ResourceBuild(Lease exe) {
            // Some older Windows releases include a file version but no Build.ini.
            try {
                var info=System.Diagnostics.FileVersionInfo.GetVersionInfo(exe.Name);
                var match=Regex.Match(info.FileVersion+" "+info.ProductVersion,@"\b3[0-9]{3}\b");
                return match.Value;
            } catch(System.ComponentModel.Win32Exception) { return ""; }
        }

        internal static GameBuild InspectGame(string game) {
            try {
                string folder=Path.Combine(LocalFolder(game),"System");
                using(var directory=Lease.Directory(folder))
                using(var exe=Lease.Existing(Path.Combine(folder,"UT2004.exe"),true,false))
                using(var core=Lease.Existing(Path.Combine(folder,"Core.dll"),true,false))
                using(var engine=Lease.Existing(Path.Combine(folder,"Engine.dll"),true,false)) {
                    if(exe==null || exe.Length==0 || core==null || engine==null)
                        return new GameBuild("UT2004  ·  Missing game files",
                            "Check the folder for UT2004.exe, Core.dll and Engine.dll, then refresh.");
                    if(MatchesGame(core,engine))return GameBuild.Supported;

                    // Only display numeric build IDs and hexadecimal revisions.
                    // A previous run is a hint, never proof of the current build.
                    var label=Regex.Match(GameHeader(folder,"Build.ini"),
                        @"(?im)^[ \t]*Label[ \t]*=[ \t]*UT2004_v([0-9]{4})(?:_\[[^\r\n\]]*\]_([a-f0-9]{7,12}))?(?![0-9])");
                    string number=label.Success?label.Groups[1].Value:ResourceBuild(exe);
                    if(number=="") {
                        var last=Regex.Match(GameHeader(folder,"UT2004.log"),
                            @"(?im)^Init: Version:[ \t]*([0-9]{4})\b");
                        string hint=last.Success?"Last run: UT2004 "+last.Groups[1].Value:"UT2004 version unknown";
                        return new GameBuild(hint+"  ·  Unsupported files",
                            "Check the selected game folder and compare it with the required patch.");
                    }
                    int version=Int32.Parse(number);
                    string build="UT2004 "+version;
                    if(label.Success && label.Groups[2].Success)build+="  ·  "+label.Groups[2].Value;
                    if(version>3374)
                        return new GameBuild(build+"  ·  Newer game build",
                            "Keep your newer game build. Check Vulkan releases for a compatible driver.",newer:true);
                    if(version<3374)
                        return new GameBuild(build+"  ·  Update required",
                            "Apply the OldUnreal 3374 RC3 Windows patch and click Refresh.");
                    return new GameBuild(build+"  ·  Game files differ",
                        "Check Core.dll and Engine.dll against the OldUnreal 3374 RC3 Windows ZIP.");
                }
            } catch(IOException) {
                return new GameBuild("UT2004  ·  Cannot verify files",
                    "Check folder permissions, close UT2004 and UnrealEd, then click Refresh.");
            }
        }
    }
}
