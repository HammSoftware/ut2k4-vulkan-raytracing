// SPDX-License-Identifier: MPL-2.0
using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;
using UTLocalInstall;

namespace Hamm {
    internal sealed partial class LocalInstall {
        static void AssertProvider(string name,string hash) {
            switch(name) {
                case "amd_fidelityfx_vk.dll": if(hash=="A1624CC4238FEF046F30C4D80CE3F47BE63FC5F5373F49E3EE9EDB9960F54C78")return; break;
                case "libxess.dll": if(hash=="251659DD84A3E84DE67C886A4186E01F3ECA49B00641906FE38BB6B807E5D5B7")return; break;
                case "AMD-FSR-LICENSE.txt": if(hash=="82CF74FC23885107C7F69249AC3F1DAC55898FF68320EB2C753984CAE6B2D78A")return; break;
                case "Intel-XeSS-LICENSE.txt": if(hash=="784BE42C39A4A4D03CF85D88E15E59D75828FCA773CE45B8DBFFFBD7EAF208DF")return; break;
                case "Intel-XeSS-Third-Party.txt": if(hash=="E8D8899DBFC4DE0E8CA25560BE9358E03C1405D7C956D20A1838C3C709B9B51C")return; break;
            }
            throw new InvalidDataException("Unexpected AMD or Intel runtime file. "+name);
        }
        static void AssertAsset(Lease file,string hash,bool dlss) {
            if(file.Length==0)throw new InvalidDataException("Empty package file. "+file.Name);
            if(!dlss)return;
            if(!Path.GetExtension(file.Name).Equals(".dll",StringComparison.OrdinalIgnoreCase)) {
                if(hash!="D4216E39EBEF5F9B50A6712EBB37BEEB5379862A67733A9999C651F21592AAF0")
                    throw new InvalidDataException("DLSS license checksum mismatch.");
                return;
            }
            string expected=Path.GetFileName(file.Name).Equals("nvngx_dlssg.dll",StringComparison.OrdinalIgnoreCase)
                ?"8D59D49B36410DD6B62FEF2503A5871D347415BD85D943FA0848563A95DD50C7"
                :"D00B5B0AB29C3CA101B70C3A5ECB3A01B7EF33766A3383A28A18623083E6123E";
            if(hash!=expected)
                throw new InvalidDataException("DLSS library checksum does not match the approved release.");
            if(!NvidiaSignature(file.Name))
                throw new InvalidDataException("Could not verify the DLSS library publisher signature.");
        }

        [StructLayout(LayoutKind.Sequential)]
        struct WinTrustFileInfo {
            public int Size;
            public IntPtr Path, File, KnownSubject;
        }

        [StructLayout(LayoutKind.Sequential)]
        struct WinTrustData {
            public int Size;
            public IntPtr PolicyCallbackData, SipClientData;
            public uint UIChoice, RevocationChecks, UnionChoice;
            public IntPtr FileInfo;
            public uint StateAction;
            public IntPtr StateData, UrlReference;
            public uint ProviderFlags, UIContext;
            public IntPtr SignatureSettings;
        }

        [DllImport("wintrust.dll",ExactSpelling=true)]
        [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
        static extern int WinVerifyTrust(IntPtr window,ref Guid action,ref WinTrustData data);

        // The source lease prevents replacement or modification until the copy
        // completes. Ask Windows to check Authenticode without loading the DLL.
        static bool NvidiaSignature(string path) {
            var action=new Guid("00AAC56B-CD44-11D0-8CC2-00C04FC295EE"); // WINTRUST_ACTION_GENERIC_VERIFY_V2
            var file=new WinTrustFileInfo {Size=Marshal.SizeOf(typeof(WinTrustFileInfo))};
            var data=new WinTrustData {
                Size=Marshal.SizeOf(typeof(WinTrustData)),
                UIChoice=2,    // WTD_UI_NONE
                UnionChoice=1  // WTD_CHOICE_FILE
            };
            try {
                file.Path=Marshal.StringToHGlobalUni(path);
                data.FileInfo=Marshal.AllocHGlobal(file.Size);
                Marshal.StructureToPtr(file,data.FileInfo,false);
                // WTD_STATEACTION_IGNORE leaves no provider state to close.
                if(WinVerifyTrust(new IntPtr(-1),ref action,ref data)!=0)return false;
                using(var signer=X509Certificate.CreateFromSignedFile(path))
                using(var certificate=new X509Certificate2(signer)) {
                    return certificate.Thumbprint=="7B7B0B6697AFB438CF6F65A155F00E86676FB186" &&
                           certificate.GetNameInfo(X509NameType.SimpleName,false)=="NVIDIA Corporation";
                }
            } catch(CryptographicException) {
                return false;
            } finally {
                Marshal.FreeHGlobal(data.FileInfo);
                Marshal.FreeHGlobal(file.Path);
            }
        }
    }
}
