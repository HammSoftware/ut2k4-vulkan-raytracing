# Developing Vulkan for UT2K4

Follow the [Win64 build and packaging guide](Packaging/README.md) to build the installer, native driver and menu. The Windows build targets **UT2004 3374 Win64, revision `185bad7f`**. Porting to another build requires checking the engine ABI, object layouts, virtual methods and installer hashes together.

## Linux and macOS

Follow the [native build and test guide](Packaging/Unix/README.md). The shared UE2 stream and material interface feeds the same Vulkan renderer through separate Win64 and Itanium ABI bridges. Linux uses SDL3 Vulkan surfaces. The macOS patch ships SDL3 with Metal support, so the Mac driver creates a Metal view on the game thread and attaches MoltenVK to the view. Driver profiles and logs on these systems use the per-user UT2004 System directory.

Linux x86_64, Linux ARM64 and Intel Mac builds registered with the 3374 RC3 engine libraries. Standalone probes passed offscreen and presentation pixel checks and a resize on Linux Mesa llvmpipe with Vulkan validation and on Intel Iris Plus with MoltenVK 1.4.2. Linux tests also checked both D32S8 and D24S8 depth and stencil rejection. The Apple Silicon slice was compiled and linked. These results cover the native interfaces and graphics tests. Full game sessions on Linux and macOS remain unverified.

## AMD and Intel offscreen checks

Run .\Packaging\providers.ps1 to fetch the pinned SDKs. The regular driver uses the PCI vendor of the selected Vulkan physical device. Only ProviderProbe.exe is compiled with the test override. It calls the real libraries on the available hardware.

~~~powershell
.\Packaging\native.cmd providers
Push-Location build\Native
try {
    foreach ($provider in 'FSR','XeSS') {
        $env:UTVK_PROVIDER_PROBE=$provider
        foreach ($mode in 'Quality','Performance','DLAA','FGObject') {
            & .\ProviderProbe.exe $mode
            if ($LASTEXITCODE) {throw "$provider $mode failed"}
        }
    }
} finally {
    Remove-Item Env:\UTVK_PROVIDER_PROBE -ErrorAction SilentlyContinue
    Pop-Location
}
~~~

DLAA selects the native AA slot for each provider. FGObject checks the intermediate position of a moving rectangle, HUD composition and toggling 2x. Keep FG2 as the separate full-height stress test. On the RTX 4070 Ti, the FSR interpolator repeated the real image after a few full-height sweeps over a flat background. An offscreen pass does not establish hardware or WSI compatibility. On physical Radeon and Intel devices check initial mode availability, frame pacing, image stability, map travel and restore after a driver change.


## Render path

1. [VulkanDrv.cpp](Native/Bridge/VulkanDrv.cpp) registers `VulkanDrv.VulkanRenderDevice` and uses UT2004's Win32 viewport. The Win64 interface and material translation come from [UrGLDrv v0.3.6](https://github.com/urpackage-org/UrGLDrv/tree/6ac91d4715c2ff626f9e778af816163732edaef0).
2. [Backend.cpp](Native/Bridge/Backend.cpp) converts bound streams to triangles, evaluates vertex lighting and submits materials, transforms and render targets. [Terrain.inl](Native/Bridge/Terrain.inl) projects terrain textures in world space and reads the layer mask at UV0.
3. [Renderer.cpp](Native/Renderer.cpp) draws through Vulkan 1.3. [Lighting](Core/effects.inl) runs before [DLSS reconstruction](DLSS/resolve.inl). The renderer draws impact projectors at output resolution against the jitter-corrected scene depth. Menus with embedded 3D previews and drop-downs retain their original draw order at output resolution. [Vertex history](Native/Bridge/VertexHistory.inl) tracks consecutive poses of animated instances and falls back to camera motion when the match is ambiguous.
4. [Ray queries](RayTracing/README.md) traverse level geometry and live triangles in world space. The world fragment shader and compute pass share [lighting and specular paths](RayTracing/reflections.glsl). The [lab mirror](Benchmark/Map/README.md) reflects camera rays at the panel and samples material data at the closest hit. On supported devices the renderer also reprojects the reflected hit for DLSS.
5. [NVIDIA Frame Generation](DLSS/generation.inl) runs after DLSS Super Resolution or DLAA. NGX capability checks gate 2× and 4× independently. Each real and generated image gets impact projectors, the weapon and the HUD in that order at full resolution. The generated images interpolate the clip position of each mark and test visibility against the real frame's scene depth. Shadow render targets remain in the scene pass.

