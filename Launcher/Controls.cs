using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;
using System.Runtime.InteropServices;

namespace Hamm {
    class DarkForm : Form {
        [DllImport("dwmapi.dll")]
        static extern int DwmSetWindowAttribute(IntPtr h,int attribute,ref int value,int size);

        protected override void OnHandleCreated(EventArgs e) {
            base.OnHandleCreated(e);
            try {
                int dark=1;
                // DWMWA_USE_IMMERSIVE_DARK_MODE moved from 19 to 20 on Windows 10.
                if(DwmSetWindowAttribute(Handle,20,ref dark,sizeof(int))!=0)
                    DwmSetWindowAttribute(Handle,19,ref dark,sizeof(int));
            } catch(EntryPointNotFoundException) {
            } catch(DllNotFoundException) {}
        }
    }

    static class Ink {
        public static readonly Color Bg = Color.FromArgb(14,19,28);
        public static readonly Color Card = Color.FromArgb(22,31,43);
        public static readonly Color Mid = Color.FromArgb(31,43,59);
        public static readonly Color Line = Color.FromArgb(49,65,84);
        public static readonly Color White = Color.FromArgb(238,244,251);
        public static readonly Color Grey = Color.FromArgb(169,185,203);
        public static readonly Color Mint = Color.FromArgb(78,232,193);
        public static readonly Color Dark = Color.FromArgb(12,46,43);
        public static readonly Color Hint = Color.FromArgb(253,183,124);

        public static GraphicsPath Rounded(RectangleF r,float radius) {
            var path = new GraphicsPath();
            float d=2*radius;
            path.AddArc(r.Left,r.Top,d,d,180,90);
            path.AddArc(r.Right-d,r.Top,d,d,270,90);
            path.AddArc(r.Right-d,r.Bottom-d,d,d,0,90);
            path.AddArc(r.Left,r.Bottom-d,d,d,90,90);
            path.CloseFigure();
            return path;
        }

        public static void Box(Graphics g, float x,float y,float w,float h,float radius, Color fill,Color border) {
            using (var path=Rounded(new RectangleF(x+.5f,y+.5f,w-1,h-1),radius))
            using (var b=new SolidBrush(fill))
            using (var p=new Pen(border)) {
                g.FillPath(b,path);
                if (border.A!=0) g.DrawPath(p,path);
            }
        }

        public static void Label(Graphics g,string text,float x,float y,float width,float height,float size,
            Color c,bool bold=false,bool center=false) {
            using(var f=new Font(bold?"Segoe UI Semibold":"Segoe UI",size,GraphicsUnit.Pixel))
            using(var b=new SolidBrush(c))
            using(var fmt=new StringFormat(StringFormat.GenericTypographic)) {
                fmt.Alignment=center?StringAlignment.Center:StringAlignment.Near;
                fmt.LineAlignment=StringAlignment.Center;
                fmt.Trimming=StringTrimming.EllipsisCharacter;
                fmt.FormatFlags|=StringFormatFlags.NoWrap;
                g.DrawString(text,f,b,new RectangleF(x,y,width,height),fmt);
            }
        }


        public static void Symbol(Graphics g,int x,int y,string key) {
            var state=g.Save();
            g.TranslateTransform(x,y);
            if(key=="logo") {
                using(var brush=new SolidBrush(Mint)) {
                    g.FillPolygon(brush,new[]{new Point(0,4),new Point(11,4),new Point(25,33),
                        new Point(40,4),new Point(52,4),new Point(31,46),new Point(20,46)});
                    brush.Color=Color.FromArgb(78,150,178);
                    g.FillPolygon(brush,new[]{new Point(18,4),new Point(33,4),new Point(25,19)});
                }
            } else {
                Color color=key=="Driver"?Ink.Mint:key=="Lab"?Color.FromArgb(117,192,255):Color.FromArgb(190,166,255);
                Ink.Box(g,0,0,48,48,10,Color.FromArgb(16,color),Color.FromArgb(52,color));
                using(var p=new Pen(color,1.8f){LineJoin=LineJoin.Round,StartCap=LineCap.Round,EndCap=LineCap.Round}) {
                    if(key=="Driver") {
                        g.DrawRectangle(p,14,14,20,20);
                        g.DrawRectangle(p,20,20,8,8);
                        for(int i=18;i<=30;i+=6) {
                            g.DrawLine(p,i,10,i,14);g.DrawLine(p,i,34,i,38);
                            g.DrawLine(p,10,i,14,i);g.DrawLine(p,34,i,38,i);
                        }
                    } else if(key=="Lab") {
                        g.DrawPolygon(p,new[]{new Point(11,16),new Point(20,12),new Point(28,16),
                            new Point(37,12),new Point(37,32),new Point(28,36),new Point(20,32),new Point(11,36)});
                        g.DrawLine(p,20,12,20,32);g.DrawLine(p,28,16,28,36);
                    } else {
                        g.DrawPolygon(p,new[]{new Point(10,18),new Point(24,11),new Point(38,18),new Point(24,25)});
                        foreach(int j in new[]{24,30})g.DrawLines(p,new[]{new Point(11,j),new Point(24,j+7),new Point(37,j)});
                    }
                }
            }
            g.Restore(state);
        }
        public static void Landscape(Graphics g,int width) {
            var state=g.Save();
            g.SetClip(new Rectangle(width-500,0,500,91));
            g.TranslateTransform(width-500,0);
            using(var gradient=new LinearGradientBrush(new Point(-1,0),new Point(501,0),
                Color.FromArgb(0,51,143,168),Color.FromArgb(40,52,174,185)))
                g.FillRectangle(gradient,0,0,500,91);
            for (int j=0;j<7;j++) {
                PointF p=new PointF(0,91),next=p;
                for(int i=0;i<32;i++) {
                    int x=i*18-j*5;
                    Func<int,float> wave=delegate(int k) {
                        return (float)(82+7*k-51*Math.Exp(-Math.Pow((x-245-5*k)/61.0,2))-
                              28*Math.Exp(-Math.Pow((x-117)/44.0,2))+6*Math.Sin(x*.07-k*.75));
                    };
                    var q=new PointF(x,wave(j));
                    var r=new PointF(x-5,wave(j+1));
                    using (var pen=new Pen(Color.FromArgb(Math.Max(0,Math.Min(118,(x-10))-j*13),Mint),.8f)) {
                        g.DrawLine(pen,p,q);
                        g.DrawLine(pen,q,r);
                        g.DrawLine(pen,q,next);
                    }
                    p=q;next=r;
                }
            }
            using(var fade=new LinearGradientBrush(new Point(0,42),new Point(0,91),Color.Transparent,Bg))
                g.FillRectangle(fade,0,42,500,50);
            g.Restore(state);
        }
    }


