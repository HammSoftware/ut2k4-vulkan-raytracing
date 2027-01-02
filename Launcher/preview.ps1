$ErrorActionPreference='Stop'
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
$null=New-Item -ItemType Directory -Force -Path 'Launcher\out\Preview'
& "$env:SystemRoot\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /target:winexe /platform:anycpu /optimize+ /codepage:65001 /warn:4 /main:Hamm.Preview "/win32icon:Launcher\out\Vulkan for UT2K4.ico" /win32manifest:Launcher\Hamm.manifest /out:Launcher\out\Preview\Preview.exe /reference:System.Security.dll Launcher\Lease.cs Launcher\InstallIni.cs Launcher\InstallAuth.cs Launcher\LocalInstall.cs Launcher\GameBuild.cs /reference:System.Drawing.dll /reference:System.Windows.Forms.dll Launcher\Settings.cs Launcher\Controls.cs Launcher\Activity.cs Launcher\Dialogs.cs Launcher\ReadmeView.cs /resource:README.md,README.md Launcher\Launcher.cs Launcher\Preview.cs /reference:System.Web.Extensions.dll /reference:System.IO.Compression.dll /reference:System.Net.Http.dll Launcher\Updates.cs Launcher\out\Version.cs
if ($LASTEXITCODE){throw 'build preview'}
python.exe -B Launcher/preview.py
if($LASTEXITCODE){throw 'render preview'}
} finally { Pop-Location }