## Startup

The Win64 bridge starts Vulkan device creation in `DeviceInit`, while UE2 loads packages. The window thread checks presentation support on the actual surface, creates the swapchain and removes the loading message after the first presentation. Large batches of texture uploads include only the images referenced by the frame. The renderer retains the other mip chains for later draws.

On NVIDIA adapters that expose the packaged device extensions, the renderer reserves those extensions and checks the live NGX requirements alongside swapchain and pipeline creation. Before returning the viewport to UE2, it joins discovery, validates the saved profile and creates the requested DLSS and Frame Generation contexts. If discovery fails, the supported native lighting settings remain active. A cold NGX runtime can add several seconds to the loading screen.

The stock intro and direct map launches use the same startup path. The first 3D frame already uses the final resolution, motion buffers and lighting settings. Entering the menu or losing sight of the logo no longer triggers a profile change. With UTVK_PROFILE enabled, check that `Startup restored VKM3 OK` precedes `Startup profile and pipelines ready` for a supported saved version 3 profile. Check the first and final menu status replies against the saved modes.

[Pipeline warmup](Native/PipelineWarmup.inl) starts two compiler workers during loading. Vulkan 1.3 dynamic state handles culling, depth, stencil, bias and vertex strides. The instance stream carries layer, surface and ray flags per draw. Deferred overlays have a separate stream because their draws are reordered. The common opaque path retains a specialized shader. Only the render thread uses the graphics pipeline map. It consumes finished handles on a miss and can build other combinations on demand. A device-local Vulkan cache serves both graphics and compute. Passing motion scale with the transform lets graphics pipelines survive DLSS resolution changes. On map travel the renderer keeps them until the logical device is released.

With `UTVK_PROFILE=1`, inspect `Pipeline stall`, `Lighting pipeline` and `Graphics pipelines` in `VulkanBackend.log`. The latter reports the maximum time in synchronous graphics pipeline creation. Check `Slow frame` in `VKDriver.log` for collection and rendering times of at least 30 ms combined. This includes CPU bitmap preparation and the volume of new texture data. Screenshot readback, settings changes, first-use uploads and importing a map can also affect frame times. Compare like-for-like driver cache states.

On devices with BC compression, the bridge uploads DXT1, DXT3 and DXT5 mip chains directly in BC1 RGBA, BC2 and BC3 format. It tests alpha coverage in the packed blocks and decodes a reduced colour copy for live reflection hits. The copy survives profile switches and expires with the engine texture. Single-level textures, unsupported formats and devices without BC compression keep the RGBA path. The Mips probe checks the sampler and changes format under the same texture ID.

With ray reflections enabled, the bridge captures pickup geometry once per new skin atlas even if the opening view has no reflective material. Texture uploads prioritize all inputs needed for the current frame. When more than 1 MiB is pending, up to four additional unused textures totaling at most 1 MiB can be uploaded per frame.

Raster streams, staging buffers and host-visible ray data use persistent coherent mappings. The frame fence protects each reuse. Growing a buffer or releasing the device ends the mapping. Device-only acceleration structures and their scratch buffers stay unmapped. Use the Mips, Mirror and Surfaces probes to exercise replacement, readback and scene changes.

Run the isolated startup test with the game and editor closed.

```powershell
.\Native\Menu\test_menu.ps1 -GameRoot $GameRoot -StartupDriver "$PWD\build\Native\VulkanDrv.dll" -Shield
```

