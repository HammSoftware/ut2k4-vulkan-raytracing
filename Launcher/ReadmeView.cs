using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace Hamm {
    // Keep the entire formatted document in a clipped viewport. The viewport
    // owns focus, pointer input and scrolling, leaving RichEdit for layout.
    sealed class ReadmeView : Control {
        sealed class Document : RichTextBox {
            public Document() {
                AccessibleName="Readme text";
                AccessibleRole=AccessibleRole.StaticText;
                ReadOnly=true;
                DetectUrls=ShortcutsEnabled=TabStop=false;
                SetStyle(ControlStyles.Selectable,false);
                BackColor=Ink.Bg;
                ForeColor=Ink.White;
                BorderStyle=BorderStyle.None;
                ScrollBars=RichTextBoxScrollBars.None;
                WordWrap=true;
                Cursor=Cursors.Default;
            }

            protected override void WndProc(ref Message m) {
                const int WM_NCHITTEST=0x84, WM_CONTEXTMENU=0x7b, WM_SETFOCUS=7;
                const int WM_LBUTTONDOWN=0x201, WM_LBUTTONDBLCLK=0x203, WM_CHAR=0x102;
                if(m.Msg==WM_NCHITTEST) {
                    m.Result=new IntPtr(-1); // HTTRANSPARENT routes clicks to the viewport.
                    return;
                }
                if(m.Msg==WM_SETFOCUS && Parent!=null) { Parent.Focus(); return; }
                if(m.Msg==WM_CONTEXTMENU || m.Msg==WM_CHAR ||
                    (m.Msg>=WM_LBUTTONDOWN && m.Msg<=WM_LBUTTONDBLCLK))return;
                base.WndProc(ref m);
            }

            protected override void OnSelectionChanged(EventArgs e) {
                if(SelectionLength!=0)DeselectAll();
                base.OnSelectionChanged(e);
            }
        }

        readonly Document body=new Document();
        readonly float zoom;
        int contentHeight,offset,grab=-1;
        bool hot;
        double wheelRemainder;

        internal ReadmeView(float scale,Rectangle bounds,string details=null) {
            zoom=scale;
            AccessibleName="Readme";
            AccessibleRole=AccessibleRole.Document;
            BackColor=Ink.Bg;
            SetStyle(ControlStyles.Selectable|ControlStyles.UserPaint|ControlStyles.ResizeRedraw|
                     ControlStyles.OptimizedDoubleBuffer|ControlStyles.AllPaintingInWmPaint,true);
            Bounds=bounds;
            Controls.Add(body);
            body.ContentsResized+=delegate(object sender,ContentsResizedEventArgs e) {
                contentHeight=e.NewRectangle.Height+Px(10);
                Position(offset);
            };
            body.MouseWheel+=delegate(object sender,MouseEventArgs e) { OnMouseWheel(e); };
            if(details==null)body.Rtf=Format(LoadText());
            else {
                AccessibleName=body.AccessibleName="Activity details";
                BackColor=body.BackColor=Ink.Card;
                body.Rtf=Format(details,true);
            }
            using(var g=body.CreateGraphics())body.ZoomFactor=scale*96f/g.DpiY;
            Position(0);
        }

        int Px(float units) { return (int)Math.Round(units*zoom); }
        int Limit { get { return Math.Max(0,contentHeight-Height); } }
        int Page { get { return Math.Max(1,Height-Px(32)); } }
        Rectangle Track {
            get { return new Rectangle(Width-Px(13),Px(4),Px(8),Height-2*Px(4)); }
        }
        Rectangle Thumb {
            get {
                var r=Track;
                int h=Math.Min(r.Height,Math.Max(Px(36),(int)Math.Round(r.Height*(double)Height/contentHeight)));
                int y=r.Top+(int)Math.Round((r.Height-h)*(double)offset/Limit);
                return new Rectangle(r.X,y,r.Width,h);
            }
        }

        protected override void OnSizeChanged(EventArgs e) {
            base.OnSizeChanged(e);
            if(body!=null)Position(offset);
        }

        void Position(int next) {
            offset=Math.Max(0,Math.Min(next,Limit));
            body.SetBounds(0,-offset,Math.Max(1,Width-Px(22)),Math.Max(Height,contentHeight));
            Invalidate();
        }

        protected override void OnPaint(PaintEventArgs e) {
            base.OnPaint(e);
            if(Limit==0)return;
            var g=e.Graphics;
            g.SmoothingMode=SmoothingMode.AntiAlias;
            var track=Track;
            var thumb=Thumb;
            float radius=(track.Width-1)/2f;
            Ink.Box(g,track.X,track.Y,track.Width,track.Height,radius,Ink.Mid,Color.Transparent);
            Color fill=grab>=0?Ink.Mint:hot?Color.FromArgb(99,212,190):Color.FromArgb(82,149,149);
            Ink.Box(g,thumb.X,thumb.Y,thumb.Width,thumb.Height,radius,fill,Color.Transparent);
        }

        protected override void OnMouseDown(MouseEventArgs e) {
            base.OnMouseDown(e);
            if(e.Button!=MouseButtons.Left)return;
            Focus();
            if(Limit==0 || e.X<body.Right)return;
            var thumb=Thumb;
            if(e.Y<thumb.Top)Position(offset-Page);
            else if(e.Y>=thumb.Bottom)Position(offset+Page);
            else { grab=e.Y-thumb.Top; Capture=true; Invalidate(); }
        }

        void HoverAt(bool value) {
            if(value==hot)return;
            hot=value;
            Cursor=hot?Cursors.Hand:Cursors.Default;
            Invalidate();
        }

        protected override void OnMouseMove(MouseEventArgs e) {
            base.OnMouseMove(e);
            int travel=Limit>0?Track.Height-Thumb.Height:0;
            if(grab>=0 && travel>0) {
                int y=Math.Max(0,Math.Min(travel,e.Y-grab-Track.Top));
                Position((int)Math.Round(y*(double)Limit/travel));
            }
            HoverAt(Limit>0 && e.X>=body.Right && e.Y>=Thumb.Top && e.Y<Thumb.Bottom);
        }
        protected override void OnMouseCaptureChanged(EventArgs e) {
            base.OnMouseCaptureChanged(e);
            if(!Capture) { grab=-1; Invalidate(); }
        }
        protected override void OnMouseLeave(EventArgs e) {
            HoverAt(false);
            base.OnMouseLeave(e);
        }
        protected override void OnMouseWheel(MouseEventArgs e) {
            int lines=SystemInformation.MouseWheelScrollLines;
            int step=lines<0?Page:Math.Min(Page,lines*Px(20));
            wheelRemainder+=e.Delta*(double)step/SystemInformation.MouseWheelScrollDelta;
            int pixels=(int)wheelRemainder;
            wheelRemainder-=pixels;
            Position(offset-pixels);
            var handled=e as HandledMouseEventArgs;
            if(handled!=null)handled.Handled=true;
            base.OnMouseWheel(e);
        }
        protected override bool IsInputKey(Keys keyData) {
            var key=keyData&Keys.KeyCode;
            return key==Keys.Up || key==Keys.Down || key==Keys.PageUp || key==Keys.PageDown ||
                   key==Keys.Home || key==Keys.End || key==Keys.Space || base.IsInputKey(keyData);
        }
        protected override void OnKeyDown(KeyEventArgs e) {
            switch(e.KeyCode) {
                case Keys.Up: Position(offset-Px(20));break;
                case Keys.Down: Position(offset+Px(20));break;
                case Keys.Home: Position(0);break;
                case Keys.End: Position(Limit);break;
                case Keys.PageUp: Position(offset-Page);break;
                case Keys.PageDown: Position(offset+Page);break;
                case Keys.Space: Position(offset+(e.Shift?-Page:Page));break;
                default: base.OnKeyDown(e);return;
            }
            e.SuppressKeyPress=true;
        }

        // Render the subset of Markdown used in the bundled guide. Treat all input as
        // plain text, including link targets. Only the About dialog launches URLs.
        static readonly Regex Span=new Regex(@"\*\*(.+?)\*\*|\x60([^\x60]+)\x60|\[([^\]]+)\]\([^)]+\)");
        static readonly Regex Number=new Regex(@"^\d+\. ");

        static string LoadText() {
            try {
                string path=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"README.md");
                if(File.Exists(path))return File.ReadAllText(path,Encoding.UTF8);
            } catch(IOException) {
            } catch(UnauthorizedAccessException) {}
            using(var stream=typeof(ReadmeView).Assembly.GetManifestResourceStream("README.md"))
            using(var reader=new StreamReader(stream,Encoding.UTF8))return reader.ReadToEnd();
        }

        static void Literal(StringBuilder r,string text) {
            foreach(char c in text) {
                if(c=='\\'||c=='{'||c=='}')r.Append('\\');
                if(c>127)r.Append(@"\u").Append(unchecked((short)c)).Append('?');
                else if(c>=' ')r.Append(c);
            }
        }

        static string Format(string source,bool plain=false) {
            // The embedded guide has no HTML renderer or GitHub image attachments.
            if(!plain)source=Regex.Replace(source,@"(?s)<!-- showcase:start -->.*?<!-- showcase:end -->","");
            var r=new StringBuilder(@"{\rtf1\ansi\deff0\uc1{\fonttbl{\f0 Segoe UI;}{\f1 Segoe UI Semibold;}{\f2 Consolas;}}{\colortbl;");
            foreach(Color c in new[]{Ink.White,Ink.Grey,Ink.Mint,Ink.Hint})
                r.Append(@"\red").Append(c.R).Append(@"\green").Append(c.G).Append(@"\blue").Append(c.B).Append(';');
            r.Append('}');
            // The narrow installer pane displays each table row as one
            // labelled entry. Preserve raw text in the activity log.
            string[] headings=null;
            foreach(string raw in source.Split('\n')) {
                string line=raw.Trim();
                if(!plain && line.Length>2 && line.StartsWith("|") && line.EndsWith("|")) {
                    string[] cells=line.Substring(1,line.Length-2).Split('|');
                    for(int i=0;i<cells.Length;i++)cells[i]=cells[i].Trim();
                    if(headings==null) { headings=cells; continue; }
                    if(Regex.IsMatch(cells[0],@"^:?-{3,}:?$"))continue;
                    if(cells.Length==headings.Length) {
                        var entry=new StringBuilder(cells[0].StartsWith("[")?cells[0]:"**"+cells[0]+"**");
                        for(int i=1;i<cells.Length;i++) {
                            entry.Append("  ·  ");
                            if(cells.Length>2)entry.Append(headings[i]).Append(" ");
                            entry.Append(cells[i]);
                        }
                        line=entry.ToString();
                    }
                } else headings=null;
                // The embedded fallback also contains the GitHub screenshot gallery.
                if(line.Length==0 || (!plain && line.StartsWith("![")))continue;
                r.Append(@"\pard\plain\f0\fs23\cf2\ri180\sa155 ");
                if(plain)Literal(r,line);
                else if(line.StartsWith("# ")||line.StartsWith("## ")) {
                    r.Append(line.StartsWith("# ")?@"\f1\cf1\fs40 " : @"\f1\cf3\fs30\sb160 ");
                    Literal(r,line.TrimStart('#',' '));
                } else if(line.StartsWith("**") && line.EndsWith("**") && line.Length>4) {
                    r.Append(@"\f1\cf4 ");
                    Literal(r,line.Substring(2,line.Length-4));
                } else {
                    Match number=Number.Match(line);
                    if(line.StartsWith("- ")||number.Success) {
                        r.Append(@"\li370\fi-370\tx370{\f1\cf3 ");
                        Literal(r,number.Success?number.Value.Trim():"•");
                        r.Append(@"}\tab ");
                        line=line.Substring(number.Success?number.Length:2);
                    }
                    int pos=0;
                    foreach(Match m in Span.Matches(line)) {
                        Literal(r,line.Substring(pos,m.Index-pos));
                        int i=m.Groups[1].Success?1:m.Groups[2].Success?2:3;
                        r.Append(i==1?@"{\f1\cf1 ":i==2?@"{\f2\cf3\fs22 ":@"{\f1\cf3 ");
                        Literal(r,m.Groups[i].Value);
                        r.Append('}');
                        pos=m.Index+m.Length;
                    }
                    Literal(r,line.Substring(pos));
                }
                r.Append(@"\par ");
            }
            return r.Append('}').ToString();
        }
    }
}
