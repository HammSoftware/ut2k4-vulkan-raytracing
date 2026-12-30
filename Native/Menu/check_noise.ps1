# SPDX-License-Identifier: MPL-2.0
# .\Native\Menu\check_noise.ps1 (Get-ChildItem Results\Noise-*\* -Directory).FullName | Format-Table -AutoSize
param([Parameter(Mandatory)][string[]]$Folder)
$ErrorActionPreference='Stop'
if (-not ('HammNoise' -as [type])) {
    Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Runtime.InteropServices;

public static class HammNoise {
    // Display-referred luma in 8-bit levels. Each crop is a smooth floor
    // patch between seams, clear of the actual light strips and lava.
    static double[] Read(string folder,int shot,int x,int y,int W,int H) {
        var luma=new double[W*H];
        using(var b=new Bitmap(Path.Combine(folder,shot+".png"))) {
            if(b.Width!=1920 || b.Height!=1200) throw new InvalidDataException("Expected 1920x1200");
            var data=b.LockBits(new Rectangle(x,y,W,H),ImageLockMode.ReadOnly,PixelFormat.Format32bppArgb);
            try {
                var row=new byte[W*4];
                for(int j=0;j<H;j++) {
                    Marshal.Copy(IntPtr.Add(data.Scan0,j*data.Stride),row,0,row.Length);
                    for(int i=0;i<W;i++) luma[j*W+i]=.2126*row[4*i+2]+.7152*row[4*i+1]+.0722*row[4*i];
                }
            } finally {b.UnlockBits(data);}
        }
        return luma;
    }
    static double Sq(double x) {return x*x;}
    // Population RMS around each pixel's or tile's own four-frame mean.
    static double Temporal(double[][] frames,double[] mean) {
        double sum=0;
        foreach(var f in frames) for(int i=0;i<f.Length;i++) sum+=Sq(f[i]-mean[i]);
        return Math.Sqrt(sum/(frames.Length*mean.Length));
    }
    public static double[] Measure(string folder,int first,int x,int y,int W,int H) {
        int N=W*H,T=W/8;
        var frames=new double[4][];
        var tiles=new double[4][];
        var mean=new double[N];
        var tileMean=new double[N/64];
        double detail=0,brightness=0,pan=0;
        for(int k=0;k<4;k++) {
            var p=frames[k]=Read(folder,first+k,x,y,W,H);
            var t=tiles[k]=new double[N/64];
            for(int i=0;i<N;i++) {
                mean[i]+=p[i]/4;
                t[(i/W/8)*T+i%W/8]+=p[i]/64;
            }
            // Spatial residual at an 8-pixel scale catches stationary
            // mottling. Real texture and curved shading contribute too.
            for(int i=0;i<t.Length;i++) {
                tileMean[i]+=t[i]/4;
                if(i>=T && i<t.Length-T && i%T>0 && i%T<T-1)
                    detail+=Sq(t[i]-(t[i-1]+t[i+1]+t[i-T]+t[i+T])/4);
            }
        }
        // Only the middle pan capture shares the exact still pose.
        var moving=Read(folder,first+5,x,y,W,H);
        for(int i=0;i<N;i++) {brightness+=mean[i];pan+=Sq(moving[i]-mean[i]);}
        return new[]{brightness/N,Temporal(frames,mean),Temporal(tiles,tileMean),
                     Math.Sqrt(detail/(4*(T-2)*(H/8-2))),Math.Sqrt(pan/N)};
    }
}
'@
}
foreach ($path in $Folder) {
    $dir=Get-Item -LiteralPath $path
    foreach ($offset in 0,14) {
      foreach ($region in @(
          @('Light',1,264,728,512,144),
          @('Post wall',1,1000,144,240,400),
          @('Post floor',1,952,648,160,40),
          @('Surface',8,536,752,512,144))) {
        $values=[HammNoise]::Measure($dir.FullName,($offset+$region[1]),$region[2],$region[3],$region[4],$region[5])
        [pscustomobject]@{
            Run=$dir.Parent.Name+'/'+$dir.Name
            Camera=$region[0]
            RT=$offset -eq 0
            Mean=[math]::Round($values[0],4)
            PixelRMS=[math]::Round($values[1],4)
            TileRMS=[math]::Round($values[2],4)
            SpatialRMS=[math]::Round($values[3],4)
            PanRMS=[math]::Round($values[4],4)
        }
      }
    }
}