In `Results/Startup-<driver hash prefix>`, compare `Startup ready` and `Startup frame 1 after` in `VKDriver.log`. Both measure from viewport attachment. The latter includes UE2 scene collection and the first frame submission. Neither includes the preceding engine launch. `Start.log` records UE2 startup time separately. `VulkanBackend.log` shows worker timings and profile restoration. The optional `-Shield` step travels locally to CTF-Magma and captures the same Super Shield Pack from two angles.

## Ultrawide HUD

The bridge shifts stock Canvas tiles at the four corners into a centred 16:9 rectangle on wider screens. The clock, adrenaline, health, shield and ammo keep their pixel sizes. The weapon bar, team score, crosshair, menus and 3D views keep their original projections. The bridge recognizes the stock HUD atlases by package and group. Custom HUD textures can still use the full screen.

Use `-SceneCheck Wide` with `-StartupDriver` to capture a fixed view at 1920, 2560 and 3840 pixels wide. All three use a height of 1080 pixels. The fourth capture shows the reflection dropdown at 32:9. The test automatically runs `Native/Menu/check_wide.ps1` to compare the edges of the HUD icons and digits at the expected offsets. The checker can also read a saved capture folder. `Native/Bridge/StreamTests/hud.cpp` exercises both indexed and expanded Canvas tiles without a game or GPU.

## Materials

The bathroom panel in CTF-Paydor-Alpha-2 uses the physical BadSpiegel mesh transform. The bedroom mirror uses the bounds of the narrow metal BSP insert between the wooden rails. Reflective glass is attached to the visible window, table and shower materials, so a broken pane stops reflecting when the game stops rendering it. The fragment shader reflects 8% head-on and raises that fraction at grazing angles. The two Paydor window material names select a 1.33 multiplier on this fraction, giving 10.64% head-on and saturating at 100%. The table and shower keep their previous response. Two faces share the reflection and retain a light tint, allowing the scene behind the glass to show through. Disabling reflections preserves the original materials. Reflections outside the view may use approximate mesh colours or lighting.

Run `-Materials` in place of `-Shield` for paired captures with reflections toggled. The checks cover the bedroom mirror bounds, transmitted street contrast and colour, and the difference in brightness across the tabletop. The route also compares the floor illumination from the vials and +25 pack against hidden pickups. It samples both the banner and a distant ridge in CTF-Magma. Rerun `Native/Menu/check_materials.ps1` and `Native/Menu/check_shadows.ps1` on a saved `Results/Materials-<hash>` directory without launching the game. The GPU `World` probe checks red and green ray hits, transmission of a blue background in both draw orders and the original glass with reflections off. It grows the live scene and skin storage independently.

[SurfaceLayers](Native/Bridge/Surface.inl) handles the CTF flag's scrolling colour overlay and separate gloss mask. The diffuse alpha still controls the fabric outline. First-person geometry with an environment layer uses half the reflection weight in both the cubemap and ray-query paths. World reflections retain their full weight.

The opaque gold face of the Shield Pack uses its projected, animated gradient to tint ray hits. Its glass rim and energy trail use their own materials. `probe.exe World` changes the colour of an object behind the viewer to verify the reflection independently of global illumination. It also checks the texture fallback.

The bridge applies the requested colour clear and carries linear distance fog with each world draw. It recognizes the hot lake, flows and sky materials by their original names in `SC_Volcano_T`. Vertex alpha selects between the lake's two animated coordinate sets. Rock trims use the authored emission mask. Opaque hot draws tag the scene alpha for the optional [glow filter](Lighting/glow.glsl). Its two pipeline variants share the same ray scene. No level or texture package needs modification.

## Static mesh detail

[LevelMeshes.inl](Native/Bridge/LevelMeshes.inl) can generate two smaller triangle lists for opaque USX sections during ray-scene import. The targets are 48% and 15% of the original triangle count. A section may retain more detail or have no reduced level. Open boundaries, split seams, the local surface error estimate and winding checks take priority. Every corner still references the original index stream. The acceleration structures and game collision keep the full geometry.

