using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.Threading.Tasks;
using System.Windows.Forms;

[assembly: System.Reflection.AssemblyTitle("Vulkan for UT2K4")]
[assembly: System.Reflection.AssemblyProduct("Vulkan for UT2K4")]

namespace Hamm {
    sealed partial class LaunchWindow : DarkForm {
        const int W=900,H=692;
        internal const string Caption="Vulkan for UT2K4";
        const int CardTop=188, CardStep=105;
        readonly string root;
        readonly Dictionary<Control,Rectangle> layout=new Dictionary<Control,Rectangle>();
        readonly TextBox location=new TextBox();
        readonly ToolTip tip=new ToolTip();
        readonly Component[] components=Component.List();
        readonly Tile[] install,remove;
        readonly Tile browse,refresh,launch,launchLab,checkUpdates,patchInfo,viewLog;
        GameBuild gameBuild;
        string status="", game="";
        Activity activity;
        bool error,busy,localUpgrade,unverified;
        int inspection;
        float zoom=1;
        int left,top;
        Font pathFont;

        public LaunchWindow(string folder) {
            root=folder;
            SuspendLayout();
            Text=Caption; BackColor=Ink.Bg; DoubleBuffered=true;
            AutoScaleMode=AutoScaleMode.None;
            FormBorderStyle=FormBorderStyle.FixedSingle;
            MaximizeBox=false;
            StartPosition=FormStartPosition.CenterScreen;
            SetStyle(ControlStyles.ResizeRedraw,true);
            Icon=Icon.ExtractAssociatedIcon(Application.ExecutablePath);
            checkUpdates=ButtonAt("Check for updates",574,28,186,40,delegate {
                if(!busy)Updates.Check(this,Installer.GameRoot(location.Text));
            },"header");
            ButtonAt("About",772,28,97,40,delegate {
                using(var dialog=PanelDialog.About(zoom,Icon))dialog.ShowDialog(this);
            },"header");
            patchInfo=ButtonAt("Patch info",711,84,158,30,delegate {
                using(var dialog=PanelDialog.PatchInfo(gameBuild,zoom,Icon))dialog.ShowDialog(this);
            });
            tip.SetToolTip(patchInfo,"Check your UT2004 version and find the supported OldUnreal patch.");
            location.BorderStyle=BorderStyle.None;
            location.BackColor=Ink.Card;
            location.ForeColor=Ink.White;
            location.AccessibleName="UT2004 game folder";
            location.Text=Installer.FindGame(root);
            location.TextChanged+=delegate{ ValidatePath(); };
            location.Leave+=delegate { location.SelectionStart=0; location.SelectionLength=0; location.ScrollToCaret(); };
            tip.SetToolTip(location,@"Select the folder containing System\UT2004.exe.");
            Add(location,49,133,630,24);
            browse=ButtonAt("Browse…",711,120,158,46,Choose);
            install=new Tile[components.Length];
            remove=new Tile[components.Length];
            for(int i=0;i<components.Length;i++) {
                Component item=components[i];
                int y=CardTop+25+i*CardStep;
                if(item.Id=="Lab") {
                    launchLab=ButtonAt("Launch Lab",410,y,132,43,LaunchGame,"install");
                    launchLab.AccessibleName="Launch DM-VulkanLab";
                    launchLab.AccessibleDescription="Play a local DeathMatch against three bots.";
                    tip.SetToolTip(launchLab,launchLab.AccessibleDescription);
                }
                install[i]=ButtonAt("Install",554,y,137,43,delegate{ Apply(item,false); },"install");
                remove[i]=ButtonAt("Uninstall",703,y,146,43,delegate{ Apply(item,true); },"remove");
                remove[i].AccessibleName="Uninstall "+item.Title;
                tip.SetToolTip(remove[i],"Only unchanged files installed by this installer will be removed.");
            }
            refresh=ButtonAt("Refresh",505,622,99,43,delegate{ ValidatePath(); });
            viewLog=ButtonAt("View log",615,622,99,43,ShowLog);
            launch=ButtonAt("Launch game",726,622,143,43,LaunchGame,"play");
            Shown+=delegate{ RefreshInstallation(); };
            ValidatePath();
            ResumeLayout(false);
            float dpi;
            using(var g=CreateGraphics())dpi=g.DpiX/96f;
            Rectangle screen=Screen.FromPoint(Cursor.Position).WorkingArea;
            float limit=Math.Min((screen.Width-32f)/W,(screen.Height-72f)/H);
            ClientSize=Dimensions(Math.Min(dpi,limit));
            Arrange();
            ActiveControl=browse;
        }

