// SPDX-License-Identifier: MPL-2.0
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;
using UTLocalInstall;

namespace Hamm {
    internal sealed partial class LocalInstall {
        private const string ClassName=@"[A-Za-z0-9_-]{1,128}\.[A-Za-z0-9_-]{1,128}";

        sealed class IniEntry {
            public int Line;
            public Group Value;
        }

        // Keep the original BOM and line endings. Latin-1 maps ANSI and UTF-8
        // bytes one-to-one. The only text we replace is an ASCII class name.
        static byte[] DriverIniChange(Lease file,Dictionary<string,string> saved,bool installing) {
            byte[] raw=file.ReadIni();
            Encoding encoding=Encoding.GetEncoding(28591);
            int start=0;
            if((raw[0]==255 && raw[1]==254) || (raw[0]==254 && raw[1]==255)) {
                encoding=new UnicodeEncoding(raw[0]==254,true,true);
                start=2;
            } else if(raw[0]==239 && raw[1]==187 && raw[2]==191)start=3;

            var lines=Regex.Split(encoding.GetString(raw,start,raw.Length-start),@"(\r\n|\r|\n)");
            var keys=new Dictionary<string,IniEntry>(StringComparer.OrdinalIgnoreCase);
            const RegexOptions ignoreCase=RegexOptions.IgnoreCase | RegexOptions.CultureInvariant;
            bool inEngine=false;
            int sections=0;
            for(int i=0;i<lines.Length;i+=2) {
                string line=lines[i];
                if(Regex.IsMatch(line,@"^\s*\[")) {
                    inEngine=Regex.IsMatch(line,@"^\s*\[Engine\.Engine\]\s*(?:;.*)?$",ignoreCase);
                    if(inEngine)sections++;
                    continue;
                }
                if(!inEngine)continue;
                var name=Regex.Match(line,@"^\s*(GUIController|RenderDevice)\s*=",ignoreCase);
                if(!name.Success)continue;
                string key=name.Groups[1].Value;
                var setting=Regex.Match(line,@"^\s*\w+\s*=\s*(""?)("+ClassName+@")\1\s*(?:;.*)?$");
                if(!setting.Success || keys.ContainsKey(key))
                    throw new InvalidDataException("Invalid or duplicate setting in UT2004.ini [Engine.Engine] "+key+".");
                keys.Add(key,new IniEntry {Line=i,Value=setting.Groups[2]});
            }
            if(sections!=1 || keys.Count!=2)
                throw new InvalidDataException("UT2004.ini requires exactly one [Engine.Engine] section with GUIController and RenderDevice.");

            bool first=saved.Count==0, changed=false;
            foreach(string key in new[]{"GUIController","RenderDevice"}) {
                var entry=keys[key];
                var value=entry.Value;
                string target=key=="GUIController"?"VulkanMenu.MenuController":"VulkanDrv.VulkanRenderDevice";
                bool active=value.Value.Equals(target,StringComparison.OrdinalIgnoreCase);
                if(first) {
                    if(active)throw new InvalidDataException("UT2004.ini already refers to Vulkan. The original "+key+" value is unknown.");
                    saved.Add(key,value.Value);
                }
                if(installing) {
                    // Register the menu. The player chooses the renderer in game.
                    if(key=="RenderDevice" || active)continue;
                    if(!value.Value.Equals(saved[key],StringComparison.OrdinalIgnoreCase))
                        throw new InvalidDataException("A different GUIController is active. It will remain unchanged.");
                } else if(!active)continue;
                string line=lines[entry.Line];
                lines[entry.Line]=line.Substring(0,value.Index)+(installing?target:saved[key])+
                                  line.Substring(value.Index+value.Length);
                changed=true;
            }
            if(!changed)return null;
            string text=string.Concat(lines);
            byte[] result=new byte[start+encoding.GetByteCount(text)];
            Buffer.BlockCopy(raw,0,result,0,start);
            encoding.GetBytes(text,0,text.Length,result,start);
            return result;
        }
    }
}