[Backend.cpp](Native/Bridge/Backend.cpp) checks the submitted triangle positions against the imported section before using its index lists. The projected error estimate uses the closest depth of the section bounds, projection scale and viewport dimensions. The two thresholds are 1.10 and 1.45 pixels, with 14% hysteresis when moving closer. The original mesh takes precedence within 256 depth units and at horizontal projection scales of 2 or higher. Each reduced buffer is created on first use and charged against the prepared batch budget. Under memory pressure a finer level can be used instead.

With upscaling, ordinary views use the geometric mean of internal and output pixel densities, bounded below at 80% of output density. Zoomed views above a horizontal projection scale of 1 keep the original thresholds. The adjustment affects only raster LOD.

With `UTVK_PROFILE=1`, the static overlap line reports the counts for L1 and L2, triangles saved relative to the submitted draw, and the horizontal projection scale. Compare fixed views before, during and after zoom. A decrease in submitted triangles need not reduce CPU frame time. UE2 visibility and draw submission happen earlier.

The [geometry checks](Native/Bridge/StreamTests/bsp.cpp) cover boundaries, seams and mirrored winding. The [selection checks](Native/Bridge/StreamTests/canvas.cpp) exercise both levels, hysteresis, scope zoom, memory pressure and the separate live-ray path.

## Texture filtering

[The texture decoder](Native/Bridge/Decode.inl) keeps the consecutive mip levels supplied by UE2 for 2D textures. [Vulkan uploads](Native/Textures.inl) transfer the chain in one copy per texture. World surfaces use trilinear filtering with up to 4× anisotropy where supported. The mip bias follows the ratio between render and output resolution. Canvas glyphs and impact projectors sample the top level to retain fine strokes. The renderer leaves single-level textures, render targets and packed cubemap faces at their original resolution.

## Testing pixel output

For the optional display path, build with `Packaging\native.cmd display-test`. Run `DisplayTest.exe` from `build\Native`. This offscreen GPU test uses an odd-sized target, a black pixel, HUD white on black, a translucent overlay, a scene highlight and a grey exposure chart. It reads back 16-bit floating-point scRGB and 8-bit graded output. Confirm the HDR desktop and physical presentation separately on an HDR monitor.

For image tests on a private HammTest desktop, set `$env:UTVK_TEST_OFFSCREEN='1'` in the test shell. This keeps native rendering, DLSS and readback active while skipping the swapchain. Clear the variable for presentation, window and frame-pacing tests. With `UTVK_PROFILE=1` the Vulkan backend also logs the time spent waiting for fences, acquiring images and presenting them. These waits can dominate a run on an inactive desktop.

## Measuring frame time

The optional **Frame time graph** keeps 144 real frame intervals. Each generated image shows the same sample until the next real frame. The labels average the latest twelve samples. `UTVK_PROFILE=1` enables per-pass timing without the graph. The driver reads Vulkan timestamps after the existing frame fences signal. It uses the selected queue's valid bit count and the device timestamp period. The `GPU timestamps` line in `VulkanBackend.log` averages 24 frames, skipping gaps between generated-frame submits. These elapsed intervals can include waits within a submission. They are not utilization percentages. CPU collection, submission and GPU execution can overlap.

Compare runs with profiling and the graph off for frame rate. Use a separate diagnostic run to inspect `Render CPU`, `Bridge CPU`, `interface CPU`, `Rigid frame` and `GPU timestamps`. Keep simulation speed, camera, level packages, display size, game options and upscaler fixed. For an A/B test record actual game ticks without generated frames. Warm up each viewpoint and capture screenshots outside the timed interval.


With the game closed, run the Sky test on its isolated desktop. It measures 48 game ticks after 32 warm-up ticks at the same camera on CTF-Paydor-Alpha-2. Screenshot readback starts after the timed interval. Compare the same resolution, DLSS mode and lighting settings on the same GPU. The reported rate excludes generated frames and does not measure monitor refresh.

```powershell
$env:UTVK_PROFILE = "1"
.\Native\Menu\test_menu.ps1 -GameRoot $GameRoot -SkyDriver "$PWD\build\Native\VulkanDrv.dll"
Remove-Item Env:\UTVK_PROFILE
```