        static Size Dimensions(float scale) { return new Size((int)(scale*W),(int)(scale*H)); }

        void Add(Control control,int x,int y,int w,int h) {
            control.TabIndex=layout.Count;
            layout.Add(control,new Rectangle(x,y,w,h)); Controls.Add(control);
        }
        Tile ButtonAt(string label,int x,int y,int w,int h, EventHandler callback,string kind="command") {
            var control=new Tile(label,kind);
            control.Click+=callback;
            Add(control,x,y,w,h);
            return control;
        }
        protected override void OnResize(EventArgs e) {
            base.OnResize(e);
            if(launch!=null && WindowState!=FormWindowState.Minimized) Arrange();
        }

        void Arrange() {
            if(ClientSize.Width<20||ClientSize.Height<20) return;
            zoom=Math.Min(ClientSize.Width/(float)W,ClientSize.Height/(float)H);
            left=(int)((ClientSize.Width-W*zoom)/2);
            top=(int)((ClientSize.Height-H*zoom)/2);
            SuspendLayout();
            // WinForms keeps the original Font when assigned an equal instance.
            // Reuse it until the scale actually changes, including before handle creation.
            float fontSize=15*zoom;
            if(pathFont==null || pathFont.Size!=fontSize) {
                var old=pathFont;
                pathFont=new Font("Segoe UI",fontSize,GraphicsUnit.Pixel);
                location.Font=pathFont;
                if(old!=null)old.Dispose();
            }
            foreach(var pair in layout) {
                var t=pair.Key as Tile;
                if(t!=null) t.Zoom=zoom;
                var r=pair.Value;
                pair.Key.SetBounds(left+(int)Math.Round(r.X*zoom),top+(int)Math.Round(r.Y*zoom),
                    (int)Math.Round(r.Width*zoom),(int)Math.Round(r.Height*zoom));
            }
            ResumeLayout(false);
            Invalidate(true);
        }


        void Choose(object sender,EventArgs e) {
            using(var f=new OpenFileDialog()) {
                f.Title="Select UT2004.exe in the System folder"; f.Filter="Unreal Tournament 2004|UT2004.exe";
                f.CheckFileExists=true;f.RestoreDirectory=true;f.FileName="UT2004.exe";
                string initial=Installer.GameRoot(location.Text);
                if(initial!="")f.InitialDirectory=Path.Combine(initial,"System");
                if(f.ShowDialog(this)!=DialogResult.OK) return;
                var game=Installer.GameRoot(f.FileName);
                if(game=="")Report("Please select UT2004.exe in the System folder.",true);
                else location.Text=game;
            }
        }


        void Report(string text,bool failure) {
            error=failure;
            status=text.Replace("\r"," ").Replace("\n"," ").Trim();
            Invalidate();
        }

        void LaunchGame(object sender,EventArgs e) {
            if(busy)return;
            string target=Installer.GameRoot(location.Text);
            if(target=="" || target!=game) {ValidatePath();return;}
            bool lab=sender==launchLab;
            if(lab && !Installer.LabReady(target,Installer.NonEmpty)) {
                RefreshInstallation();
                Report("Install the test map and textures to launch Vulkan Lab.",true);
                return;
            }
            try {
                using(Process.Start(Installer.GameCommand(target,lab))) {}
                Report(lab?"DM-VulkanLab started.":"UT2004 started.",false);
            } catch(Exception ex) {
                activity=new Activity(Outcome.Failure,"Could not start UT2004",ex.Message,target);
                Report("Could not start UT2004. See the log for details.",true);
            }
        }

        void ValidatePath() {
            if(busy)return;
            RefreshInstallation();
            if(game=="")Report(@"Select the folder containing System\UT2004.exe.",true);
            else Report("Close UT2004 and UnrealEd before making changes.",false);
        }

