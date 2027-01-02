# World-space ray queries

Enable **RTAO** for contact shading or **RTGI** for real-time direct lighting, shadow queries and one local diffuse bounce. Both effects run on the rasterized world before DLSS and the HUD. A wall behind the camera can block a ray or contribute its colour. The visible surface receiving that light still comes from the current depth buffer.

## Geometry

The Win64 bridge reads the active level when its level token changes. It opens `../Maps/<package>.ut2` relative to the game's `System` directory and builds a static triangle list in Unreal units.

The driver maps regular package files read-only for the duration of the import. Windows can load just the pages containing the requested geometry, properties and texture mips. Each reader releases its view when it goes out of scope, including on parse errors. If mapping is unavailable, the reader uses the buffered file path. Both paths enforce the same package size and object bounds.

- `LevelBsp.inl` follows the level's serialized model reference and traverses the BSP, including hidden rooms. It skips invisible polygons, sky backdrops, portal masks and degenerate triangles.
- `LevelMeshes.inl` reads placed static meshes from the map and `../StaticMeshes/*.usx`. It applies each actor's transform, pivot and scale. Stored instance lighting tints the material colour when available.
- The importer skips masked decorative sections when the actor disables both shadow casting and world geometry. For shadow-casting foliage it samples UV0 in an authored alpha mip of at most 32 × 32 texels. It subdivides large masked triangles at most twice and merges fully covered children. The silhouette is approximate and stays fixed when wind animates the material. The live pass excludes transparent two-sided cutouts from the solid triangle list.
- `LevelTerrain.inl` reads the saved terrain grid, active dimensions, visibility bits, diagonal choices and vertex lighting. Holes stay open.
- `Backend.cpp` collects eligible opaque draws each frame, including moving models. It omits offscreen render targets, the HUD and decals. A separate capture pass collects player poses and effects on any map with active reflections. An object absent from the static package data can affect rays only while its geometry is submitted.

For hits outside the view, the shader interpolates vertex colours and texture coordinates. BSP, mesh sections and terrain can use small diffuse mips from the original packages. Where the texture budget runs out or a material cannot be sampled directly, the importer uses an estimated material colour, a saved `MipZero` colour or a neutral fallback. Animation is averaged outside the view. For a visible hit whose projected position agrees with scene depth, the shader can use the rasterized colour and its baked lighting.

## GPU path and limits

`query.inl` uploads 16-byte vertices containing float XYZ and packed RGBA8. One top-level acceleration structure (TLAS) references separate bottom-level acceleration structures (BLAS) for the imported level, repeated draws, changing draws and optional translucent effects.

The bridge tracks consecutive appearances of each cached batch, including separate counts for repeated submissions of the same geometry. Each batch has a unique generation for its expanded world geometry and material coordinates. Every twelve frames the bridge promotes batches with at least eight consecutive appearances to the resident BLAS. Until then, they render through the moving BLAS. Both use the same live intersection mask and share one packed UV stream that is refreshed when the skin atlas grows.

Resident opaque batches retain their physical slots when camera movement changes draw order. A generation stamp confirms each occurrence once per frame. Missing or changed batches leave the list immediately. The bridge compacts the remaining ranges together with their UVs. Raster and translucent draw order stays intact.

The raster path keeps terrain visibility in a separate 16-bit index buffer. On a cached vertex grid, identical index lists reuse a validated range. A camera move can replace this range independently of the vertex data. Both streams are checked against the current vertex count. Terrain without a complete ray mesh keeps its ordinary geometry path.

The level BLAS lasts until the map geometry changes. Up to 32,768 effect triangles use a separate mask that excludes them from solid intersections, shadows, AO and diffuse lighting. The renderer clears the corresponding geometry when the last moving object or effect disappears and skips subsequent empty builds. The TLAS is reused while all referenced structures are unchanged.