Use `-FrameDriver` in place of `-SkyDriver` and add `-FrameOverlays` to test 1920 × 1200 with DLSS Quality, 2× generation, RTGI, RTAO, reflections and four bounces. After timing, the script captures the park before and after three Assault Rifle shots. A separate control image adds a row of three BulletDecal actors independent of the weapon. The last capture shows the expanded bounce list. Use `probe.exe FG2` for direct readback of intermediate images.

Use `-FrameSurfaces` to include the first-person model, grass, pavement and both flags. The game log records the detail flag and decal stay scale for each shot. The game randomizes decal lifetimes, so the late capture may already have fewer impacts. The driver draws only projectors submitted by the engine. `-MagmaTravel` adds a local map change to CTF-Magma after this sequence, checks the sky and lava and saves both views in the same results directory.

At 8:1 compression, a single dark texel can fall between the centre and quarter-pixel samples of an impact. [The shader](Native/world.frag) now adapts the sample count on each axis above four texels per pixel. `probe.exe Overlay` and `probe.exe FG2` check 16 successive hits with this exact spacing.

With the game closed, run the [Assault Rifle test](Native/Menu/Smoke/Impacts.uc) on the isolated desktop with a GPU supporting DLSS Quality and 2× Frame Generation.

```powershell
.\Native\Menu\test_menu.ps1 -GameRoot $GameRoot -StartupDriver "$PWD\build\Native\VulkanDrv.dll" -ImpactSeries
```

Each run fires 16 single shots and an eight-round burst, then adds four control decals on the park terrain. [The report](Native/Menu/check_impacts.py) matches hits to projector centres and checks real and generated pixels from the first nonzero vertex alpha. See `Results/Impacts-<hash>/FG0` and `FG2`. The fixed view hides the weapon to avoid recoil covering the measurements. The test covers this terrain and camera only. GPU readback affects timing, and UE2 controls decal expiry.

Use `-DistantImpacts` in place of `-ImpactSeries` to repeat the series 360 Unreal units higher. Results go to `Results/DistantImpacts-<hash>`. Coincident pixel locations at different world depths remain separate observations.

Use `-LabImpacts` in place of `-ImpactSeries` for the DM-VulkanLab floor at 1920 × 1080. Add `-LabHeight 1200` for 1920 × 1200. Both modes time 192 game ticks at a fixed camera before enabling GPU readback, then compare the hit positions against both phases. On a dark floor, very low initial alpha can darken all three channels by a few levels. The test accepts this signal only if six or more pixels darken in all channels and that phase subsequently reaches normal visibility. The optional `-LabLowThreshold` control runs FG 2× with MinDesiredFrameRate set to 20 in the private INI.

Use `-SceneCheck Preview` with the same startup driver to check the Vulkan Lab map record, load the embedded preview `DM-VulkanLab.VulkanLabPreview` and description through the game cache, and render them before travelling to the map.

The profile logs CPU time for collection and submission every 24 frames. [Draw grouping](Native/Bridge/Batch.inl) combines adjacent compatible triangle lists after motion matching and preserves their submission order. Compare the draw counts before and after grouping in the same profile line. An indexed draw can reuse decoded, lit vertices and world triangles when the stream generations, index data, transforms, material and lighting state match. The cache grows on demand up to a trim threshold of 160 MiB or 6,144 entries. Eviction starts with meshes unused for 120 frames, then 24, then one. This keeps both sides of a quick camera turn resident when capacity allows. Dynamic vertex streams bypass it.

Large terrain layers with fixed lighting can reuse their vertex buffer as the visible index list changes. The bridge checks every incoming index against the original vertex range. Terrain that needs live ray geometry keeps the regular path. Rotating models can reuse decoded positions, normals, UVs and indices while lighting and motion are evaluated for the current transform. The model input cache has a 24 MiB budget per level. A buffer upload changes the generation and invalidates the corresponding input.