        void UpdateButtons() {
            location.ReadOnly=busy;
            viewLog.Enabled=browse.Enabled=refresh.Enabled=checkUpdates.Enabled=!busy;
            patchInfo.Enabled=!busy && (game=="" || gameBuild!=null);
            patchInfo.AccessibleDescription=gameBuild==null?"UT2004 patch requirements":gameBuild.Label+". "+gameBuild.Advice;
            launch.Enabled=!busy && game!="";
            launchLab.Enabled=!busy && Installer.LabReady(game,Installer.NonEmpty);
            for(int i=0;i<components.Length;i++) {
                var item=components[i];
                bool upgrade=item.Id=="Driver" && localUpgrade;
                install[i].Text=upgrade?"Update":item.LegacyLab?"Upgrade":item.BackupOffered?"Install…":"Install";
                install[i].AccessibleName=install[i].Text+" "+item.Title;
                bool compatible=item.Id!="Driver" || (gameBuild!=null && gameBuild.Compatible);
                install[i].Enabled=!busy && compatible && (item.CanInstall || upgrade);
                remove[i].Enabled=!busy && item.CanRemove;
                install[i].AccessibleDescription=remove[i].AccessibleDescription=
                    (item.Id=="Driver"?"Experimental. ":"")+item.Description+" "+item.State;
            }
            Invalidate(true);
        }

        void DisplayVersion(Component driver,string version) {
            unverified=driver.Owned && version=="NONE";
            localUpgrade=driver.Present && driver.Owned && driver.Available &&
                         version!="NONE" && Updates.CanUpdate(version);
            if(driver.Present && driver.Owned) {
                driver.State=version=="NONE"?"Installation not verified":
                    version=="LEGACY"?"Installed · Legacy version":"Installed · v"+version;
                if(localUpgrade)driver.State+="   →   Update to v"+Updates.VersionText;
            }
            UpdateButtons();
        }

        internal async void RefreshInstallation() {
            if(busy || IsDisposed)return;
            int request=++inspection;
            string target=game=Installer.GameRoot(location.Text);
            gameBuild=null;
            localUpgrade=unverified=false;
            foreach(var item in components)item.Inspect(root,target,Installer.NonEmpty);
            var driver=components[0];
            bool inspect=Visible && driver.Present && driver.CanRemove;
            if(inspect)driver.State="Checking installed version…";
            UpdateButtons();
            if(!Visible || target=="")return;
            try {
                // Discard results from a previous path if the user browses or types again.
                await Task.Delay(200);
                if(request!=inspection || IsDisposed)return;
                var build=await Task.Run(()=>LocalInstall.InspectGame(target));
                if(request!=inspection || IsDisposed)return;
                gameBuild=build;
                if(!build.Compatible && !error)Report("Open Patch info to check UT2004 compatibility.",true);
                UpdateButtons();
                if(!inspect)return;
                string result=await Task.Run(()=>Updates.Installed(target));
                if(request!=inspection || IsDisposed)return;
                DisplayVersion(driver,result);
            } catch(Exception ex) {
                if(request!=inspection || IsDisposed)return;
                if(gameBuild==null)gameBuild=new GameBuild("UT2004  ·  Check failed","Check the game folder, then click Refresh.");
                unverified=true;
                driver.State="Could not verify installation · See log";
                activity=new Activity(Outcome.Warning,"Could not verify installation",ex.Message,target);
                UpdateButtons();
            }
        }

