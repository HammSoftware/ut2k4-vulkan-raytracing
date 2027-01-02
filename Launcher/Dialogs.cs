using System;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;

namespace Hamm {
    sealed class PanelDialog : DarkForm {
        readonly float zoom;
        Font linkFont;

        PanelDialog(string title,int width,int height,float scale,Icon icon) {
            zoom=scale;
            Icon=icon; Text=title;
            StartPosition=FormStartPosition.CenterParent;
            AutoScaleMode=AutoScaleMode.None;
            FormBorderStyle=FormBorderStyle.FixedDialog;
            MaximizeBox=MinimizeBox=ShowInTaskbar=false;
            BackColor=Ink.Bg; DoubleBuffered=true;
            ClientSize=BoundsAt(0,0,width,height).Size;
            var close=Button("Close",width-161,height-66,134,delegate { Close(); });
            CancelButton=close;
        }
        protected override void Dispose(bool disposing) {
            base.Dispose(disposing);
            if(disposing) {
                if(linkFont!=null)linkFont.Dispose();
            }
        }
        protected override void OnPaint(PaintEventArgs e) {
            e.Graphics.ScaleTransform(zoom,zoom);
            e.Graphics.SmoothingMode=SmoothingMode.AntiAlias;
            e.Graphics.TextRenderingHint=System.Drawing.Text.TextRenderingHint.AntiAliasGridFit;
            base.OnPaint(e);
        }
        Rectangle BoundsAt(int x,int y,int w,int h) {
            return Rectangle.Round(new RectangleF(x*zoom,y*zoom,w*zoom,h*zoom));
        }
        Tile Button(string label,int x,int y,int w,EventHandler click) {
            var t=new Tile(label,"command"){Zoom=zoom,Bounds=BoundsAt(x,y,w,40)};
            t.Click+=click;
            Controls.Add(t);
            return t;
        }

        internal const string Repository="https://github.com/HammSoftware/ut2k4-vulkan-raytracing";
        internal const string Website="https://www.hamm-software.com";
        internal const string Patches="https://github.com/OldUnreal/UT2004Patches/releases";
        internal const string SupportedPatch=Patches+"/tag/3374-rc3";

        void AddLink(string label,string url,int x,int y,int width) {
            var link=new LinkLabel {
                Text=label, Tag=url, AccessibleDescription=url, LinkColor=Ink.Mint,
                VisitedLinkColor=Ink.Mint, ActiveLinkColor=Ink.White, BackColor=Ink.Card,
                TextAlign=ContentAlignment.MiddleLeft, Font=linkFont, Bounds=BoundsAt(x,y,width,30)
            };
            link.LinkClicked+=delegate {
                try { using(Process.Start(new ProcessStartInfo(url){UseShellExecute=true})) {} }
                catch(Exception e) { MessageBox.Show(this,e.Message,"Could not open link",MessageBoxButtons.OK,MessageBoxIcon.Warning); }
            };
            Controls.Add(link);
        }

        internal static PanelDialog PatchInfo(GameBuild build,float scale,Icon icon) {
            var f=new PanelDialog("UT2004 patch information",620,390,scale,icon);
            f.linkFont=new Font("Segoe UI Semibold",15*scale,GraphicsUnit.Pixel);
            bool newer=build!=null && build.Newer;
            f.AddLink("Vulkan for UT2K4 driver releases",Repository+"/releases",45,newer?181:261,517);
            f.AddLink("OldUnreal 3374 RC3  ·  Windows patch and release notes",SupportedPatch,45,newer?261:181,517);
            f.AddLink("All OldUnreal patches for UT2004",Patches,45,221,517);
            f.Paint+=delegate(object sender,PaintEventArgs e) {
                var g=e.Graphics;
                Ink.Label(g,"UT2004 compatibility",27,16,566,38,24,Ink.White,true);
                Ink.Label(g,build==null?"Select a game folder to check your version.":build.Label,
                    28,60,566,26,16,build==null?Ink.Grey:build.Compatible?Ink.Mint:Ink.Hint,true);
                Ink.Label(g,"Required for this driver  ·  OldUnreal 3374 RC3 for Windows  ·  185bad7f",
                    28,91,566,27,15,Ink.Grey);
                Ink.Label(g,build==null?"Open a release page below to find the Windows ZIP.":build.Advice,
                    28,122,566,27,15,Ink.White);
                Ink.Box(g,27,168,566,136,10,Ink.Card,Ink.Line);
                Ink.Label(g,"Links open in your browser.",28,324,385,40,14,Ink.Grey);
            };
            return f;
        }

        internal static PanelDialog Reader(float scale,Icon icon) {
            const int width=768,height=610;
            var f=new PanelDialog("Readme",width,height,scale,icon);
            var document=new ReadmeView(scale,f.BoundsAt(32,23,width-64,height-112));
            f.Controls.Add(document);
            f.Shown+=delegate { document.Focus(); };
            f.Paint+=delegate(object sender,PaintEventArgs e) {
                using(var line=new Pen(Ink.Line))e.Graphics.DrawLine(line,28,height-84,width-28,height-84);
                Ink.Label(e.Graphics,"README.md   ·   v"+Updates.VersionText,31,height-66,400,40,14,Ink.Grey);
            };
            return f;
        }

        public static PanelDialog About(float scale,Icon icon) {
            var f=new PanelDialog("About",540,392,scale,icon);
            f.linkFont=new Font("Segoe UI Semibold",15*scale,GraphicsUnit.Pixel);
            f.AddLink("www.hamm-software.com",Website,166,100,323);
            f.AddLink("HammSoftware/ut2k4-vulkan-raytracing",Repository,166,137,325);
            f.Button("Readme",27,326,134,delegate {
                using(var readme=Reader(scale,icon))readme.ShowDialog(f);
            });
            f.Paint+=delegate(object sender,PaintEventArgs e) {
                var g=e.Graphics;
                Ink.Landscape(g,604);
                Ink.Label(g,LaunchWindow.Caption,28,8,388,51,27,Ink.White,true);
                Ink.Label(g,"Version "+Updates.VersionText,29,51,440,23,14,Ink.Grey);
                Ink.Box(g,26,86,488,98,10,Ink.Card,Ink.Line);
                Ink.Label(g,"Hamm Software",36,100,129,30,15,Ink.Grey);
                Ink.Label(g,"GitHub",36,137,129,30,15,Ink.Grey);
                Ink.Label(g,"The renderer uses parts of UrGLDrv by the urPackage contributors.",
                    28,198,490,28,15,Ink.White);
                Ink.Label(g,"NVIDIA DLSS / NGX, AMD FidelityFX and Intel XeSS",
                    28,224,486,26,15,Ink.Grey);
                Ink.Label(g,"Project source code is licensed under the Mozilla Public License 2.0.",
                    28,249,490,26,15,Ink.Grey);
                Ink.Label(g,"Use at your own risk. No warranty is provided.",
                    28,284,486,30,16,Ink.White,true);
            };
            return f;
        }

    }
}