The [bridge](Native/Bridge/Backend.cpp) checks `UTVK_TRACE` once per frame during collection. For triangle lists with 16-bit indices, the CPU cache starts at 32 triangles. This includes many small grass patches. Rigid, alpha-blended terrain grass without vertex lighting shares its immutable local mesh across transforms. Each instance retains its two clip transforms, tint and distance-dependent cutoff. The renderer uses an indexed instanced draw only for adjacent copies of the same mesh with matching view, textures, depth, stencil, fog and material state. A clear or a different draw breaks the run. Other ground cover keeps its streamed fade updates. With `UTVK_PROFILE` enabled, the `Decoded vertices` line counts freshly processed ground cover, terrain and dynamically lit vertices in the sampled frame. These categories can overlap.

With profiling on, compare `Cover frame` in `VulkanBackend.log` to the submitted geometry in `VKDriver.log`. The bridge counts logical draws before GPU instancing. The former log reports how many patches were actually submitted in how many indexed commands. An off-screen patch is still culled by UE2. Both the reused mesh and its individual fades are covered by `StreamTests/canvas.cpp`. The instancing shader uses a dense matrix stream for both cover and eligible opaque rigid meshes. The ordinary style stream retains the draw index. `Rigid frame` counts the rigid instances and their indexed commands. Order, vertex lighting, topology, texture, pipeline and render state must agree for a run to be combined.

For the fixed park view, use `Native/Menu/test_menu.ps1` with `-Performance -Grass`. Check two corresponding runs offline with `Native/Menu/check_benchmark.ps1 -Reference <before> -Candidate <after> -ExpectedGrassInstances 435`. This checks one indexed submission for the park at six samples across both passes on the lighter Alpha-2 map. Use 1508 for the preceding dense layout. The count is specific to this route and map. Omit the option for other views.

On a cache hit, indexed ranges of at least 128 vertices can reuse a shared Vulkan vertex and index buffer. Per-vertex animation, projectors and extra material streams stay on the ordinary path. The `Retained raster` counter is a subset of the reported geometry. Counts include first uploads into the buffer. A draw holds its mesh until submission so replacing a stream mid-frame preserves earlier draws. The buffer starts at 64 MiB plus headroom. It repacks after the frame fence when full. Run `probe.exe Surfaces` to check indexing, rebinding and invalid input, and `StreamTests/canvas.cpp` to check replacement and animation.

Smaller repeated parts and reduced LOD meshes can also use the shared buffer when vertices, lighting and indices match exactly. Before instancing, the bridge tests the bounds of each placement against the four side planes with a guard band for jitter. The ray scene retains off-screen geometry. Under `UTVK_PROFILE=1`, `Raster culling` reports how many placements this removed from the sampled frame. `StreamTests/batch.cpp` checks the frustum edges and shared mesh placements.

The stock red and blue flag lights use 20% gain within 48 units of the camera and return smoothly to full strength by 128 units. This also applies when standing close to a flag base. The ray scene uses the source colour independently of per-mesh UE2 lighting fades.

The `Resident` line in `VKDriver.log` reports how many live triangles stayed on the GPU at the sample and how often the resident list changed in the last 24 frames. `Cache` also counts prepared triangles submitted to the moving BLAS. Every twelve frames the bridge promotes batches with at least eight consecutive appearances. A changed or missing batch leaves immediately. Compare with `Resident GPU` in `VulkanBackend.log` for actual reuse and rebuild counts over 24 ray frames. Empty frames with no rebuild contribute to neither count. Resource replacement can require a fresh upload even when the list is unchanged. `probe.exe Mirror` exercises the separate [live acceleration structures](RayTracing/README.md).

The bridge can collect the next frame while the GPU finishes presentation. Each output in a generation cycle has its own command buffer and completion fence. The renderer waits for pending submissions before reusing shared GPU buffers, resetting the command pool or reading back pixels. [The static GPU fixture](Native/Bridge/StreamTests/scene.cpp) uses one common material and a fixed view without UE2, generation or presentation. It isolates the cost of ray tracing and cannot measure the gains from grouping game draws or reusing live geometry.

### Measuring real frame times

Use the isolated desktop runner with a closed game. The test copies the driver into a separate test installation and leaves the installed profile alone.