        async void Apply(Component item,bool uninstall) {
            if(busy)return;
            if(game=="" || game!=Installer.GameRoot(location.Text)) {ValidatePath();return;}
            if(!uninstall && item.Id=="Driver" && (gameBuild==null || !gameBuild.Compatible))return;
            string target=game;
            bool upgrade=!uninstall && item.Id=="Driver" && localUpgrade;
            item.Inspect(root,target,Installer.NonEmpty);
            if(uninstall?!item.CanRemove:upgrade?!(item.Present && item.Owned && item.Available):!item.CanInstall) {
                ValidatePath();
                return;
            }
            ++inspection;
            busy=true;
            UpdateButtons();
            string action=uninstall?"Uninstalling":upgrade?"Updating":"Installing";
            string backups="";
            try {
                if(uninstall) {
                    var ask=new Activity(Outcome.Warning,"Uninstall "+item.Title+"?",
                        "Only files installed by this app will be removed. Modified files and existing backups will stay in the game folder.",target);
                    if(!await new ActivityDialog(ask,zoom,Icon,"Uninstall").Present(this))return;
                }
                Report(action+" "+item.Title+"…",false);
                string log=status+Environment.NewLine+target+Environment.NewLine;
                activity=new Activity(Outcome.Info,status,"Please keep UT2004 and UnrealEd closed.",target);
                if(upgrade) {
                    await Task.Run(delegate {
                        Updates.Apply(target);
                        if(Updates.Installed(target)!=Updates.VersionText)
                            throw new IOException("Could not verify the updated driver version.");
                    });
                } else {
                    Func<string,bool> confirm=null;
                    if(!uninstall && item.Id=="Driver")confirm=paths=>{
                        var ask=new Activity(Outcome.Backup,"Back up existing files",
                            "We found Vulkan files from another installation. We'll save the originals in the System folder with these names, then install the driver and menu.",target,"",paths);
                        var choice=(Task<bool>)Invoke(new Func<Task<bool>>(()=>
                            new ActivityDialog(ask,zoom,Icon,"Back up & install").Present(this)));
                        if(!choice.GetAwaiter().GetResult())return false;
                        backups=paths;
                        return true;
                    };
                    log+=await Task.Run(()=>Installer.Run(root,uninstall?"Uninstall":"Install",item.Id,target,confirm));
                }
                item.Inspect(root,target,Installer.NonEmpty);
                if(uninstall?item.Owned:!item.Present)
                    throw new IOException("The final file check failed.");
                string title=item.Title+(uninstall?" uninstalled":upgrade?" updated to v"+Updates.VersionText:" installed");
                string message=uninstall?"The installer removed the files it managed.":
                    item.Id=="Driver"?"Choose Vulkan in Settings → Display → Render Device in UT2004.":"You can now launch UT2004.";
                bool kept=uninstall && (item.BackupOffered || item.Present);
                if(kept)message=item.BackupOffered?
                    "Modified files were kept. Choose Install to back them up and reinstall the driver.":"Modified or unmanaged files were kept.";
                if(backups!="")message="Your originals are safe in the System folder. "+message;
                Report(kept?"Modified files kept. See the log.":backups!=""?"Driver installed. Backups saved in System.":title+".",false);
                activity=new Activity(kept?Outcome.Warning:Outcome.Success,title,message,target,
                    log+Environment.NewLine+status,backups);
            } catch(OperationCanceledException ex) {
                Report("Installation cancelled. No files changed.",false);
                activity=new Activity(Outcome.Info,"Installation cancelled",ex.Message,target);
            } catch(Exception ex) {
                activity=new Activity(Outcome.Failure,item.Title+" · "+(uninstall?"Uninstall":upgrade?"Update":"Install")+" failed",ex.Message,target);
                Report(action+" "+item.Title+" failed. See the log.",true);
            } finally {busy=false;RefreshInstallation();}
        }

        async void ShowLog(object sender,EventArgs e) {
            var current=activity??(components[0].BackupOffered?
                new Activity(Outcome.Info,"Existing Vulkan files found","Choose Install to review a backup of the existing files before installing the driver.",game):
                new Activity(error?Outcome.Warning:Outcome.Info,error?"Check your setup":"No changes yet",status,game));
            await new ActivityDialog(current,zoom,Icon).Present(this);
        }

        protected override void OnFormClosing(FormClosingEventArgs e) {
            // Local actions set busy. The online updater disables its owner
            // until the in-process transaction and cleanup have finished.
            if((busy || !Enabled) && e.CloseReason==CloseReason.UserClosing) {
                e.Cancel=true;
            }
            base.OnFormClosing(e);
        }

        protected override void Dispose(bool disposing) {
            if(disposing) {
                tip.Dispose();
            }
            base.Dispose(disposing);
            if(disposing && pathFont!=null) {
                pathFont.Dispose();
                pathFont=null;
            }
        }


        internal void PaintHeaderBehind(Graphics g,Point origin) {
            var state=g.Save();
            g.TranslateTransform(left-origin.X,top-origin.Y);
            g.ScaleTransform(zoom,zoom);
            g.SmoothingMode=SmoothingMode.AntiAlias;
            Ink.Landscape(g,W);
            g.Restore(state);
        }

