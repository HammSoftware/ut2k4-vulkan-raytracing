// SPDX-License-Identifier: MPL-2.0
using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using Microsoft.Win32.SafeHandles;

namespace UTLocalInstall {
    public sealed class Lease : IDisposable {
        const uint Read=0x80000000, Write=0x40000000, Delete=0x10000;
        const uint BackupSemantics=0x02000000, OpenReparsePoint=0x00200000;
        [StructLayout(LayoutKind.Sequential)] struct Info {
            public uint Attributes;
            public uint CreatedLow, CreatedHigh, AccessLow, AccessHigh, LastLow, LastHigh;
            public uint Volume, SizeHigh, SizeLow, Links, IndexHigh, IndexLow;
        }
        [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)]
        static extern SafeFileHandle CreateFileW(string name,uint access,uint share,
            IntPtr sec,uint disposition,uint flags,IntPtr template);
        [DllImport("kernel32.dll",SetLastError=true)]
        static extern bool GetFileInformationByHandle(SafeFileHandle h,out Info info);
        [DllImport("kernel32.dll",SetLastError=true)]
        static extern bool SetFileInformationByHandle(SafeFileHandle h,int kind,IntPtr data,uint size);

        SafeFileHandle handle;
        FileStream stream;
        bool directory;
        public string Name { get; private set; }
        public string Id { get; private set; }
        public bool ReadOnly { get; private set; }
        public long Length { get { return stream.Length; } }
        private Lease() {}
        static Exception Failure(string name) {
            var code=Marshal.GetLastWin32Error();
            return new IOException("Access failed (Windows error "+code+"). Check the path, permissions and file locks. "+name);
        }
        public void Check() {
            Info i;
            if(!GetFileInformationByHandle(handle,out i))throw Failure(Name);
            if((i.Attributes&0x400)!=0 || ((i.Attributes&0x10)!=0)!=directory ||
               (!directory && i.Links!=1) || (i.IndexHigh==0 && i.IndexLow==0))
                throw new IOException("Link or unsupported file type. "+Name);
            Id=i.Volume.ToString("X8")+i.IndexHigh.ToString("X8")+i.IndexLow.ToString("X8");
            ReadOnly=(i.Attributes&1)!=0;
        }
        static Lease Open(string name,bool dir,bool optional,bool create,bool mayDelete) {
            uint access=dir?0x81u:(Read|(create?Write:0)|(mayDelete?Delete:0));
            var h=CreateFileW(name,access,dir?3u:(create?0u:1u),IntPtr.Zero,create?1u:3u,
                OpenReparsePoint|(dir?BackupSemantics:0),IntPtr.Zero);
            if(h.IsInvalid) {
                if(optional && Marshal.GetLastWin32Error()==2)return null;
                throw Failure(name);
            }
            var lease=new Lease{handle=h,Name=name,directory=dir};
            try {
                lease.Check();
                if(!dir)lease.stream=new FileStream(h,create?FileAccess.ReadWrite:FileAccess.Read);
                return lease;
            } catch {
                if(create)try{lease.Disposition(true);}catch{}
                h.Dispose();throw;
            }
        }
        public static Lease Directory(string name){return Open(name,true,false,false,false);}
        public static Lease Existing(string name,bool optional,bool deletable){
            return Open(name,false,optional,false,deletable);
        }
        public static string Temporary(string target){
            return Path.Combine(Path.GetDirectoryName(target),".ut-"+Guid.NewGuid().ToString("N")+".tmp");
        }
        public static Lease Stage(string target){return Open(Temporary(target),false,false,true,true);}
        public string Sha() {
            stream.Position=0;
            using(var sha=SHA256.Create())return BitConverter.ToString(sha.ComputeHash(stream)).Replace("-","");
        }
        public string ReadHeader() {
            stream.Position=0;
            using(var reader=new StreamReader(stream,Encoding.UTF8,true,1024,true)) {
                var header=new char[4096];
                return new string(header,0,reader.ReadBlock(header,0,header.Length));
            }
        }
        public byte[] ReadState(){
            if(stream.Length==0 || stream.Length>4096)throw new IOException("Invalid installation receipt.");
            return ReadBytes();
        }
        public byte[] ReadIni(){
            if(stream.Length<3 || stream.Length>8388608)throw new IOException("Invalid UT2004.ini.");
            return ReadBytes();
        }
        private byte[] ReadBytes(){
            stream.Position=0;
            using(var ms=new MemoryStream()){stream.CopyTo(ms);return ms.ToArray();}
        }
        public void WriteState(byte[] data){stream.Write(data,0,data.Length);stream.Flush(true);}
        public void CopyFrom(Lease source){source.stream.Position=0;source.stream.CopyTo(stream);stream.Flush(true);}
        public void Move(string destination) {
            Check();
            // FILE_RENAME_INFO, ReplaceIfExists=FALSE and RootDirectory=NULL.
            var name=Encoding.Unicode.GetBytes(destination);
            int lengthOffset=2*IntPtr.Size;
            var bytes=new byte[lengthOffset+4+name.Length+4];
            Buffer.BlockCopy(BitConverter.GetBytes(name.Length),0,bytes,lengthOffset,4);
            Buffer.BlockCopy(name,0,bytes,lengthOffset+4,name.Length);
            var p=Marshal.AllocHGlobal(bytes.Length);
            try {
                Marshal.Copy(bytes,0,p,bytes.Length);
                if(!SetFileInformationByHandle(handle,3,p,(uint)bytes.Length))throw Failure(destination);
                Name=destination;
            } finally {Marshal.FreeHGlobal(p);}
        }
        public void Disposition(bool delete) {
            if(delete)Check();
            var p=Marshal.AllocHGlobal(4);
            try {
                Marshal.WriteInt32(p,delete?1:0);
                if(!SetFileInformationByHandle(handle,4,p,4))throw Failure(Name);
            } finally {Marshal.FreeHGlobal(p);}
        }
        public void Dispose(){
            if(stream!=null)stream.Dispose();
            handle.Dispose();
        }
    }
}