`query.inl` derives a ray basis from clip X, Y and W in double precision. The fragment shader uses interpolated clip W. The compute shader reconstructs each receiver from the eye, the jitter-corrected ray and reciprocal depth. It estimates the world distance covered by two depth steps, adjusts the ray origin by up to 36 Unreal units and rejects hits within the receiver's depth uncertainty. Contact shading and diffuse bounce fade independently as their radii shrink from eight to two resolvable samples. Direct shadow rays retain their full range at distance.

With RTGI, direct lighting covers the base terrain, blended weight layers and supported upward-facing pavement transitions. Terrain grass and the two-sided Arborea fern decorations receive light with an upward normal at each visible fragment. The ferns use the same bitmap for diffuse colour and opacity. Their fallback raises the darkest terrain tints while preserving the original distance fade. The bridge recognizes Paydor's constant-colour shadow atlases so their baked darkening can be omitted during real-time lighting.

On CTF-Magma, several point lights sit directly against the metal cups of torches. The importer pairs each stock volcanic flame sprite (`SC_Flame1_T` or `SC_Flame2_T`) with its nearest steady point light within 32 Unreal units. For these lights the shadow ray ends up to 32 units short of the source and occlusion increases smoothly over the next 32 units. This keeps the fixture from casting a sharp band across a bridge. Objects inside that small region can also lose some or all of their shadow from that light. The standalone BSP test checks the pairing when given `CTF-Magma.ut2`.

The same soft endpoint applies to steady lights inside or just below a swinging `LampHead` in CTF-Lostfaith. The loader matches the mesh and pivot against nearby lights. Objects outside the small housing region still block the light. The importer reads both maps without writing to their packages.

`rays.comp` distributes 64 cosine-weighted directions per 8 × 8 block. Each block keeps its own fixed offset. With DLSS and motion storage the shader interleaves 16 phases for 1,024 directions across the block. Each receiver still uses one direction per frame. A workgroup traces one row of 256 receivers with a 24-pixel border on each end. The wider group shares the same rays across four sections of 64 pixels. The second pass resolves eight columns of 32 receivers. The separable filters use smoothly tapered weights over 49 × 49 samples for diffuse light and 15 × 15 for contact shading. Both reject incompatible normals and depth discontinuities. Predicting inverse depth along each receiver plane lets the filter span rows at grazing angles. Occlusion falls off over 72 Unreal units. Indirect lighting samples up to 360 units.

The second pass projects the current world position into the previous view, including its subpixel jitter. Four history samples are weighted by depth and normal agreement. Rapid light or occlusion changes reduce history weight. A running average caps the effective sample count at 32. Camera cuts, scene changes and gaps between lighting passes reset it. The intermediate image and two alternating history layers use 48 bytes per render pixel in total. Only indirect diffuse light and contact occlusion are accumulated. Textures, specular reflections and HUD pixels stay outside this filter.