        protected override void OnPaint(PaintEventArgs e) {
            base.OnPaint(e);
            var g=e.Graphics;
            PaintHeaderBehind(g,Point.Empty);
            g.TranslateTransform(left,top);g.ScaleTransform(zoom,zoom);
            g.SmoothingMode=SmoothingMode.AntiAlias;
            g.TextRenderingHint=System.Drawing.Text.TextRenderingHint.AntiAliasGridFit;
            Ink.Symbol(g,33,27,"logo");
            Ink.Label(g,Caption,103,13,540,45,31,Ink.White,true);
            Ink.Label(g,"Unreal Tournament 2004   ·   Windows x64",104,54,438,23,14,Ink.Grey);
            Ink.Box(g,375,23,101,28,13,Color.FromArgb(25,57,58),Color.FromArgb(54,118,108));
            Ink.Label(g,"v"+Updates.VersionText,375,23,101,28,14,Ink.Mint,true,true);
            Ink.Label(g,"GAME FOLDER",32,88,120,23,13,Ink.Grey,true);
            if(game!="") {
                string text=gameBuild==null?"Checking UT2004 version…":gameBuild.Label;
                var tone=gameBuild==null?Ink.Grey:gameBuild.Compatible?Ink.Mint:Ink.Hint;
                Ink.Label(g,text,155,88,540,23,14,tone,true);
            }
            Ink.Box(g,31,120,667,46,8,Ink.Card,location.Focused?Ink.Mint:Ink.Line);
            for(int i=0;i<components.Length;i++) {
                int y=CardTop+i*CardStep;
                Component item=components[i];
                Ink.Box(g,31,y,838,94,11,Ink.Card,Ink.Line);
                Ink.Symbol(g,50,y+23,item.Id);
                Ink.Label(g,item.Title,112,y+6,420,30,19,Ink.White,true);
                if(item.Id=="Driver") {
                    Ink.Box(g,350,y+9,113,25,12,Color.FromArgb(49,39,35),Color.FromArgb(104,75,58));
                    Ink.Label(g,"Experimental",350,y+9,113,25,13,Ink.Hint,true,true);
                }
                int textWidth=item.Id=="Lab"?290:426;
                Ink.Label(g,item.Description,112,y+37,textWidth,22,14.3f,Ink.Grey);
                var tone=item.Id=="Driver" && (unverified || item.BackupOffered)?Ink.Hint:
                    item.Present && item.Owned?Ink.Mint:Ink.Grey;
                Ink.Label(g,item.State,112,y+60,textWidth,23,13.7f,tone,true);
            }
            using(var dot=new SolidBrush(error?Ink.Hint:busy?Color.SkyBlue:Ink.Mint))g.FillEllipse(dot,34,639,8,8);
            Ink.Label(g,status,55,625,437,36,14.5f,error?Ink.Hint:Ink.Grey);
        }

        // Draw into an already occupied surface, as the WinForms double
        // buffer does when a sibling was painted immediately beforehand.
        bool CheckHeaderPaint(Tile button) {
            using(var a=new Bitmap(button.Width,button.Height))
            using(var b=new Bitmap(button.Width,button.Height)) {
                foreach(var image in new[]{a,b}) {
                    using(var g=Graphics.FromImage(image)) {
                        g.Clear(image==a?Color.Magenta:Color.Lime);
                        using(var args=new PaintEventArgs(g,button.ClientRectangle))
                            InvokePaint(button,args);
                    }
                }
                int textPixels=0;
                for(int y=0;y<a.Height;y++)
                    for(int x=0;x<a.Width;x++) {
                        var c=a.GetPixel(x,y);
                        if(c.ToArgb()!=b.GetPixel(x,y).ToArgb())return false;
                        if(c.R>180 && c.G>180 && c.B>180)textPixels++;
                    }
                return textPixels>10;
            }
        }