```powershell
.\Native\Menu\test_menu.ps1 -GameRoot $GameRoot -StartupDriver "$PWD\build\Native\VulkanDrv.dll" -Performance
```

For comparisons with an archived driver, add `-BenchmarkMenu <path-to-VulkanMenu.u>` to load its matching interaction code in the isolated copy. Mixing a previous driver with the current menu can change the number of submitted actors.

[Performance.uc](Native/Menu/Smoke/Performance.uc) runs two passes through a park view, a city overview and a moving camera on CTF-Paydor-Alpha-2. Each section allows 32 warmup ticks, then measures 96 intervals with the game clock. The moving camera advances six Unreal units per tick. The first pass captures images outside the measured intervals. The preset uses 1920 × 1200, DLSS Quality, RTGI, RTAO, reflections with four bounces and frame generation off. `Results/Performance-<hash>/<timestamp>` contains the CSV, images, profile logs and raw milliseconds in `Start.log`. Combine sections by dividing total frames by total seconds. Check `DropDetail` and the restored settings before comparing runs.

Use `-PerformanceFG2` alongside `-Performance` to request 2× frame generation and verify that it ran. The timer still counts game ticks. Add one of `-Road`, `-Grass` or `-Turns` to select the two asphalt transitions and lamp, the same transitions and a dense grass view, or three moving views respectively. For the park and street route the scratch copy also includes the waterfall material and weapon locker dependencies. Confirm matching ray level counts before comparing frame times. Run only on a separate inactive desktop through the isolated launcher.

The Win32 swapchain prefers Mailbox for both real and generated frames. A newer frame can replace a pending real or generated frame before scanout. FIFO remains available when Mailbox is unsupported or ordered presentation is needed. With FIFO, 2× generation can limit a 60 Hz display to 30 game ticks per second. Below MinDesiredFrameRate the game can omit high-detail effects such as BulletDecal before submitting any geometry. Set `$env:UTVK_FIFO='1'` in the benchmark shell to repeat the run with FIFO, then clear it with `Remove-Item Env:\UTVK_FIFO`. Compare the presentation mode and fence timings in `VulkanBackend.log`. Game ticks, generated frames and monitor refreshes are separate measurements.

Changing only Frame Generation between off and 2× or 4× waits for the outstanding frame fences and updates the NGX interpolation feature. The real output remains available to `SHOT`. DLSS Super Resolution, its evaluation counter and the ray scene stay live. The first frame after enabling FG seeds its new interpolation history. If NGX creation fails, FG stays off and the menu reports an error. Switching directly between 2× and 4× still uses the full settings path.

The 3374 Win64 bridge follows the FStats origin and UEngine frame-rate flag for the optional third `stat fps` line. The caption uses Canvas.MedFont and the same single DrawText call as the other rows. At each BeginFrame the sampler divides the change in the successful swapchain present counter by the elapsed wall time. It restarts on a generation change, swapchain recreation or pause longer than a second. The output includes real frames. It does not imply completion on the monitor.

Ammunition uses one small neutral spotlight per pickup. Stock material and section checks select the UV windows in `Lighting/ammo.glsl`. Test the original texels for the display colour before applying the half-strength glow. Both raster shading and reflected hits use the same test. The additional coloured light uses the transformed panel centre and normal from the pickup pose. Unmatched skins and plain metal receive no coloured halo. `probe.exe Surfaces` checks lit and inert texels and `probe.exe Distance` covers the directional light.

Run `probe.exe FG2` or `probe.exe FG4` on a supported adapter to check the retained real image and DLSS counter, the first two frames after reactivation and rejection of an unsupported combination. With `UTVK_PROFILE` enabled, a successful toggle logs `retained SR and scene` in `VulkanBackend.log`.

## Game integration

The installer sets `GUIController=VulkanMenu.MenuController` in the `[Engine.Engine]` section of `System\UT2004.ini`. The Display tab uses the stock renderer switch and restart dialog. The caption includes the release version, while the registered class stays fixed. `VULKANVERSION` returns the running driver's version.

