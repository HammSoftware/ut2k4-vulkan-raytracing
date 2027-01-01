// SPDX-License-Identifier: MPL-2.0
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace Hamm {
    enum Outcome { Info, Success, Warning, Failure, Backup }

    // Keep the result with the path used for that operation, even after browsing.
    sealed class Activity {
        internal readonly Outcome Result;
        internal readonly string Title, Message, Folder, Details, Backups;
        internal readonly DateTime When=DateTime.Now;

        internal Activity(Outcome result,string title,string message,string folder,
                          string details="",string backups="") {
            Result=result; Title=title; Message=message; Folder=folder;
            Backups=backups;
            Details="Vulkan for UT2K4 v"+Updates.VersionText+"   ·   "+When.ToString("g")+
                "\r\n"+title+"\r\n"+folder+"\r\n"+(details.Length>0?details:message);
        }
    }

    sealed class ActivityDialog : DarkForm {
        const int W=636;
        readonly Activity entry;
        readonly float zoom;
        readonly int height;
        readonly string[] files;
        ReadmeView details;
        readonly bool question;
        bool approved;

        internal ActivityDialog(Activity activity,float scale,Icon icon,string action=null) {
            entry=activity; zoom=scale; Icon=icon;
            question=action!=null;
            Text=question?entry.Title:"Activity log";
            AccessibleDescription=entry.Title+". "+entry.Message+" "+entry.Folder+" "+entry.Backups;
            AutoScaleMode=AutoScaleMode.None;
            FormBorderStyle=FormBorderStyle.FixedDialog;
            MaximizeBox=MinimizeBox=ShowInTaskbar=false;
            StartPosition=FormStartPosition.CenterParent;
            DoubleBuffered=true; BackColor=Ink.Bg;
            files=entry.Backups.Split(new[]{'\r','\n'},StringSplitOptions.RemoveEmptyEntries);
            height=330+files.Length*44;
            ClientSize=Area(0,0,W,height).Size;
            int y=height-68;
            var close=Button(question?"Cancel":"Close",question?302:490,y,118,!question);
            close.Click+=delegate { Close(); };
            CancelButton=close;
            ActiveControl=close;
            if(question) {
                var confirm=Button(action,432,y,176,true);
                confirm.Click+=delegate { approved=true; Close(); };
            } else {
                var toggle=Button("Details",28,y,112,false);
                toggle.Click+=delegate {
                    if(details==null) {
                        details=new ReadmeView(zoom,Area(46,114,W-84,height-224),entry.Details);
                        Controls.Add(details);
                    } else details.Visible=!details.Visible;
                    toggle.AccessibleName=toggle.Text=details.Visible?"Overview":"Details";
                    if(details.Visible)details.Focus();
                    Invalidate();
                };
                var copy=Button("Copy details",152,y,140,false);
                copy.Click+=delegate {
                    try {
                        Clipboard.SetText(entry.Details);
                        copy.Text="Copied";
                    } catch(System.Runtime.InteropServices.ExternalException) {
                        copy.Text="Retry copy";
                    }
                    copy.AccessibleName=copy.Text;
                };
            }
        }

        // Only the worker waits for a decision. The owner keeps dispatching paint
        // and input messages without a nested WinForms message loop.
        internal Task<bool> Present(Form owner) {
            var answer=new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
            FormClosed+=delegate {
                if(!owner.IsDisposed) {
                    owner.Enabled=true;
                    owner.Activate();
                }
                answer.TrySetResult(approved);
            };
            owner.Enabled=false;
            try {
                Owner=owner;
                Location=new Point(owner.Left+(owner.Width-Width)/2,owner.Top+(owner.Height-Height)/2);
                StartPosition=FormStartPosition.Manual;
                Show();
            }
            catch { owner.Enabled=true; Dispose(); throw; }
            return answer.Task;
        }

        Rectangle Area(int x,int y,int w,int h) {
            return Rectangle.Round(new RectangleF(x*zoom,y*zoom,w*zoom,h*zoom));
        }

        Tile Button(string text,int x,int y,int width,bool primary) {
            var b=new Tile(text,primary?"primary":"command"){Zoom=zoom,Bounds=Area(x,y,width,42)};
            Controls.Add(b);
            return b;
        }

        void Emblem(Graphics g,Color c) {
            Ink.Box(g,28,25,52,52,15,Color.FromArgb(22,c),Color.FromArgb(65,c));
            using(var p=new Pen(c,2.4f){StartCap=LineCap.Round,EndCap=LineCap.Round,LineJoin=LineJoin.Round}) {
                if(entry.Result==Outcome.Backup) {
                    g.DrawLines(p,new[]{new Point(54,37),new Point(66,42),new Point(65,54),
                        new Point(61,60),new Point(54,65),new Point(47,60),new Point(43,54),
                        new Point(42,42),new Point(54,37)});
                } else g.DrawEllipse(p,41,38,26,26);
                if(entry.Result==Outcome.Success || entry.Result==Outcome.Backup)
                    g.DrawLines(p,new[]{new Point(48,51),new Point(52,55),new Point(60,47)});
                else if(entry.Result==Outcome.Failure) {
                    g.DrawLine(p,50,47,58,55); g.DrawLine(p,50,55,58,47);
                } else {
                    bool info=entry.Result==Outcome.Info;
                    g.DrawLine(p,54,info?50:45,54,info?57:52);
                    g.DrawLine(p,54,info?45:57,54.1f,info?45:57);
                }
            }
        }

        protected override void OnPaint(PaintEventArgs e) {
            var g=e.Graphics;
            g.ScaleTransform(zoom,zoom);
            g.SmoothingMode=SmoothingMode.AntiAlias;
            g.TextRenderingHint=System.Drawing.Text.TextRenderingHint.AntiAliasGridFit;
            Ink.Landscape(g,W);
            using(var fade=new LinearGradientBrush(new Point(260,0),new Point(540,0),Ink.Bg,Color.FromArgb(0,Ink.Bg))) {
                using(var background=new SolidBrush(Ink.Bg))g.FillRectangle(background,0,0,260,92);
                g.FillRectangle(fade,260,0,280,92);
            }
            Color accent=entry.Result==Outcome.Failure?Color.FromArgb(255,144,133):
                entry.Result==Outcome.Warning?Ink.Hint:entry.Result==Outcome.Info?Color.FromArgb(126,199,255):Ink.Mint;
            Emblem(g,accent);
            string label=question?"CONFIRMATION":"ACTIVITY   ·   "+entry.When.ToString("HH:mm");
            Ink.Label(g,label,96,23,460,20,12,accent,true);
            Ink.Label(g,entry.Title,95,42,W-116,36,25,Ink.White,true);
            if(details!=null && details.Visible) {
                Ink.Box(g,28,98,W-56,height-192,12,Ink.Card,Ink.Line);
                return;
            }
            using(var font=new Font("Segoe UI",16,GraphicsUnit.Pixel))
            using(var brush=new SolidBrush(Ink.White))
            using(var format=new StringFormat{Trimming=StringTrimming.EllipsisWord,FormatFlags=StringFormatFlags.LineLimit})
                g.DrawString(entry.Message,font,brush,new RectangleF(29,98,W-58,68),format);
            Ink.Box(g,28,166,W-56,72+44*files.Length,12,Ink.Card,Ink.Line);
            using(var pen=new Pen(Ink.Grey,1.7f){LineJoin=LineJoin.Round}) {
                g.DrawPolygon(pen,new[]{new Point(48,193),new Point(56,193),new Point(60,197),
                    new Point(69,197),new Point(69,210),new Point(48,210)});
                g.DrawLine(pen,48,198,68,198);
                for(int i=0;i<files.Length;i++) {
                    int y=238+i*44;
                    pen.Color=Ink.Line; g.DrawLine(pen,46,y,W-46,y);
                    pen.Color=Ink.Mint;
                    if(question) {
                        g.DrawRectangle(pen,51,y+15,15,14);
                        g.DrawRectangle(pen,50,y+12,17,4);
                        g.DrawLine(pen,56,y+20,61,y+20);
                    } else g.DrawLines(pen,new[]{new Point(52,y+21),new Point(57,y+26),new Point(65,y+17)});
                    Ink.Label(g,Path.GetFileName(files[i]),83,y,W-134,44,14,Ink.White,true);
                }
            }
            Ink.Label(g,"Game folder",83,177,480,22,13,Ink.Grey,true);
            using(var font=new Font("Segoe UI",15,GraphicsUnit.Pixel))
            using(var brush=new SolidBrush(Ink.White))
            using(var format=new StringFormat{Trimming=StringTrimming.EllipsisPath,FormatFlags=StringFormatFlags.NoWrap})
                g.DrawString(String.IsNullOrEmpty(entry.Folder)?"No folder selected":entry.Folder,
                    font,brush,new RectangleF(81,199,W-133,28),format);
        }
    }
}
