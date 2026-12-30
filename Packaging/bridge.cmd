@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "Toolchain=%%I"
if not defined Toolchain exit /b 2
call "%Toolchain%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist build\Native mkdir build\Native
powershell.exe -NoProfile -NonInteractive -File Packaging\version.ps1 || exit /b 1
rc.exe /nologo /I build\Native /fo build\Native\VulkanDrv.res Packaging\driver.rc || exit /b 1
set "CC=cl.exe /nologo /std:c++20 /EHsc /O2 /MT /utf-8 /D_CRT_SECURE_NO_WARNINGS /DNOMINMAX /Iexternal\UrGLDrv\include"
pushd build\Native
(
 cl.exe /nologo /std:c++20 /EHsc /O2 /MT /utf-8 /D_CRT_SECURE_NO_WARNINGS /DNOMINMAX /c ..\..\external\UrGLDrv\src\abi\linux_3374\material_translate.cpp ..\..\external\UrGLDrv\src\gl\sidecar_pbr.cpp || exit /b 1
)
popd
%CC% /c /Fo:build\Native\Backend.obj Native\Bridge\Backend.cpp || exit /b 1
%CC% /LD /Ibuild\Native /Fo:build\Native\ /Fe:build\Native\VulkanDrv.dll Native\Bridge\VulkanDrv.cpp Native\Bridge\WinUtil.cpp build\Native\Backend.obj build\Native\material_translate.obj build\Native\sidecar_pbr.obj build\Native\VulkanBackend.lib external\DLSS\lib\Windows_x86_64\x64\nvsdk_ngx_s.lib user32.lib advapi32.lib /link build\Native\VulkanDrv.res /INCREMENTAL:NO /IMPLIB:build\Native\VulkanDrv.lib || exit /b 1
powershell.exe -NoProfile -NonInteractive -File Packaging\version.ps1 -Verify || exit /b 1