    sealed class Tile : Button {
        internal readonly string Kind;
        internal float Zoom=1;
        readonly Timer transition=new Timer{Interval=15};
        float hover;
        bool inside;

        public Tile(string label,string kind) {
            Text=label;
            Kind=kind;
            FlatStyle=FlatStyle.Flat;
            FlatAppearance.BorderSize=0;
            BackColor=kind=="header" || kind=="command" || kind=="play" || kind=="primary"?Ink.Bg:Ink.Card;
            AccessibleName=label;
            Cursor=Cursors.Hand;
            transition.Tick+=delegate {
                hover=Math.Max(0,Math.Min(1,hover+(inside?.16f:-.16f)));
                if(hover==0 || hover==1)transition.Stop();
                Invalidate();
            };
            SetStyle(ControlStyles.UserPaint|ControlStyles.OptimizedDoubleBuffer|ControlStyles.AllPaintingInWmPaint|ControlStyles.Opaque,true);
        }
        protected override void Dispose(bool disposing) {
            if(disposing)transition.Dispose();
            base.Dispose(disposing);
        }
        void SetHover(bool value) {
            inside=value;
            if(SystemInformation.IsMenuAnimationEnabled && !SystemInformation.HighContrast)transition.Start();
            else { hover=value?1:0; Invalidate(); }
        }
        protected override void OnMouseEnter(EventArgs e) { SetHover(true); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { SetHover(false); base.OnMouseLeave(e); }
        Color Blend(Color from,Color to) {
            if(!Enabled || hover==0)return from;
            float t=hover*hover*(3-2*hover);
            return Color.FromArgb((int)(from.A+(to.A-from.A)*t),(int)(from.R+(to.R-from.R)*t),
                (int)(from.G+(to.G-from.G)*t),(int)(from.B+(to.B-from.B)*t));
        }
        protected override void OnPaint(PaintEventArgs e) {
            var g=e.Graphics;
            // BufferedGraphics can reuse the pixels of a previously painted
            // sibling. Initialize every pixel before blending translucent ink.
            g.Clear(BackColor);
            if(Kind=="header") {
                var window=Parent as LaunchWindow;
                if(window!=null)window.PaintHeaderBehind(g,Location);
            }
            g.ScaleTransform(Zoom,Zoom);
            g.SmoothingMode=SmoothingMode.AntiAlias;
            g.TextRenderingHint=System.Drawing.Text.TextRenderingHint.AntiAliasGridFit;
            float w=Width/Zoom,h=Height/Zoom;
            Color fg=Enabled?Ink.White:Color.FromArgb(128,144,163);
            Color border=Focused?Ink.White:Blend(Ink.Line,Ink.Mint);
            Color fill=Blend(Ink.Card,Ink.Mid);
            if(Kind=="header") {
                fill=Blend(Color.FromArgb(24,46,54),Color.FromArgb(31,68,72));
                if(!Focused)border=Blend(Color.FromArgb(98,Ink.Mint),Ink.Mint);
            } else if((Kind=="play" || Kind=="primary") && Enabled) {
                fill=Blend(Ink.Mint,Color.FromArgb(132,255,224));
                if(!Focused)border=fill;
                fg=Ink.Dark;
            } else if(Kind=="install" && Enabled) {
                fill=Blend(Color.FromArgb(25,57,58),Color.FromArgb(30,77,74));
                if(!Focused)border=Blend(Color.FromArgb(54,118,108),Ink.Mint);
                fg=Ink.Mint;
            } else if(Kind=="remove" && Enabled) {
                fg=Ink.Hint;
                if(!Focused)border=Blend(Ink.Line,fg);
            }
            Ink.Box(g,0,0,w,h,8,fill,border);
            if(Kind=="play") {
                using(var brush=new SolidBrush(fg))g.FillPolygon(brush,new[]{
                    new PointF(16,h/2-7),new PointF(27,h/2),new PointF(16,h/2+7)});
                Ink.Label(g,Text,18,0,w-18,h,15,fg,true,true);
            } else Ink.Label(g,Text,0,0,w,h,15,fg,true,true);
        }
    }
}