`probe.exe Strip` checks angular uniformity at a thin red emitter, row-to-row variation on a sloped floor, local noise relative to 80 neighbours and changes between two quarter-pixel camera offsets. It also measures 8 × 8 field means across 32 Halton projection offsets and checks an exact reset after a camera cut. The [Vulkan Lab test](../Native/Menu/README.md#lichtrauschen-in-dm-vulkanlab) compares stationary and moving DLSS captures against matching controls with ray tracing disabled.

The map supplies the location, colour, radius and cone of each supported steady light. This includes `LE_StaticSpot`, `Gameplay.Spotlight` and `LE_NonIncidence`. Cone attenuation is evaluated before ranking. Per-draw light values for a visible mesh cannot override a steady source at the same position. Special-lit sources remain local to the original UE2 draw. The importer skips deleted actors, including a redundant cave floor in CTF-Lostfaith. Translucent mesh sections and masked live grilles are excluded from solid shadow geometry.

`probe.exe Distance` checks directional shadows, spotlight orientation, per-mesh light isolation and the last lamp in lists of 1, 331 and 2,048 static sources with up to 64 additional runtime sources. It also checks occlusion, intensity and removal of the warm weapon spiral, electrical arcs and Bio-Rifle tank light. The gold spill now contributes 15% of its original intensity. Particle colour and count stay unchanged.

With reflections enabled, the bridge matches horizontal `FluidSurfaceInfo` actors by material and position. The Lostfaith river also has a dedicated procedural mesh. The ray pass uses the animated surface normal and blends the reflection over the submerged scene. Clear pools reflect 26% head-on, increasing at grazing angles. River and murky materials start at 7%. A missed ray contributes a quarter of the usual reflection. The Lostfaith caustics projector fades out at the waterline. Unknown materials and the profile with reflections disabled keep the original blend. See the [isolated water and shadow route](../Native/Menu/README.md#wasser-und-schatten).

The renderer uses early depth tests for opaque draws where the shader cannot discard fragments. With RTGI and a valid light list, lit opaque receivers and supported terrain replace the original diffuse lighting in the world fragment shader. Each fragment considers the strongest directional source separately and traces visibility toward up to three local lights, selected by estimated RGB contribution using three axis masks. Each axis covers 320 bins of 128 Unreal units centred on the camera. The two edge bins include all points and sources beyond the grid. The shader intersects X, Y and Z masks before fetching individual lights. Directional sources cover all bins and cylindrical sources cover every height. The runner-up cutoff softens changes between overlapping lights. An ambient term supplies a minimum level of illumination. Original lighting can still contribute through off-camera colours, unlit and translucent materials, the sky and unsupported draws. This is a hybrid renderer. The diffuse and shadow queries treat triangles as opaque, so cutouts and transparent materials can give inaccurate results. Bright emissive materials receive less occlusion. Animated texture detail alone has no geometry to occlude.

The static budget is 2 million triangles. Live draws can contribute up to 700,000 more. Missing packages, unsupported exports and budget limits can leave gaps. If the level cannot be read, eligible submitted geometry can still supply the ray scene. Hardware support requires Vulkan 1.3, buffer device addresses, acceleration structures, deferred host operations and ray queries. Unsupported hardware uses screen-space lighting.

## Reflections

The bridge checks all translated world material stages for cubemaps. The fragment shader replaces the environment lookup with a world-space reflection and retains the diffuse bitmap and supported masks. Some emissive effects also use the average cubemap colour as a tint. This applies across maps, including the stock metal at Station 06. Complex combiners can use an approximate blend. Baked reflections inside a flat bitmap and cubemap slots missing from the translated material cannot be identified this way.

### DM-VulkanLab

The driver recognizes both DM-VulkanLab and the earlier DM-HammLab by the opaque BSP face with the material `HammLabMaterials.RayMirror`. The driver also recognizes the pool surface and the inner faces of both glass walls in this station. Their normals, planes and bounds come from the BSP nodes. The pool uses a rippled normal and angle-dependent reflectance. The side panels blend the ray hit with their original material. On hardware with Vulkan ray queries, **Settings → Vulkan → Ray-traced reflections** starts enabled and works independently of the two lighting options. Disabling it restores the original materials and stops reflection queries and geometry collection for mirrors. Light-only submissions remain active.

The compute shader intersects the eye ray with the panel, checks raster depth for occlusion and reflects the ray about the panel normal. Separate instance masks allow a closer live object to obscure the static hall and favour the textured BSP on coincident hits. The shared shader traces up to **Reflection bounces** specular segments, from 1 to 4 with a default of 2. At each hit it checks finite reflective panels and live glossy triangles. Paths stop on diffuse geometry or low remaining energy. Reflected light uses a dark fallback where geometry is missing.

The shader interpolates BSP texture coordinates at the hit and samples the original lab tiles. Unlit strips and the test chart retain their own colours. Lit surfaces use an ambient term and shadow rays toward up to three nearby lights selected by estimated contribution. The strongest sun has its own visibility test.

The menu's `MirrorPoses` interaction asks UE2 for all client-side player bodies, third-person weapons, ragdolls, projectiles and world-space emitters, including those outside the camera view. The bridge collects their animated vertices without rasterizing them or creating a second camera. Water, mirrors, the golden Super Shield and reflective weapons share this geometry. The driver skips hidden actors, owner-only overlays and actors in the sky zone. It accepts up to 32,768 effect triangles per frame. Effects beyond this budget or absent on the client can be missing.

Vehicles, mounted weapons and attached mesh actors enter the same reflection scene through `VULKANMENU VEHICLES`. This includes off-screen Onslaught vehicles. The bridge checks posed triangles against world draws for matching positions, UVs and skins. Idle, unoccupied vehicles can reuse a parked pose through `VULKANMENU PARK`. The interaction checks the actor, driver, health, transform, appearance and motion every frame and periodically resamples bones. A cached vehicle is included only when requested again in the current frame.

Static pickup bases are enumerated once per level. Runtime pickups, dropped items and props are checked every frame. Each visible mesh has its own slot so an empty base stays in the mirror. The menu batches up to twelve slot and yaw pairs per command. The driver rotates rigid geometry around the actor origin and asks for fresh meshes on cache misses. Device resets, changed transforms other than yaw, skin replacements and different actors invalidate reuse. Animated models and cache overflows use the live draw path.

The level reader loads the standard WeaponLocker housing from NewWeaponStatic.usx, including the class scale and pivot. This avoids a crash in UE2's batched mesh draw on AS-BP2-Thrust. Statically lit movers with dynamic lighting disabled submit their current position and orientation separately. Their meshes, scale and textures come from the level. The eight single-particle weapon slots in a stock LockerWeapon emitter share a pose while their models, placement, active state and sizes remain unchanged. Continuous spin and unsupported layouts use live draws. The separate locker effects still animate every frame.

The level importer adds warm, downward RTGI spots to weapon stations and lockers. Their cool outer ring shares the same shadow ray in the main view and at reflected hits. The light stays at the station during respawn.

The shader interpolates skin UVs and vertex lighting. The level and ordinary live textures each have a budget of 4,194,304 RGBA texels. The bridge progressively reduces the maximum size for new ordinary skins from 256 to 16 texels per side as the pool fills. New textures extend the device atlas with a partial upload. When a live skin does not fit, the bridge retains a diffuse colour sampled from its smallest available mip. Level loading resolves imported textures across packages, including paletted bitmaps. Rough metal uses the material's specular mask and ends secondary paths at a diffuse hit.

The menu identifies each pawn's current skin paths between `VULKANMENU PLAYER` and `VULKANMENU ENDPLAYER`. The bridge matches the full material path and the active bitmap cache ID, then reads the largest available source mip up to 512 × 512 for that revision. This also covers a texture already precached at a lower resolution. Attached weapons keep the ordinary budget. The driver appends player tiles without moving previous texels, up to 4,194,304 extra texels within the 128 MiB material buffer limit. Two full tiles are reserved for the local player. Unavailable source data or a full budget falls back to the ordinary skin.

The driver supports 16 panel rectangles and up to 2,048 static lights plus 64 runtime lights. A 32 × 18 grid restricts primary mirror tests to panels whose projected bounds touch each tile. A panel straddling the eye gets a conservative full-screen mask. Secondary reflections can still hit panels outside the camera view.

Light masks grow with the number of sources. Steady `LE_Cylinder` lights are imported with the level. Their radial and height falloffs are evaluated separately. For instance, all three cylinders in DM-DE-Ironic stay available when UE2 stops submitting the lit objects as the camera moves.

With RTGI, recognized wood, tile and metal bitmaps get distinct highlight widths and tints using each direct light's existing visibility test. Glazing retains its authored transparency with a subtle green edge at grazing angles. The optional volumetric pass projects up to 32 spotlights onto the grid. It integrates eight samples along the visible portion of a cone and tests visibility at their weighted centre. The two-ray per-pixel limit and this single visibility sample can simplify complex shadows in the beam.

Maps with one supported sky zone use a cubemap with 128 × 128 texels per face. Rays that miss solid geometry sample it by direction. The bridge compares the sky and world views to follow sky camera rotation, retaining the last known orientation between sky draws. Missing texels and unsupported skies retain the neutral fallback.

The sky has a fixed background and a separate set of moving meshes, including Paydor’s globe and star field. `MirrorPoses` reports their locations and rotations during the existing actor walk, even outside the camera view. The renderer requests poses at most every third frame and at most 20 times per second. A worker composites changed poses with the background using a depth buffer. The render thread keeps the previous cube until the new one is ready and uploads changed sky data independently of the level geometry. Profiling logs sampled `Sky update` hashes.

The dynamic layer accepts up to 128 objects and 262,144 vertices from the map. It uses the original mesh, scale, texture samples and sky camera origin. Animated shader layers, particles, camera translation and multiple sky zones can differ from the main view.

The curved `Dom-goose.Anim.screenAB1` displays in DM-Asbestos retain the animated image and fixed MonitorFade mask. With reflections enabled, the ray hit replaces the cubemap. Before masking, its weight rises from 64% head-on to 96% at grazing angles. The blue-white arc lights follow live `EpicParticles.Beams.HotBolt01aw` submissions. A visibility ray tests the path between the lit surface and the arc to prevent light leaking through a solid wall.

The pickup pass reserves seven projection slots for dynamic effects and held weapons. A Link Gun beam uses two slots for its endpoints and lights the full segment. The weapon's green light runs at half strength. The SuperKeg shell identifies the +100 pickup independently of the +25 core. Double Damage uses its violet inner material. These projections also work without hardware ray queries. Jump pads and the caged lamps on Grendelkeep contribute static light sources.

Golden `EpicParticles.Flares.HotSpot` sprites from `XEffects.Spiral` use a separate buffer for up to 64 groups of 15 point lights. The bridge splits longer draws and keeps off-screen groups for reflections. Each sprite contributes at its own position with its own fade. Screen tiles skip distant groups, and reflected surfaces use short visibility rays for diffuse light. The combined glow retains the 15% strength setting. Weapon metal also reflects each point as a narrow golden highlight. The renderer clips these highlights to the first solid hit along the existing reflection ray. A weapon seen in a mirror needs at most one extra visibility ray per hit for all its highlights.

The menu's `MirrorPoses` interaction sends current centres for available weapons, health, shields, Double Damage, adrenaline and Bio Rifle ammo via `VULKANMENU LIGHTS`. Four pickups share a command. The bridge combines actor and mesh submissions, rejects light volumes outside the view and assigns the rest to a 16 × 16 screen grid. If more than 128 volumes reach the view, the largest by apparent radius take priority. Hidden or collected pickups leave no cached light. Older menu packages can still send `VULKANMENU BIOPOS` for ground Bio Rifle ammo.

With reflections disabled, `VULKANMENU LIGHTFX` can request a light-only draw of a weapon spiral, electrical arc, flame jet, projectile or beam. These draws bypass the reflection geometry and the rasterizer. Links and lightning bolts can cross the image even when their origins are outside it. Pickups whose centres leave the frame continue to illuminate nearby depth receivers. Screen-space lighting cannot resolve occluders beyond the depth image.

The Bio Rifle's liquid emits green light during charging. Projectiles, splats and ammo have their own intensities. The Shield Gun uses its active field and attack effects as emitters. Neither weapon housing emits green light. The Lightning Gun lights the segment submitted with `XEffects.Skins.LightningBoltT` in blue-white. Both readouts stay backlit independently of the housing.

First-person weapons, pickups and third-person attachments use the same reflection factors before the local gloss mask. The Rocket Launcher, Lightning Gun and Shield Gun retain 0.25. The Bio Rifle, Flak Cannon, Grenade Launcher, Ion Painter, Target Painter, Link Gun and AVRiL now use 0.25. The Shock Rifle and Super Shock Rifle use 0.1675, the Minigun, Mine Layer and classic Sniper Rifle use 0.335, and the Redeemer uses 0.10. Other supported bodies retain 0.5.

On CTF-Paydor-Alpha-2 the recessed entrance beside the Minigun receives one retained door mesh and matching static ray triangles. This visual addition has no actor, collision or interaction in UE2. The original BSP still determines movement and projectile hits.

A reflection ray can composite up to six textured particle hits in front of the nearest solid hit. The first-person weapon overlay and effects only drawn in view space have no world position. In the main view, projectors and supported additive draws are composited after the reflection pass using the original depth test. This keeps impact decals attached to the physical panel. Decals on distant objects do not appear in the reflected scene.

For DLSS the driver projects the virtual hit into the current and previous views when the motion-vector attachment supports storage writes. At a first reflected hit on a matched opaque pose it also reconstructs the previous triangle point from barycentrics. The menu can append the pawn name to the skin list to separate similar players. Matching rejects ambiguous assignments, UV or vertex-count changes, large jumps and cuts. Unsupported poses, secondary bounces and transparent layers can still leave trails.

## Verification

Run the following from the project root in an x64 Visual Studio developer shell with the project's dependencies present.

```bat
call Packaging\native.cmd
cl /nologo /std:c++17 /EHsc /O2 /DNOMINMAX RayTracing\receivers_test.cpp /Fo:build\Native\receivers.obj /Fe:build\Native\receivers.exe
build\Native\receivers.exe
pushd build\Native
probe.exe World
probe.exe Distance
probe.exe Mirror
probe.exe Sky
popd
cl /nologo /std:c++20 /EHsc /O2 /DNOMINMAX Native\Bridge\StreamTests\bsp.cpp /Fo:build\Native\bsp.obj /Fe:build\Native\bsp.exe
build\Native\bsp.exe Benchmark\Map\DM-VulkanLab.ut2
```

The standalone CPU test uses the buffered reader by default. To exercise the driver's mapped path and compare every byte of the input maps with a buffered read, build the same test with the Win32 helper.

```bat
if not exist build\PackageTests mkdir build\PackageTests
cl /nologo /std:c++20 /EHsc /O2 /DNOMINMAX /DUTVK_MAP_PACKAGES Native\Bridge\StreamTests\bsp.cpp Native\Bridge\WinUtil.cpp user32.lib /Fo:build\PackageTests\ /Fe:build\PackageTests\mapped.exe
build\PackageTests\mapped.exe Benchmark\Map\DM-VulkanLab.ut2
```

`probe.exe Sky` checks a reflected pixel after a live cubemap update with unchanged level geometry, a camera rotation and a map change to a level without sky data.

`probe.exe Mirror` gives the rasterizer a blank panel and supplies a coloured chart and moving blocker exclusively through the ray scene. It checks full-image equality when a textured blocker becomes resident and when a moving blocker or particle disappears. The test also changes live UVs, grows the skin atlas and toggles reflection settings. A second panel reveals a hidden blue card only when two bounces are enabled. To check the actual map on an inactive desktop, run the following in PowerShell with UT2004 closed. Add `-WithDLSS` to test DLAA and `-MirrorLighting` to enable RTGI and RTAO.

```powershell
.\Native\Menu\test_menu.ps1 -GameRoot $GameRoot -MirrorDriver "$PWD\build\Native\VulkanDrv.dll"
```

The map test checks the reflected Link Gun projectile and beam, rocket marks, the reflection toggle, nested reflections, metal, the shield, the rotor and the player. It compares static portions of the Surface station with AO off and on. Rifle marks are logged separately for inspection.

The headless GPU probe holds colour and depth constant while changing geometry behind the camera. It checks colour transfer, occlusion, static revision changes, dynamic geometry and removal. The CPU test accepts additional `.ut2` paths and prints per-map BSP and terrain counts. It checks package bounds and triangle budgets without launching the game.

For CTF-Magma, pass the results directory of a `-Materials` run to `Native/Menu/check_shadows.ps1`. The script reads the saved 1920 × 1200 screenshots without starting UT2004. It checks lighting on both sides of the upper bridge banner and compares a distant mountain across two camera positions 12 Unreal units apart.

In a game log, look for `VulkanDrv: ray level` and the separate BSP, mesh and terrain counts. `VulkanBackend.log` records the level and live triangle counts when building the world BLAS.