The Vulkan tab uses `VULKANMENU STATUS 3` and `VULKANMENU APPLY 3 <SR> <FG> <GI> <AO> <reflections> <bounces>`. The driver validates requested features against device capabilities and saves successful selections to `System\VulkanDrv.ini`. The bounce limit is 1 through 4. Version 1 and 2 profiles default to two bounces. Version 1 enables reflections on compatible hardware. See [MenuProtocol.h](Native/Menu/MenuProtocol.h) for the protocol and [VulkanPanel.uc](Native/Menu/VulkanMenu/Classes/VulkanPanel.uc) for the controls.

[Hamm Software](https://www.hamm-software.com) and the project URL appear in **About**. The build takes the installer and DLL versions from `VERSION`. The EXE includes the [installation transaction](Launcher/LocalInstall.cs). The GUI, driver updater and command line run it in process. Windows PowerShell is only needed for development tasks such as building and testing.

Driver installation records the release, original controller and renderer, file identities and hashes in a per-user Windows DPAPI receipt. Receipts from the original installer remain valid. A verified legacy installation can upgrade to 0.1.0 or later. A versioned installation requires a strictly newer release for a normal update.

For automation, run the packaged `Vulkan for UT2K4.exe` with the arguments below and capture stdout and stderr. An exit code of zero means success. Use an absolute game directory. The EXE always reads package assets from its own directory.

```text
-Mode Status -Component Driver -Game "D:\Games\UT2004"
-Mode Update -Component Driver -Game "D:\Games\UT2004" -Reinstall
```

Status verifies both driver files and returns `NONE`, `LEGACY` or `x.y.z`. The second command explicitly replaces a local build with another build of the exact same version. Both INI files retain their current settings. The same ownership checks and rollback apply. Use `-Mode Install` or `-Mode Uninstall` with `-Component Driver`, `-Component Lab` or `-Component DLSS` to manage an individual component.

With no driver receipt, a plain install refuses to overwrite an existing driver or menu. The GUI offers to back up the originals. The equivalent explicit CLI flag is `-Mode Install -Component Driver -Game "D:\Games\UT2004" -BackupExisting`. The transaction retains the originals under unique names next to the files and reports the paths. The new receipt covers only the newly installed files. A failed transaction restores the original names.

## Targeted checks

Run the following from the repository root with Windows PowerShell 5.1. The installer suite uses temporary fixtures. The updater suite uses the built installer and synthetic downloads without contacting GitHub.

```powershell
.\Tools\test_installer.ps1
.\Launcher\test_updates.ps1
python.exe -B Launcher/test_startup.py
python.exe -B Launcher/test_startup.py --recovery-game 'D:\Games\UT2004' 'Dist\Vulkan for UT2K4\Vulkan for UT2K4.exe'
```

The presentation probe uses an inactive desktop and requires compatible NVIDIA hardware for DLSS and Vulkan ray queries. It checks presentation, depth, camera motion, live changes and window recovery.

```powershell
python.exe -B Native/test_present.py
python.exe -B Native/test_fullscreen.py
Push-Location build\Native
.\probe.exe Mips
.\probe.exe Surfaces
.\probe.exe Distance
.\probe.exe World
.\probe.exe Mirror
.\probe.exe Projector
.\probe.exe Overlay
.\probe.exe FG2
Pop-Location
```

For game integration, close the game and editor first. Set `$game` to the supported installation. The scripts run separate copies on an inactive desktop. Skip game tests if desktop isolation is unavailable.

```powershell
$game = 'D:\Games\UT2004'
.\Native\Menu\test_menu.ps1 -GameRoot $game -NativeDriver -StartRenderer Anti -WithDLSS -VerifyRestart
.\Native\Menu\test_menu.ps1 -GameRoot $game -NativeDriver -WithDLSS -Travel
```

The presentation probe and [optional camera route](Benchmark/Route/README.md) exercise specific workloads. Their results do not establish a general frame-rate improvement.

Project code uses [MPL 2.0](LICENSE). See [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) for dependencies.
