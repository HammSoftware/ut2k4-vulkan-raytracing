@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "Toolchain=%%I"
if not defined Toolchain exit /b 2
call "%Toolchain%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist build mkdir build
if not exist build\Native mkdir build\Native
external\bin\glslang.exe -V --target-env vulkan1.2 --spirv-val --vn displaySPV -o build\display.h Native\display.comp || exit /b 1
external\bin\glslang.exe -V -DSCRGB=1 --target-env vulkan1.2 --spirv-val --vn scRGBSPV -o build\scrgb.h Native\display.comp || exit /b 1
external\bin\glslang.exe -V --target-env vulkan1.2 --spirv-val --vn raysSPV -o build\rays.h RayTracing\rays.comp || exit /b 1
external\bin\glslang.exe -V -DMIRROR_MOTION=1 --target-env vulkan1.2 --spirv-val --vn raysMotionSPV -o build\raysMotion.h RayTracing\rays.comp || exit /b 1
external\bin\glslang.exe -V --target-env vulkan1.2 --spirv-val --vn LightingSPV -o build\lighting.h Lighting\lighting.comp || exit /b 1
external\bin\glslang.exe -V --target-env vulkan1.3 --spirv-val --vn worldVert -o build\worldvert.h Native\world.vert || exit /b 1
external\bin\glslang.exe -V -DCOVER_INSTANCE=1 --target-env vulkan1.3 --spirv-val --vn worldCoverVert -o build\worldcoververt.h Native\world.vert || exit /b 1
external\bin\glslang.exe -V --target-env vulkan1.3 --spirv-val --vn worldFrag -o build\worldfrag.h Native\world.frag || exit /b 1
external\bin\glslang.exe -V -DRAY_SURFACE=1 --target-env vulkan1.3 --spirv-val --vn worldRayFrag -o build\worldray.h Native\world.frag || exit /b 1
external\bin\glslang.exe -V -DRAY_SURFACE=1 -DEARLY_OPAQUE=1 --target-env vulkan1.3 --spirv-val --vn worldOpaqueFrag -o build\worldopaque.h Native\world.frag || exit /b 1
set "CC=cl.exe /nologo /std:c++17 /EHsc /O2 /MT /utf-8 /D_CRT_SECURE_NO_WARNINGS /DNOMINMAX /Iexternal\FSR\ffx-api\include /Iexternal\XeSS\inc /Iexternal\DLSS\include /Iexternal\Vulkan-Headers-vulkan-sdk-1.4.357.0\include"
%CC% /c /Fo:build\Native\Renderer.obj Native\Renderer.cpp || exit /b 1
if /i "%~1"=="providers" (
  %CC% /DUTVK_PROVIDER_PROBE /c /Fo:build\Native\Provider.obj Native\Renderer.cpp || exit /b 1
  %CC% /DUTVK_PROVIDER_PROBE /Fo:build\Native\ProviderProbe.obj /Fe:build\Native\ProviderProbe.exe Native\probe.cpp build\Native\Provider.obj external\DLSS\lib\Windows_x86_64\x64\nvsdk_ngx_s.lib advapi32.lib user32.lib /link /INCREMENTAL:NO || exit /b 1
)
lib.exe /NOLOGO /OUT:build\Native\VulkanBackend.lib build\Native\Renderer.obj || exit /b 1
%CC% /Fo:build\Native\probe.obj /Fe:build\Native\probe.exe Native\probe.cpp build\Native\VulkanBackend.lib external\DLSS\lib\Windows_x86_64\x64\nvsdk_ngx_s.lib advapi32.lib user32.lib /link /INCREMENTAL:NO || exit /b 1
if /i "%~1"=="display-test" (
  %CC% /Fo:build\Native\DisplayTest.obj /Fe:build\Native\DisplayTest.exe Native\DisplayTest.cpp external\DLSS\lib\Windows_x86_64\x64\nvsdk_ngx_s.lib advapi32.lib user32.lib /link /INCREMENTAL:NO || exit /b 1
)
copy /y "external\FSR\PrebuiltSignedDLL\amd_fidelityfx_vk.dll" "build\Native\" >nul || exit /b 1
copy /y "external\XeSS\bin\libxess.dll" "build\Native\" >nul || exit /b 1
copy /y "external\DLSS\lib\Windows_x86_64\rel\nvngx_dlss.dll" "build\Native\nvngx_dlss.dll" >nul || exit /b 1
copy /y "external\DLSS\lib\Windows_x86_64\rel\nvngx_dlssg.dll" "build\Native\nvngx_dlssg.dll" >nul || exit /b 1
