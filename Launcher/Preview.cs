using System;
using System.IO;
using System.Drawing;
using System.Windows.Forms;

namespace Hamm {

    // Synthetic file inventory for artwork only. This file is excluded from the installer.
    sealed partial class LaunchWindow {
        internal void PreviewState(bool installed,GameBuild build) {
            location.Text=@"C:\Games\Unreal Tournament 2004";
            game=location.Text;
            gameBuild=build;
            foreach(var item in components)
                item.Inspect(root,game,file=>file.StartsWith(root) || (installed && item.Id=="Driver"));
            DisplayVersion(components[0],installed?"LEGACY":"NONE");
            Report(build.Compatible?"Close UT2004 and UnrealEd before making changes.":"Open Patch info to check UT2004 compatibility.",!build.Compatible);
        }
    }

    class Preview {
        [STAThread] public static int Main(string[] args) {
            var here=AppDomain.CurrentDomain.BaseDirectory;
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            using(var main=new LaunchWindow(here)) {
                main.PreviewState(false,GameBuild.Supported);
                main.ClientSize=new Size(900,620);
                Capture(main,Path.Combine(here,"Installer.png"));
                main.PreviewState(true,GameBuild.Supported);
                Capture(main,Path.Combine(here,"Update.png"));
                var legacy=new GameBuild("UT2004 3369  ·  Update required",
                    "Apply the OldUnreal 3374 RC3 Windows patch and click Refresh.");
                main.PreviewState(false,legacy);
                Capture(main,Path.Combine(here,"Unpatched.png"));
                using(var info=PanelDialog.PatchInfo(legacy,1,main.Icon))Capture(info,Path.Combine(here,"PatchInfo.png"));
                using(var about=PanelDialog.About(1,main.Icon))Capture(about,Path.Combine(here,"About.png"));
                using(var reader=PanelDialog.Reader(1,main.Icon))Capture(reader,Path.Combine(here,"Readme.png"));
            }
            return 0;
        }
        static void Capture(Form main,string file) {
            using(var bmp=new Bitmap(main.Width,main.Height)) {
                main.DrawToBitmap(bmp,new Rectangle(Point.Empty,main.Size));
                using(var g=Graphics.FromImage(bmp)) {
                    var src=main.PointToScreen(Point.Empty);
                    foreach(Control item in main.Controls) {
                        using(var part=new Bitmap(item.Width,item.Height)) {
                            item.DrawToBitmap(part,new Rectangle(Point.Empty,item.Size));
                            g.DrawImageUnscaled(part,src.X-main.Left+item.Left,src.Y-main.Top+item.Top);
                        }
                    }
                }
                bmp.Save(file);
            }
        }
    }
}
