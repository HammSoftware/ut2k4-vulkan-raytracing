# Vulkan for UT2K4

**The driver runs natively inside UT2004.** The game loads `VulkanDrv.VulkanRenderDevice` directly as its Vulkan 1.3 renderer. The driver is not a wrapper for DirectX, OpenGL or any other graphics API. On macOS, the bundled MoltenVK library runs Vulkan on Metal.

Open **Settings → Vulkan** to adjust reflections, lighting, image quality and performance.

[Platform support](#platform-support) · [GPU support](#gpu-support) · [Version history](#version-history) · [Compare 15 effects](https://hammsoftware.github.io/ut2k4-vulkan-raytracing/)

## Download 0.2.0

All packages require [OldUnreal UT2004 patch 3374 RC3](https://github.com/OldUnreal/UT2004Patches/releases/tag/3374-rc3).

| Platform | Download | Install, update and remove |
| --- | --- | --- |
| Windows 11, x64 game | [Universal installer ZIP](https://github.com/HammSoftware/ut2k4-vulkan-raytracing/releases/download/v0.2.0/Vulkan-for-UT2K4-v0.2.0-Windows-Universal-Installer.zip) | [Installer](#install-and-start) · [Update or uninstall](#update-or-uninstall) |
| Linux x86_64 | [Linux ZIP](https://github.com/HammSoftware/ut2k4-vulkan-raytracing/releases/download/v0.2.0/Vulkan-for-UT2K4-v0.2.0-Linux-x86_64.zip) | Manual · [English](Packaging/Unix/Linux/START-HERE.txt) · [Deutsch](Packaging/Unix/Linux/ANLEITUNG.txt) |
| Linux ARM64, including Raspberry Pi 5 | [ARM64 ZIP](https://github.com/HammSoftware/ut2k4-vulkan-raytracing/releases/download/v0.2.0/Vulkan-for-UT2K4-v0.2.0-Linux-ARM64.zip) | Manual · [English](Packaging/Unix/Linux-ARM64/START-HERE.txt) · [Deutsch](Packaging/Unix/Linux-ARM64/ANLEITUNG.txt) |
| macOS 12+ on Intel or Apple Silicon | [Mac ZIP](https://github.com/HammSoftware/ut2k4-vulkan-raytracing/releases/download/v0.2.0/Vulkan-for-UT2K4-v0.2.0-macOS-Universal.zip) | Manual · [English](Packaging/Unix/macOS/START-HERE.txt) · [Deutsch](Packaging/Unix/macOS/ANLEITUNG.txt) |

**Windows on Arm.** The same installer runs natively on x64 and [Windows 11 24H2 or later on Arm64](https://learn.microsoft.com/en-us/windows/win32/sbscs/application-manifests#supportedarchitectures). The [3374 RC3 Windows game](https://github.com/OldUnreal/UT2004Patches/releases/tag/3374-rc3) and its renderer are x64. Gameplay on Windows on Arm is unverified and requires x64 emulation with a compatible Vulkan driver. The original [Win64 ZIP](https://github.com/HammSoftware/ut2k4-vulkan-raytracing/releases/download/v0.2.0/Vulkan-for-UT2K4-v0.2.0-Win64.zip) remains available for the updater.

**Raspberry Pi 5.** Choose the ARM64 ZIP for [64-bit Linux](https://github.com/OldUnreal/UT2004Patches/blob/main/ReleaseNotes.md). Use a current Mesa V3DV driver with Vulkan 1.3. Copy `VulkanDrv.so` to `SystemARM64/` and `VulkanMenu.u` to `System/`. The Linux ARM64 build was tested with software Vulkan. Testing on the Pi's [VideoCore VII](https://www.raspberrypi.com/products/raspberry-pi-5/) is pending.

**Keep the original Mac app intact.** OldUnreal checks the publisher of plug-ins. The [Mac guide](Packaging/Unix/macOS/START-HERE.txt) explains how to sign a separate copy locally. That copy loses the publisher signature and hardened runtime.

## Platform support

Both Linux and macOS render at native resolution. Windows also supports optional upscaling and frame generation.

| Feature in 0.2.0 | Windows | Linux | macOS |
| --- | --- | --- | --- |
| Native rendering, ultrawide, bloom, auto exposure and frame time graph | Yes | Yes | Yes |
| Ray-traced reflections, global illumination and ambient occlusion | With ray queries | With ray queries | No |
| Light shafts | With RTGI | With RTGI | No |
| HDR output | With scRGB | With scRGB | With scRGB |
| DLSS, FSR or XeSS upscaling and native anti-aliasing | By GPU | No | No |
| Frame generation | By GPU | No | No |

Windows and Linux require Vulkan 1.3 with dynamic rendering. Both Linux builds also need glibc 2.34+ and libstdc++ with GLIBCXX_3.4.29. The Mac package requires Metal. [MoltenVK 1.4.2](https://github.com/KhronosGroup/MoltenVK/blob/v1.4.2/Docs/MoltenVK_Runtime_UserGuide.md) lacks the Vulkan ray queries this driver uses, even on Macs with hardware ray tracing.

**HDR** requires a display and system that expose a 16-bit floating-point scRGB surface to Vulkan. Otherwise the driver uses SDR.

## GPU support

The Vulkan tab follows the GPU rendering the game. On Windows, install the matching runtime to use the options below. On Linux, only the ray tracing column applies. On macOS, all GPUs use native rendering without these options.

| GPU | Ray tracing | Upscaling | Native AA | Frame generation |
| --- | --- | --- | --- | --- |
| GeForce RTX 20 and 30 | Yes | DLSS | DLAA | No |
| GeForce RTX 40 | Yes | DLSS | DLAA | NVIDIA 2× |
| GeForce RTX 50 | Yes | DLSS | DLAA | NVIDIA 2× or 4× |
| Radeon RX 5000 | No | FSR 3.1 | FSR Native AA | FSR FG 2× |
| Radeon RX 6000, 7000 and 9000 | Yes | FSR 3.1 | FSR Native AA | FSR FG 2× |
| Intel Arc A and B series | Yes | XeSS | XeSS Native AA | FSR FG 2× |
| GeForce GTX | Requires ray queries | No | No | No |
| Raspberry Pi 5, VideoCore VII (Linux ARM64) | No | No | No | No |

**Ray tracing** requires Vulkan ray queries, acceleration structures and buffer device addresses. It works independently of the upscaling runtime. For integrated graphics and other GPUs, check **Settings → Vulkan**. Available modes depend on the graphics driver, installed runtimes and selected resolution.

- For **GeForce RTX**, install **NVIDIA DLSS runtime** for [DLSS and DLAA](https://www.nvidia.com/en-us/geforce/technologies/dlss/).
- For **Radeon and Intel Arc**, install **AMD FSR and Intel XeSS**. Arc combines [XeSS](https://github.com/intel/xess/releases/tag/v3.0.2) with [FSR frame generation](https://gpuopen.com/learn/amd_fsr_3_1_release/).

Select **Quality**, **Balanced** or **Performance** to upscale. Choose **DLAA** or **Native AA** for anti-aliasing at full resolution. Frame generation requires one of these modes. With scaling off, the game renders at native resolution without generated frames.

**Experimental support** covers Radeon, Arc, Linux and macOS. On Windows, gameplay was tested on a GeForce RTX 4070 Ti. FSR and XeSS passed offscreen tests on that card. Game tests on Radeon and Arc hardware are pending.

Driver loading, rendering and presentation tests passed on Linux x86_64 and ARM64 with software Vulkan and on an Intel Mac with Iris Plus graphics. Apple Silicon has build verification only. Full gameplay tests are pending on both platforms.

## Compare the effects

[Open the interactive gallery](https://hammsoftware.github.io/ut2k4-vulkan-raytracing/) to compare captures from a GeForce RTX 4070 Ti. Drag the divider or use the arrow keys.

<!-- showcase:start -->
<details open>
<summary><strong>Reflections and materials</strong></summary>

**[Ray-traced reflections](https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#game)** &nbsp; · &nbsp; DM-VulkanLab · Mirror &nbsp; · &nbsp; Off → On

Follow the blue rail past the two posts. The mirror shows the corridor behind the camera, including objects outside the main view.

<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#game"><img width="49%" src="docs/showcase/images/game-left.webp" alt="Ray-traced reflections · Off in DM-VulkanLab · Mirror"></a>
<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#game"><img width="49%" src="docs/showcase/images/game-right.webp" alt="Ray-traced reflections · On in DM-VulkanLab · Mirror"></a>

**[Reflection depth](https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#bounce)** &nbsp; · &nbsp; DM-VulkanLab · Mirror &nbsp; · &nbsp; 1 bounce → 4 bounces

Look at the water below the mirror. With more bounces, a ray can hit the mirror after it hits the pool and pick up the lights behind you.

<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#bounce"><img width="49%" src="docs/showcase/images/bounce-left.webp" alt="Reflection depth · 1 bounce in DM-VulkanLab · Mirror"></a>
<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#bounce"><img width="49%" src="docs/showcase/images/bounce-right.webp" alt="Reflection depth · 4 bounces in DM-VulkanLab · Mirror"></a>

**[Reflective metal](https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#metal)** &nbsp; · &nbsp; DM-VulkanLab · Surface &nbsp; · &nbsp; Off → On

Look for the opposite wall in the rusty panel on the right. The reflection follows the finish of the metal.

<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#metal"><img width="49%" src="docs/showcase/images/metal-left.webp" alt="Reflective metal · Off in DM-VulkanLab · Surface"></a>
<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#metal"><img width="49%" src="docs/showcase/images/metal-right.webp" alt="Reflective metal · On in DM-VulkanLab · Surface"></a>

</details>

<details>
<summary><strong>Lighting and shadows</strong></summary>

**[Global illumination](https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#gi)** &nbsp; · &nbsp; DM-VulkanLab · Surface &nbsp; · &nbsp; Off → On

Light from the lava reaches the side of the white block and the inside of the grate. Ambient occlusion stays off for this RTGI comparison.

<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#gi"><img width="49%" src="docs/showcase/images/gi-left.webp" alt="Global illumination · Off in DM-VulkanLab · Surface"></a>
<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#gi"><img width="49%" src="docs/showcase/images/gi-right.webp" alt="Global illumination · On in DM-VulkanLab · Surface"></a>

**[Colour spill](https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#light)** &nbsp; · &nbsp; DM-VulkanLab · Light &nbsp; · &nbsp; Off → On

Watch the cool and warm sides of the sphere. RTGI traces one bounce of indirect light from the surrounding surfaces.

<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#light"><img width="49%" src="docs/showcase/images/light-left.webp" alt="Colour spill · Off in DM-VulkanLab · Light"></a>
<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#light"><img width="49%" src="docs/showcase/images/light-right.webp" alt="Colour spill · On in DM-VulkanLab · Light"></a>

**[Ambient occlusion](https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#ao)** &nbsp; · &nbsp; DM-VulkanLab · Surface &nbsp; · &nbsp; Off → On

Look just above the yellow base. RTAO darkens the lower edges where nearby surfaces block light. RTGI stays off in both shots.

<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#ao"><img width="49%" src="docs/showcase/images/ao-left.webp" alt="Ambient occlusion · Off in DM-VulkanLab · Surface"></a>
<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#ao"><img width="49%" src="docs/showcase/images/ao-right.webp" alt="Ambient occlusion · On in DM-VulkanLab · Surface"></a>

**[Light shafts](https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#shafts)** &nbsp; · &nbsp; DM-Compressed &nbsp; · &nbsp; Off → On

Look across the catwalk under the lamp on the left. Light shafts make the beam itself visible, like a spotlight in dusty air. RTGI stays on in both shots.

<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#shafts"><img width="49%" src="docs/showcase/images/shafts-left.webp" alt="Light shafts · Off in DM-Compressed"></a>
<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#shafts"><img width="49%" src="docs/showcase/images/shafts-right.webp" alt="Light shafts · On in DM-Compressed"></a>

</details>

<details>
<summary><strong>Display effects</strong></summary>

**[Soft bloom](https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#bloom)** &nbsp; · &nbsp; DM-VulkanLab · Mirror &nbsp; · &nbsp; Off → On

Look along the bright cyan trim above the mirror. A faint halo extends past the edges of the light.

<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#bloom"><img width="49%" src="docs/showcase/images/bloom-left.webp" alt="Soft bloom · Off in DM-VulkanLab · Mirror"></a>
<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#bloom"><img width="49%" src="docs/showcase/images/bloom-right.webp" alt="Soft bloom · On in DM-VulkanLab · Mirror"></a>

**[Auto exposure](https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#exposure)** &nbsp; · &nbsp; DM-VulkanLab · Light &nbsp; · &nbsp; Off → On

See how the dark wall panels and the lit floor change together. The driver adjusts brightness gradually before drawing the HUD.

<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#exposure"><img width="49%" src="docs/showcase/images/exposure-left.webp" alt="Auto exposure · Off in DM-VulkanLab · Light"></a>
<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#exposure"><img width="49%" src="docs/showcase/images/exposure-right.webp" alt="Auto exposure · On in DM-VulkanLab · Light"></a>

**[HDR output](https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#hdr)** &nbsp; · &nbsp; DM-Rankin · SDR preview &nbsp; · &nbsp; 160 nit reference → 400 nit peak

Both images use the same reduced scale to fit this display. The driver replayed one frame through its scRGB output with reference white and expanded scene highlights. These previews cannot reproduce monitor brightness.

<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#hdr"><img width="49%" src="docs/showcase/images/hdr-left.webp" alt="HDR output · 160 nit reference in DM-Rankin · SDR preview"></a>
<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#hdr"><img width="49%" src="docs/showcase/images/hdr-right.webp" alt="HDR output · 400 nit peak in DM-Rankin · SDR preview"></a>

</details>

<details>
<summary><strong>NVIDIA rendering modes</strong></summary>

**[DLSS Super Resolution](https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#quality)** &nbsp; · &nbsp; DM-VulkanLab · Mirror &nbsp; · &nbsp; Native → DLSS Quality

Compare the oblique ceiling strips and the lettering at full size. Quality mode reconstructs the same output resolution from a smaller input.

<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#quality"><img width="49%" src="docs/showcase/images/quality-left.webp" alt="DLSS Super Resolution · Native in DM-VulkanLab · Mirror"></a>
<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#quality"><img width="49%" src="docs/showcase/images/quality-right.webp" alt="DLSS Super Resolution · DLSS Quality in DM-VulkanLab · Mirror"></a>

**[DLAA](https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#dlaa)** &nbsp; · &nbsp; DM-VulkanLab · Mirror &nbsp; · &nbsp; Off → DLAA

Look along the slanted rails. DLAA smooths edges at the full output resolution. Both images are stored losslessly.

<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#dlaa"><img width="49%" src="docs/showcase/images/dlaa-left.webp" alt="DLAA · Off in DM-VulkanLab · Mirror"></a>
<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#dlaa"><img width="49%" src="docs/showcase/images/dlaa-right.webp" alt="DLAA · DLAA in DM-VulkanLab · Mirror"></a>

**[Frame Generation](https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#rates)** &nbsp; · &nbsp; DM-VulkanLab · FPS counter &nbsp; · &nbsp; Off → 2×

Watch the FPS counter. The additional gen FPS line includes generated frames. These are individual samples. A still image cannot demonstrate smoothness.

<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#rates"><img width="49%" src="docs/showcase/images/rates-left.webp" alt="Frame Generation · Off in DM-VulkanLab · FPS counter"></a>
<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#rates"><img width="49%" src="docs/showcase/images/rates-right.webp" alt="Frame Generation · 2× in DM-VulkanLab · FPS counter"></a>

</details>

<details>
<summary><strong>Ultrawide and frame timing</strong></summary>

**[Ultrawide view](https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#wide)** &nbsp; · &nbsp; DM-VulkanLab · Horizontal+ &nbsp; · &nbsp; 16:9 → 32:9

Select **16:9** or **32:9** in the gallery to see how much more of the room fits on either side at the same image height.

<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#wide"><img width="49%" src="docs/showcase/images/wide-left.webp" alt="Ultrawide view · 16:9 in DM-VulkanLab · Horizontal+"></a>
<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#wide"><img width="49%" src="docs/showcase/images/wide-right.webp" alt="Ultrawide view · 32:9 in DM-VulkanLab · Horizontal+"></a>

**[Frame time graph](https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#graph)** &nbsp; · &nbsp; DM-VulkanLab · Mirror

Teal tracks game frame time and gold tracks GPU time. The first grid line marks 16.7 ms, the budget for 60 game frames per second.

<a href="https://hammsoftware.github.io/ut2k4-vulkan-raytracing/#graph"><img src="docs/showcase/images/frame-time.png" alt="DM-VulkanLab frame time graph showing 5.4 ms per game frame and 4.5 ms of GPU time"></a>

</details>
<!-- showcase:end -->

## What changes in the game

- **Ray-traced reflections** show scenery, moving players and weapons on compatible glass, metal and water. Start at two bounces. More bounces can reveal a scene seen through another reflection, at a higher GPU cost. The Classic Sniper Rifle’s red lens and the Lightning Gun’s light blue screen show a magnified view of your aim beneath the original reticle and markings.
- **Global illumination (RTGI)** traces one indirect bounce. **Ambient occlusion (RTAO)** adds contact shadows along seams and under objects. You can enable either independently.
- **Temporal upscaling** uses a lower input resolution, motion vectors and depth to reconstruct the display image. Quality preserves more detail than Performance. Choose native anti-aliasing to keep full resolution.
- **Frame Generation** inserts intermediate images. It leaves the simulation and input sampling rate unchanged. Type `stat fps` to see current and average game FPS. With Frame Generation active, `gen FPS` includes generated frames accepted for presentation. Type `stat fpos` to move the counter.
- **Ultrawide support** includes 21:9 and 32:9. With the game's Horizontal+ setting, you see more on either side while keeping the same vertical view.

## Requirements

For Linux and macOS, use the [manual setup guides](Packaging/Unix/README.md). The following requirements and installer steps apply to Windows.

- **Windows 11 x64** is supported for gameplay. Windows 10 x64 may also work with a suitable Vulkan driver, but is untested and unsupported.
- **Unreal Tournament 2004 with [OldUnreal’s 3374 RC3 community patch for Windows](https://github.com/OldUnreal/UT2004Patches/releases/tag/3374-rc3)**. The [Windows ZIP](https://github.com/OldUnreal/UT2004Patches/releases/download/3374-rc3/OldUnreal-UT2004Patch3374-Windows-d906d39a.zip) has `d906d39a` in its filename. The game inside reports Win64 revision `185bad7f` in `System\Build.ini` and `System\UT2004.log`. The installer checks `Core.dll` and `Engine.dll` against this exact build.
- **Vulkan 1.3** with dynamic rendering and swapchain support. [NVIDIA's DLSS compatibility chart](https://www.nvidia.com/en-us/geforce/technologies/dlss/) and [AMD's FSR 3.1 hardware guide](https://gpuopen.com/learn/amd_fsr_3_1_release/) cover the optional runtimes.
- **.NET Framework 4.8** (4.8.1 on Arm64) and write access to the game folder for installation.

## Install and start

The installer keeps your current renderer selected until you switch.

1. Close UT2004 and UnrealEd. Extract the entire ZIP into a new folder outside your game folder.
2. Run **Vulkan for UT2K4.exe**. Confirm the detected folder or use **Browse** to select `System\UT2004.exe`.
3. Check the game version above the folder. **Patch info** links to the supported [OldUnreal 3374 RC3 Windows patch](https://github.com/OldUnreal/UT2004Patches/releases/tag/3374-rc3) and driver releases. If you have a newer game build, check for a compatible driver before changing your game. After patching, click **Refresh**.
4. Once the game shows **Compatible**, click **Install** next to **Vulkan driver**. For upscaling, install **AMD FSR and Intel XeSS** or **NVIDIA DLSS runtime** according to your GPU. **Test map** is optional.

![The installer showing the driver, both runtime options and the test map as separate options](docs/screenshots/installer.png)

Click **Launch game**. Open **Settings → Display → Render Device**, choose **Vulkan** with the version you installed and confirm the restart.

![Selecting the Vulkan renderer in the UT2004 Display menu](docs/screenshots/display.png)

![Vulkan for UT2K4](docs/screenshots/startup.png)

Open **Settings → Vulkan**, select the effects you want and click **Apply**. Start with two reflection bounces and increase the setting if you have GPU time to spare.

### Display and lighting

- **Frame time graph** plots game frames in teal and measured GPU intervals in gold where timestamps are supported. The first grid line is the 16.7 ms budget for 60 game frames per second. Turn Frame Generation off when comparing scenes.
- **Soft bloom** gives bright surfaces a faint halo. **Auto exposure** adjusts the scene gradually between dark interiors and bright streets, before drawing the HUD.
- **Light shafts** make the beam of a supported spotlight visible in the air. Enable RTGI first.
- **HDR output** on Windows requires Windows HDR to be enabled before starting the game. The driver expands bright scene highlights from the existing 8-bit image into a 16-bit floating-point output. It cannot recover clipped detail. SDR remains available.

The renderer also groups compatible rigid models, reuses texture bindings and narrows mirror work to relevant screen regions. On supported maps, reflections follow sky camera rotation and moving sky meshes, including objects outside the main view. Animated textures and particle layers can differ from the visible sky. With RTGI, recognized materials have distinct highlights and moving characters can cast shadows where their geometry is available.

## DM-VulkanLab

In the Windows installer, add **Test map** and click **Launch Lab** to join a local DeathMatch against three bots, even if your profile is set to spectate. You can also choose **Instant Action → DeathMatch → Vulkan Lab** or type `open DM-VulkanLab` in the console.

![Xan firing a shock projectile at an airborne Gorge in the mirror test](docs/screenshots/lab-duel.png)

Six test rooms share a central corridor. Start at **02 Mirror** and switch reflections off and on. At **05 Motion**, follow the rotor and the pool as you move. At **06 Surface**, compare the metal, shadows and indirect light with each effect switched on separately.

![The pink lights and moving rotor reflected in the Motion pool](docs/screenshots/lab-motion.png)

## Original maps

**DM-Icetomb** • This original map is a great showcase for the raytraced reflections.

![The blue ice hall and its reflections in DM-Icetomb](docs/screenshots/ice-tomb.png)

**DM-Rankin** • Look for the reflection in the glass and the purple light from the Shock Rifle on the floor.

![Reflections on the industrial windows in DM-Rankin](docs/screenshots/rankin.png)

**DM-Corrugation** • The tunnel mouth forms a circle with its reflection in the water.

![The flooded circular tunnel in DM-Corrugation](docs/screenshots/corrugation.png)

**DM-1on1-Albatross** • The water reflects the ruined archway between the banks.

![Running water between the ruins on DM-1on1-Albatross](docs/screenshots/albatross.png)

**CTF-1on1-Joust** • The red team’s statue and the bright doorway ripple across the water.

![Light and shadows in the temple on CTF-1on1-Joust](docs/screenshots/joust.png)

## Update or uninstall

For the manual Linux and macOS packages, follow [the guide for your OS](Packaging/Unix/README.md).

The Windows updater replaces only the driver and menu. To update the installer itself, extract the full ZIP into a fresh folder outside UT2004 and run its EXE.

If a previous uninstall left a modified `VulkanDrv.dll` or `VulkanMenu.u` behind, select **Install…**. Review the backup names and choose **Back up & install**. The installer keeps the originals as dated `.bak` files in `System` and installs fresh copies. **Cancel** leaves everything unchanged. Open **View log** for the result and backup names. **Copy details** includes local paths, so review them before sharing.

**About** shows the installer version. The **Vulkan driver** row shows the installed version. Enter `VULKANVERSION` in the game console to check which driver is loaded.

Close UT2004 and UnrealEd, then click **Check for updates** or **Update**. The app asks before downloading and keeps your settings, test map and optional runtimes. If your installer predates 0.1.4, use the full Windows ZIP to install **AMD FSR and Intel XeSS**.

To switch back, choose the previous renderer under **Settings → Display** and restart. If the game cannot start, close it and UnrealEd, then use **Uninstall** in the driver row with the same Windows account. Remove the optional components separately.

Keep the `System\.ut2004-option-*.dat` files. The installer uses them to track installed files and restore the previous settings. Uninstall preserves modified files, `System\VulkanDrv.ini`, `System\VulkanLook.ini` and logs. Select **View log** if a change fails.

## Version history

| Driver | Main changes |
| --- | --- |
| [0.2.0](releases/v0.2.0.md) | Linux x86_64 and macOS Universal packages. CTF-Paydor Alpha 3 lighting and door support. Additional downloads for Linux ARM64 and the universal Windows installer. |
| [0.1.4](releases/v0.1.4.md) | Radeon FSR 3.1, Intel XeSS and FSR frame generation on Windows. GPU-specific settings, bloom, auto exposure, light shafts, HDR and the frame time graph. |
| [0.1.3](releases/v0.1.3.md) | Backup and reinstall for modified driver files. |
| [0.1.2](releases/v0.1.2.md) | Built-in Windows installer and game build checks. |
| [0.1.1](releases/v0.1.1.md) | Distance-based mesh detail, static geometry reuse and up to 16 mirror surfaces. |
| [0.1.0](releases/v0.1.0.md) | Windows renderer, ultrawide, ray tracing, NVIDIA DLSS, DLAA, frame generation and DM-VulkanLab. |

## Known limits and feedback

This is an experimental release. Some materials still use the game's original lighting. Some off-screen objects can be missing from reflections. Moving objects may leave trails. FSR frame generation can repeat an image during abrupt scene changes. Performance varies with the scene, enabled effects and hardware. See the [rendering notes](https://github.com/HammSoftware/ut2k4-vulkan-raytracing/blob/v0.2.0/RayTracing/README.md) for details.

The Vulkan menu uses `GUIController=VulkanMenu.MenuController` in `UT2004.ini`. This can conflict with other menu mods. The Windows uninstaller restores the previous controller and renderer if the Vulkan entries are still selected.

**Found a bug or have a suggestion?** Please send [ut2k4@hamm-software.com](mailto:ut2k4@hamm-software.com) a screenshot, the map name, your GPU and driver version, your Vulkan settings and the steps to reproduce it.

Download the official package from [Hamm Software's GitHub releases](https://github.com/HammSoftware/ut2k4-vulkan-raytracing/releases). Check the ZIP before extracting it. Use [SHA256SUMS-ARM64.txt](https://github.com/HammSoftware/ut2k4-vulkan-raytracing/releases/download/v0.2.0/SHA256SUMS-ARM64.txt) for Linux ARM64 and the universal Windows installer. Use [SHA256SUMS.txt](https://github.com/HammSoftware/ut2k4-vulkan-raytracing/releases/download/v0.2.0/SHA256SUMS.txt) for the original packages.

Provided as is, without warranty of completeness, compatibility or correct operation. Project code is available under the [Mozilla Public License 2.0](LICENSE). See the [third-party notices](THIRD-PARTY-NOTICES.md) for the UrGLDrv adapter, GPU runtimes and other dependencies.

Developed by Hamm Software | [www.hamm-software.com](https://www.hamm-software.com)
