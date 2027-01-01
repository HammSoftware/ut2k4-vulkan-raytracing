# Vulkan for UT2K4

**A native Vulkan renderer for Unreal Tournament 2004.** Select Vulkan in the game's Display menu to add ray-traced reflections, indirect lighting, contact shadows and NVIDIA DLSS to the maps you already play.

[Download 0.1.3 for Windows 11 x64](https://github.com/HammSoftware/ut2k4-vulkan-raytracing/releases/download/v0.1.3/Vulkan-for-UT2K4-v0.1.3-Win64.zip) · [Requirements](#requirements) · [Installation](#install-and-start) · [Screenshots](#original-maps)

![Two UT2004 fighters in the mirror chamber at DM-VulkanLab](docs/screenshots/vulkan-lab.png)

UT2004 loads `VulkanDrv.VulkanRenderDevice` as a render device. The driver draws the game directly through Vulkan 1.3. **There is no DirectX or OpenGL wrapper.** The installer adds the renderer to an existing installation of the game. Your current renderer stays selected until you switch.

## What changes in the game

- **Ultrawide support** includes 21:9 and 32:9 displays. With the game’s Horizontal+ field of view, you see more on either side while keeping the same vertical view.
- **Ray-traced reflections** show moving players, weapons and scenery in compatible glass, metal and water. Try walking sideways in front of the Lab mirror. You can trace one to four bounces. Two is the default.
- **Global illumination (RTGI)** lets light bounce once from a nearby surface. At the Lab's Surface station, watch the colour of the lava spill onto the blocks.
- **Ambient occlusion (RTAO)** adds soft shadows where objects meet. Look under the blocks and along the seams between walls and floors.
- **DLSS Super Resolution** reconstructs the picture from a lower resolution. **DLAA** smooths edges at the full display resolution. Choose one of these modes to enable **NVIDIA Frame Generation** on supported hardware.
- **Frame Generation** inserts extra frames between rendered ones. It smooths motion without changing the speed of the game or how often input is sampled. Type `stat fps` in the console to see current and average game FPS. With Frame Generation on, `gen FPS` includes the generated frames accepted for presentation. Your display may show fewer frames. Type `stat fpos` to move the counter.

With reflections on, the Classic Sniper Rifle also shows the aiming point in the small red lens on the weapon. Your normal zoom controls stay the same.

## Requirements

- **Windows 11, 64-bit** is the supported operating system. Windows 10 x64 may also work with a suitable [Vulkan driver](https://developer.nvidia.com/vulkan-driver), but is untested and unsupported.
- **Unreal Tournament 2004 with [OldUnreal’s 3374 RC3 community patch for Windows](https://github.com/OldUnreal/UT2004Patches/releases/tag/3374-rc3)**. The [Windows ZIP](https://github.com/OldUnreal/UT2004Patches/releases/download/3374-rc3/OldUnreal-UT2004Patch3374-Windows-d906d39a.zip) has `d906d39a` in its filename. The game inside reports Win64 revision `185bad7f` in `System\Build.ini` and `System\UT2004.log`. The installer checks `Core.dll` and `Engine.dll` against this exact build.
- **A GPU and driver with Vulkan 1.3**, dynamic rendering and swapchain support. Install a current graphics driver and check its Vulkan support.
- **NVIDIA GeForce RTX** for supported ray-traced reflections, RTGI and RTAO in this release. We plan to test and support AMD and Intel GPUs for Vulkan and ray tracing in future releases.
- **NVIDIA DLSS runtime** for DLSS and DLAA. The installer includes it as an optional component. GeForce RTX 20 series and newer support Super Resolution and DLAA. Frame Generation requires RTX 40 series or newer for 2× and RTX 50 series for 4×. The menu shows the modes reported by your driver and runtime. [NVIDIA DLSS compatibility](https://www.nvidia.com/en-us/geforce/technologies/dlss/)
- **.NET Framework 4.8** and write access to the game folder for installation.

## Install and start

This build installs, checks, updates and removes files directly in **Vulkan for UT2K4.exe**. It requires no PowerShell scripts or changes to your script execution policy.

1. Close UT2004 and UnrealEd. Extract the entire ZIP into a new folder outside your game folder.
2. Run **Vulkan for UT2K4.exe**. Confirm the detected folder or use **Browse** to select `System\UT2004.exe`.
3. Check the game version above the folder. **Patch info** links to the supported [OldUnreal 3374 RC3 Windows patch](https://github.com/OldUnreal/UT2004Patches/releases/tag/3374-rc3) and driver releases. If you have a newer game build, check for a compatible driver before changing your game. After patching, click **Refresh**.
4. Once the game shows **Compatible**, click **Install** next to **Vulkan driver**. Install **NVIDIA DLSS runtime** and **Test map** if you want to use those features.

![The installer showing the Vulkan driver, NVIDIA runtime and Test map as separate options](docs/screenshots/installer.png)

Click **Launch game**. Open **Settings → Display → Render Device**, choose **Vulkan 0.1.3** and confirm the restart.

![Selecting the Vulkan renderer in the UT2004 Display menu](docs/screenshots/display.png)

Open **Settings → Vulkan**, select the effects you want and click **Apply**. Start with two reflection bounces and increase the setting if you have GPU time to spare.

![The in-game Vulkan tab with DLSS, Frame Generation and ray tracing controls](docs/screenshots/settings.png)

## DM-VulkanLab

Install **Test map** and click **Launch Lab** to join a local DeathMatch against three bots, even if your profile is set to spectate. You can also choose **Instant Action → DeathMatch → Vulkan Lab** or type `open DM-VulkanLab` in the console.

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

To get the new installer, extract the full ZIP into a fresh folder outside UT2004 and run its EXE. The in-app updater replaces only the driver and menu. You can keep your existing installation.

If a previous uninstall left a modified `VulkanDrv.dll` or `VulkanMenu.u` behind, select **Install…**. Review the backup names and choose **Back up & install**. The installer keeps the originals as dated `.bak` files in `System` and installs fresh copies. **Cancel** leaves everything unchanged. Open **View log** for the result and backup names. **Copy details** includes local paths, so review them before sharing.

**About** shows the installer version. The **Vulkan driver** row shows the installed version. Enter `VULKANVERSION` in the game console to check which driver is loaded.

Close UT2004 and UnrealEd, then use **Check for updates** or **Update** in a newer package. The app asks before downloading. Updates replace the driver and the menu together. They preserve your renderer selection, installer, test map and NVIDIA runtime.

To switch back, choose the previous renderer under **Settings → Display** and restart. If the game cannot start, close it and UnrealEd, then use **Uninstall** in the driver row with the same Windows account. Remove the optional components separately.

Keep the `System\.ut2004-option-*.dat` files. The installer uses them to track installed files and restore the previous settings. Uninstall preserves modified files, `System\VulkanDrv.ini` and logs. Select **View log** if a change fails.

## Known limits and feedback

This is an experimental release. Some materials still use the game's original lighting. Some off-screen objects can be missing from reflections. Moving objects may leave trails. Performance varies with the scene, enabled effects and hardware. See the [rendering notes](https://github.com/HammSoftware/ut2k4-vulkan-raytracing/blob/v0.1.3/RayTracing/README.md) for details.

The Vulkan menu sets `GUIController=VulkanMenu.MenuController` in `System\UT2004.ini`. This can conflict with other menu mods. Uninstall restores the previous controller and renderer if the Vulkan entries are still selected.

**Found a bug or have a suggestion?** Please send [ut2k4@hamm-software.com](mailto:ut2k4@hamm-software.com) a screenshot, the map name, your GPU and driver version, your Vulkan settings and the steps to reproduce it.

Download the official package from [Hamm Software's GitHub releases](https://github.com/HammSoftware/ut2k4-vulkan-raytracing/releases). Compare the ZIP's SHA-256 checksum with the published `SHA256SUMS.txt` before extracting the archive.

Provided as is, without warranty of completeness, compatibility or correct operation. Project code is available under the [Mozilla Public License 2.0](LICENSE). See the [third-party notices](THIRD-PARTY-NOTICES.md) for the UrGLDrv adapter, NVIDIA runtime and other dependencies.

Developed by Hamm Software | [www.hamm-software.com](https://www.hamm-software.com)
