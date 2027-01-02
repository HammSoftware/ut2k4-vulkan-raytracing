using System;
using System.IO;
using System.IO.Compression;
using System.Net;
using System.Net.Http;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows.Forms;

namespace Hamm {
    // All changes to the game, including local and online upgrades, use the
    // same local transaction and ownership checks.
    internal static class Updates {
        const string Repo="HammSoftware/ut2k4-vulkan-raytracing";
        const string Api="https://api.github.com/repos/"+Repo+"/releases/latest";
        const string Releases="https://github.com/"+Repo+"/releases/download/";
        const string Prefix="Vulkan for UT2K4/";
        const int MaxBytes=128*1024*1024;
        static readonly string Root=AppDomain.CurrentDomain.BaseDirectory;
        internal static readonly string VersionText=Assembly.GetExecutingAssembly().GetName().Version.ToString(3);

        internal static Version Parse(string input) {
            return LocalInstall.ParseVersion(input,"Invalid release version.");
        }
        internal static bool CanUpdate(string installed) {
            return installed=="LEGACY" || (installed!="NONE" && Parse(installed)<Parse(VersionText));
        }
        internal static string Installed(string game) {
            if(String.IsNullOrEmpty(game))return "NONE";
            string value=Installer.Run(Root,"Status","Driver",game);
            if(value!="NONE" && value!="LEGACY")Parse(value);
            return value;
        }
        internal static void Apply(string game) {
            if(!CanUpdate(Installed(game)))throw new InvalidOperationException("No local upgrade available.");
            if(Parse(File.ReadAllText(Path.Combine(Root,"VERSION")).TrimEnd('\r','\n'))!=Parse(VersionText))
                throw new InvalidDataException("The selected package does not match this installer.");
            Installer.Run(Root,"Update","Driver",game);
        }
        public class Release {
            public string tag_name {get;set;}
            public bool draft {get;set;}
            public bool prerelease {get;set;}
            public Asset[] assets {get;set;}
        }
        public class Asset {
            public string name {get;set;}
            public string digest {get;set;}
            public long size {get;set;}
            public string browser_download_url {get;set;}
            internal string Version;
        }
        internal static Asset ReadRelease(string json) {
            var r=new JavaScriptSerializer {MaxJsonLength=1024*1024, RecursionLimit=16}.Deserialize<Release>(json);
            if(r==null||r.draft||r.prerelease||r.assets==null||String.IsNullOrEmpty(r.tag_name)||r.tag_name[0]!='v')
                throw new InvalidDataException("This is not a stable release.");
            var version=Parse(r.tag_name.Substring(1)).ToString(3);
            string file="Vulkan-for-UT2K4-v"+version+"-Win64.zip";
            Asset found=null;
            foreach(var asset in r.assets){
                if(asset==null||asset.name!=file)continue;
                if(found!=null||asset.browser_download_url!=Releases+r.tag_name+"/"+file||
                    asset.size<1||asset.size>MaxBytes||!Regex.IsMatch(asset.digest??"",@"\Asha256:[0-9a-f]{64}\z"))
                    throw new InvalidDataException("The release asset or its GitHub SHA-256 digest is invalid.");
                asset.Version=version;
                found=asset;
            }
            if(found==null)throw new InvalidDataException("The release does not contain "+file+".");
            return found;
        }
        // Only three fixed paths are copied. The tagged version and binary
        // metadata must match even when the ZIP itself passed the digest check.
        internal static void Stage(Asset a,byte[] content,string directory) {
            using(var sha=SHA256.Create()){
                if(content.LongLength!=a.size || "sha256:"+BitConverter.ToString(sha.ComputeHash(content)).Replace("-","").ToLowerInvariant()!=a.digest)
                    throw new InvalidDataException("Download verification failed. Nothing was installed.");
            }
            using(var zip=new ZipArchive(new MemoryStream(content,false),ZipArchiveMode.Read)){
                if(zip.Entries.Count>128)throw new InvalidDataException("Too many files in the release.");
                foreach(string file in new[]{"VERSION","Driver/VulkanDrv.dll","Driver/VulkanMenu.u"}){
                    ZipArchiveEntry entry=null;
                    foreach(var item in zip.Entries)if(item.FullName==Prefix+file){
                        if(entry!=null)throw new InvalidDataException("Duplicate file in the release.");
                        entry=item;
                    }
                    if(entry==null||entry.Length<1||entry.Length>(file=="VERSION"?64:32*1024*1024))
                        throw new InvalidDataException("Missing or invalid "+file+".");
                    var output=Path.Combine(directory,file);
                    using(var stream=entry.Open())
                    using(var target=new FileStream(output,FileMode.CreateNew,FileAccess.Write,FileShare.None)){
                        byte[] buffer=new byte[65536];
                        int n;
                        while((n=stream.Read(buffer,0,buffer.Length))>0){
                            if(target.Length+n>entry.Length)throw new InvalidDataException("Unexpected file size.");
                            target.Write(buffer,0,n);
                        }
                        if(target.Length!=entry.Length)throw new InvalidDataException("Incomplete download.");
                    }
                }
            }
            var binary=System.Diagnostics.FileVersionInfo.GetVersionInfo(Path.Combine(directory,@"Driver\VulkanDrv.dll"));
            if(File.ReadAllText(Path.Combine(directory,"VERSION")).TrimEnd('\r','\n')!=a.Version ||
                binary.ProductVersion!=a.Version || binary.FileVersion!=a.Version)
                throw new InvalidDataException("The downloaded driver version does not match its tag.");
        }
        static void Upgrade(string game,Asset release,byte[] data) {
            string dir=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                "Vulkan for UT2K4","Updates",Guid.NewGuid().ToString("N"));
            string driver=Path.Combine(dir,"Driver");
            Directory.CreateDirectory(driver);
            try {
                Stage(release,data,dir);
                Installer.Run(dir,"Update","Driver",game);
                if(Installed(game)!=release.Version)throw new IOException("Unable to confirm the installed driver version.");
            } finally {
                try {
                    foreach(var file in new[]{"VERSION",@"Driver\VulkanDrv.dll",@"Driver\VulkanMenu.u"})
                        File.Delete(Path.Combine(dir,file));
                    Directory.Delete(driver); Directory.Delete(dir);
                } catch(IOException) {} catch(UnauthorizedAccessException) {}
            }
        }
        static HttpClientHandler CreateHandler(SecurityProtocolType defaults) {
            var handler=new HttpClientHandler {AllowAutoRedirect=false,UseCookies=false};
            // A standalone .NET Framework executable can inherit SSL 3 / TLS 1.0.
            // Keep modern OS defaults intact. Only this client's legacy fallback
            // needs TLS 1.2, with normal Windows certificate validation.
            const SecurityProtocolType legacy=SecurityProtocolType.Ssl3 | SecurityProtocolType.Tls |
                                              SecurityProtocolType.Tls11;
            if(defaults!=SecurityProtocolType.SystemDefault && (defaults & ~legacy)==0)
                handler.SslProtocols=System.Security.Authentication.SslProtocols.Tls12;
            return handler;
        }
        static Task<byte[]> Fetch(string url,int limit,bool metadata,CancellationToken cancel) {
            return Download(CreateHandler(ServicePointManager.SecurityProtocol),url,limit,metadata,cancel);
        }
        static async Task<byte[]> Download(HttpMessageHandler handler,string url,int limit,bool metadata,CancellationToken cancel) {
            using(var client=new HttpClient(handler)){
                client.DefaultRequestHeaders.UserAgent.ParseAdd("Vulkan-for-UT2K4/"+VersionText);
                var uri=new Uri(url);
                for(int hop=0;hop<4;++hop){
                    using(var result=await client.GetAsync(uri,HttpCompletionOption.ResponseHeadersRead,cancel).ConfigureAwait(false)){
                        if(metadata && result.StatusCode==HttpStatusCode.NotFound)return null;
                        if(!metadata && ((int)result.StatusCode==302 || (int)result.StatusCode==307)){
                            uri=result.Headers.Location;
                            if(uri==null||!uri.IsAbsoluteUri||uri.Scheme!="https"||!uri.IsDefaultPort||
                               uri.UserInfo!=""||uri.Host!="release-assets.githubusercontent.com")
                                throw new IOException("Unexpected GitHub download redirect.");
                            continue;
                        }
                        if(!result.IsSuccessStatusCode)
                            throw new IOException("GitHub returned HTTP "+(int)result.StatusCode+". Please try again later.");
                        if(result.Content.Headers.ContentLength>limit)throw new IOException("Response is too large.");
                        using(var source=await result.Content.ReadAsStreamAsync().ConfigureAwait(false))
                        using(var buffer=new MemoryStream()){
                            var bytes=new byte[65536];
                            int n;
                            while((n=await source.ReadAsync(bytes,0,bytes.Length,cancel).ConfigureAwait(false))!=0){
                                if(buffer.Length+n>limit)throw new IOException("Response is too large.");
                                buffer.Write(bytes,0,n);
                            }
                            return buffer.ToArray();
                        }
                    }
                }
            }
            throw new IOException("Too many redirects.");
        }
        static void Notice(Form owner,string message) {
            MessageBox.Show(owner,message,"Driver updates",MessageBoxButtons.OK,MessageBoxIcon.Information);
        }
        internal static async void Check(Form parent,string game) {
            if(!parent.Enabled)return;
            parent.Enabled=false;
            var caption=parent.Text;
            try {
                parent.Text="Checking GitHub Releases…";
                var installed=await Task.Run(()=>Installed(game));
                byte[] json;
                using(var timer=new CancellationTokenSource(15000))
                    json=await Fetch(Api,1024*1024,true,timer.Token);
                if(parent.IsDisposed)return;
                if(json==null){
                    Notice(parent,"No public release was found on GitHub. You can still install or update from this local package.");
                    return;
                }
                var release=ReadRelease(Encoding.UTF8.GetString(json));
                var latest=Parse(release.Version);
                if(!String.IsNullOrEmpty(game)) {
                    var build=await Task.Run(()=>LocalInstall.InspectGame(game));
                    if(!build.Compatible) {
                        Notice(parent,"Latest driver: v"+release.Version+".\n\n"+build.Label+"\n"+build.Advice+
                            "\nOpen Patch info for download links.");
                        return;
                    }
                }
                if(installed=="NONE"){
                    Notice(parent,"Latest release: v"+release.Version+".\nInstall the driver from a local package first.");
                    return;
                }
                if(installed!="LEGACY" && Parse(installed)>=latest){
                    Notice(parent,"Installed driver: v"+installed+".\nNo newer stable driver is available.");
                    return;
                }
                if(Parse(VersionText)>=latest){
                    Notice(parent,"The included driver is at least as recent as the latest stable release. Use Update in the driver row.");
                    return;
                }
                string old=installed=="LEGACY"?"Unversioned":("v"+installed);
                if(MessageBox.Show(parent,"Update the driver and its in-game menu from "+old+" to v"+release.Version+
                    "?\n\nDownload from GitHub: "+Math.Ceiling(release.size/1048576d)+" MB.\nClose UT2004 and UnrealEd first. Your renderer selection, test map and optional runtimes will stay unchanged.",
                    "Driver update",MessageBoxButtons.YesNo,MessageBoxIcon.Question,MessageBoxDefaultButton.Button2)!=DialogResult.Yes)return;
                parent.Text="Downloading and verifying v"+release.Version+"…";
                byte[] data;
                using(var timer=new CancellationTokenSource(120000))
                    data=await Fetch(release.browser_download_url,(int)release.size,false,timer.Token);
                parent.Text="Updating driver…";
                await Task.Run(()=>Upgrade(game,release,data));
                Notice(parent,"Driver and menu updated to v"+release.Version+".");
            } catch(OperationCanceledException) {
                if(!parent.IsDisposed)Notice(parent,"The update check or download timed out.");
            } catch(Exception e) {
                if(!parent.IsDisposed)MessageBox.Show(parent,e.Message,"Update unavailable",MessageBoxButtons.OK,MessageBoxIcon.Warning);
            } finally {
                if(!parent.IsDisposed){
                    parent.Enabled=true;
                    parent.Text=caption;
                    var launcher=parent as LaunchWindow;
                    if(launcher!=null)launcher.RefreshInstallation();
                }
            }
        }
    }
}