        static int CheckStartup() {
            int check=Installer.Check();
            if(check!=0)return check;
            Application.SetUnhandledExceptionMode(UnhandledExceptionMode.ThrowException);
            using(var window=new LaunchWindow(AppDomain.CurrentDomain.BaseDirectory)) {
                if(window.FormBorderStyle!=FormBorderStyle.FixedSingle || window.MaximizeBox)return 10;
                var cards=new[]{window.install[0],window.remove[0],window.install[1],window.remove[1],
                                window.install[2],window.remove[2],window.launchLab,window.install[3],window.remove[3],window.refresh};
                for(int i=1;i<cards.Length;i++)
                    if(cards[i].TabIndex<=cards[i-1].TabIndex)return 28;
                window.location.Text="";
                foreach(float scale in new[]{.84f,1f,1.25f,2f,1f}) {
                    window.ClientSize=Dimensions(scale);
                    window.Arrange();window.Arrange();
                    if(window.install[2].Bottom>=window.launchLab.Top || window.launchLab.Top!=window.install[3].Top ||
                       window.launchLab.Right>=window.install[3].Left || window.launchLab.Bottom>=window.refresh.Top)return 29;
                    foreach(var control in window.layout.Keys) {
                        var tile=control as Tile;
                        if(tile!=null && tile.Kind=="header" && !window.CheckHeaderPaint(tile))return 15;
                    }
                    if(!Object.ReferenceEquals(window.location.Font,window.pathFont))return 11;
                    if(window.location.Handle==IntPtr.Zero || window.location.Font.GetHeight()<=0)return 12;
                    if(window.launch.Enabled || window.launchLab.Enabled ||
                       Array.Exists(window.install,t=>t.Enabled) || Array.Exists(window.remove,t=>t.Enabled))return 13;
                    using(var about=PanelDialog.About(scale,window.Icon)) {
                        var website=about.Controls[1] as LinkLabel;
                        var repo=about.Controls[2] as LinkLabel;
                        if(website==null || website.Tag as string!=PanelDialog.Website ||
                           repo==null || repo.Tag as string!=PanelDialog.Repository)return 14;
                    }
                    using(var info=PanelDialog.PatchInfo(GameBuild.Supported,scale,window.Icon)) {
                        var urls=new HashSet<string>();
                        foreach(Control c in info.Controls)if(c is LinkLabel)urls.Add(c.Tag as string);
                        if(!urls.SetEquals(new[]{PanelDialog.SupportedPatch,PanelDialog.Patches,
                            PanelDialog.Repository+"/releases"}))return 31;
                    }
                }
                // Simulate an existing, installer-owned installation.
                var driver=window.components[0];
                window.gameBuild=GameBuild.Supported;
                driver.Inspect(window.root,@"T:\Game",file=>true);
                window.DisplayVersion(driver,Updates.VersionText);
                if(window.install[0].Enabled || !driver.State.Contains(Updates.VersionText))return 20;
                window.DisplayVersion(driver,"LEGACY");
                if(window.install[0].Enabled!=Updates.CanUpdate("LEGACY") ||
                    window.install[0].Text!=(Updates.CanUpdate("LEGACY")?"Update":"Install"))return 21;
                window.gameBuild=new GameBuild("UT2004 3369","Update required");
                window.UpdateButtons();
                if(window.install[0].Enabled || !window.remove[0].Enabled || !window.patchInfo.Enabled)return 30;
                driver.Inspect(window.root,@"T:\Game",file=>!file.EndsWith(".dat"));
                window.DisplayVersion(driver,"LEGACY");
                if(window.install[0].Enabled || window.remove[0].Enabled)return 22;
                window.gameBuild=GameBuild.Supported;
                window.UpdateButtons();
                if(!window.install[0].Enabled || window.install[0].Text!="Install…" || window.remove[0].Enabled)return 32;
            }
            return 0;
        }

        [STAThread]
        public static int Main(string[] args) {
            // Preserve the installation tool's explicit command-line operations
            // for local testing. The package always comes from beside this EXE.
            if(args.Length>0 && args[0]=="-Mode") {
                bool backup=args.Length==7 && args[6]=="-BackupExisting";
                if((args.Length!=6 && args.Length!=7) || args[2]!="-Component" ||
                   args[4]!="-Game" || (args.Length==7 && !backup && args[6]!="-Reinstall"))return 9;
                try {
                    string result=LocalInstall.Run(AppDomain.CurrentDomain.BaseDirectory,
                        args[1],args[3],args[5],args.Length==7 && !backup,backup?new Func<string,bool>(paths=>true):null);
                    Console.WriteLine(result);
                    return 0;
                } catch(Exception e) {
                    Console.Error.WriteLine(e.Message);
                    return 1;
                }
            }
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            if(args.Length==1 && (args[0]=="--selftest" || args[0]=="-selftest"))return CheckStartup();
            if(args.Length!=0)return 9;
            using(var main=new LaunchWindow(AppDomain.CurrentDomain.BaseDirectory))Application.Run(main);
            return 0;
        }
    }
}
