# Package Vulkan for UT2K4 on Windows x64

Use Windows PowerShell 5.1 from the repository root. Install Python 3.9+, Git, .NET Framework 4.8, Visual Studio with x64 C++20 tools and the Windows SDK. The dependency scripts use `curl.exe` and `tar.exe`.

The installer is an AnyCPU application. Its manifest opts in to native Arm64 execution on Windows 11 24H2 and later. The renderer and GPU runtimes must remain x64 to match the Windows game. Run `python.exe -B Launcher/test_startup.py` on each Windows architecture to check the running installer process and interface on an isolated desktop.

## Build a release

1. Set [VERSION](../VERSION) to a stable `x.y.z` number, for example `0.1.0`. Each component must be between 0 and 65534 with no leading zeros. The installer, DLL, in-game device name and archive name all use this file.
2. Have the compiled [map and materials](../Benchmark/Map/README.md) and [camera route](../Benchmark/Route/README.md) available. Close UT2004 and UnrealEd. Set `$game` below to your UT2004 3374 Win64 folder.
3. Rebuild the menu after every version change. It compiles with UCC in a temporary copy. The main build checks the map, compiles the shaders, renderer, driver and installer, and packages the results.

```powershell
$game = 'D:\Games\UT2004'
python.exe -B Benchmark/Map/rebuild.py $game
.\Benchmark\Route\build.ps1 -GameRoot $game
.\Native\Menu\build.ps1 -GameRoot $game
.\Build.ps1 -FetchDependencies -Compile
python.exe -B Packaging/pack.py --check-metadata
python.exe -B Packaging/pack.py --verify-only
```

`-FetchDependencies` retrieves pinned UrGLDrv sources, Vulkan headers, glslang, NVIDIA DLSS, AMD FidelityFX SDK 1.1.4 and Intel XeSS SDK 3.0.2 files. Omit it when these dependencies are present. Running `.\Build.ps1` without switches repackages existing binaries. Use `-OutDirectory` for a fresh destination if the output contains unmanaged files.

The default outputs are `Dist\Vulkan for UT2K4\` and `Dist\Vulkan-for-UT2K4-v0.1.0-Win64.zip` for version 0.1.0. The packer checks the directory and ZIP against the original inputs. `Driver\Bridge-source.zip` contains project sources, build scripts, tests and selected UrGLDrv files. Review [LICENSE](../LICENSE) and [third-party notices](../THIRD-PARTY-NOTICES.md) before distribution.

See the [Linux and macOS guide](Unix/README.md) for the other two packages.

## GitHub release contract

Run the [installer and updater checks](../DEVELOPMENT.md#targeted-checks) before release. Local packaging does not publish anything.

For the in-app updater, the stable [GitHub release](https://github.com/HammSoftware/ut2k4-vulkan-raytracing/releases) must use tag `vX.Y.Z` and asset `Vulkan-for-UT2K4-vX.Y.Z-Win64.zip` with a GitHub SHA-256 digest. Use `python.exe -B Packaging/pack.py --archive-name` to get the exact filename. The ZIP must retain its `Vulkan for UT2K4/` root folder.

The release workflow expects a short-lived branch named `release-assets/vX.Y.Z` containing the three verified ZIPs at its root. Commit the release notes in `releases/vX.Y.Z.md` and the three lines from `sha256sum Vulkan-for-UT2K4-vX.Y.Z-*.zip` in bytewise filename order in `releases/vX.Y.Z.sha256` with LF line endings. Push the source branch and the staged ZIPs first, then push the matching version tag on the source commit. The workflow checks the version, SHA-256 and ZIP integrity before publishing the archives with `SHA256SUMS.txt`. Remove the temporary branch after verifying all published digests.

The updater checks the download size and digest, then compares the tag with `VERSION` and the DLL file and product versions. It stages only `VERSION`, `Driver/VulkanDrv.dll` and `Driver/VulkanMenu.u`. The running installer applies these files through its built-in C# transaction. PowerShell is a developer build and test dependency only. Use a fresh output directory when switching from an older package with an installation script.
