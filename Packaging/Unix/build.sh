#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
# Build the driver for the current host. Does not install into the game.
set -euo pipefail
cd "$(dirname "$0")/../.."
version=$(tr -d '\r\n' <VERSION)
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]
out=build/Unix
mkdir -p "$out"
if [[ ${UTVK_PRECOMPILED_SHADERS:-0} != 1 ]]; then
    glslang=${GLSLANG:-glslangValidator}
    "$glslang" -V --target-env vulkan1.2 --spirv-val --vn displaySPV -o build/display.h Native/display.comp
    "$glslang" -V -DSCRGB=1 --target-env vulkan1.2 --spirv-val --vn scRGBSPV -o build/scrgb.h Native/display.comp
    "$glslang" -V --target-env vulkan1.2 --spirv-val --vn raysSPV -o build/rays.h RayTracing/rays.comp
    "$glslang" -V -DMIRROR_MOTION=1 --target-env vulkan1.2 --spirv-val --vn raysMotionSPV -o build/raysMotion.h RayTracing/rays.comp
    "$glslang" -V --target-env vulkan1.2 --spirv-val --vn LightingSPV -o build/lighting.h Lighting/lighting.comp
    "$glslang" -V --target-env vulkan1.3 --spirv-val --vn worldVert -o build/worldvert.h Native/world.vert
    "$glslang" -V -DCOVER_INSTANCE=1 --target-env vulkan1.3 --spirv-val --vn worldCoverVert -o build/worldcoververt.h Native/world.vert
    "$glslang" -V --target-env vulkan1.3 --spirv-val --vn worldFrag -o build/worldfrag.h Native/world.frag
    "$glslang" -V -DRAY_SURFACE=1 --target-env vulkan1.3 --spirv-val --vn worldRayFrag -o build/worldray.h Native/world.frag
    "$glslang" -V -DRAY_SURFACE=1 -DEARLY_OPAQUE=1 --target-env vulkan1.3 --spirv-val --vn worldOpaqueFrag -o build/worldopaque.h Native/world.frag
fi
flags=(-std=c++20 -O2 -fPIC -pthread "-DUTVK_VERSION_WIDE=L\"$version\"" -Iexternal/Vulkan-Headers-vulkan-sdk-1.4.357.0/include)
cxx=${CXX:-c++}
case $(uname -s) in
  Linux)
    case $(uname -m) in
      aarch64|arm64) system_dir=SystemARM64 ;;
      x86_64) system_dir=System ;;
      *) echo "Linux requires a 64-bit ARM or x86 host." >&2; exit 2 ;;
    esac
    sys="${UT2004_ROOT:?Set UT2004_ROOT to the OldUnreal 3374 game folder}/$system_dir"
    sdl="$sys/libSDL3.so.0"
    engine=("$sys/Engine.so" "$sys/Core.so" "$sys/SDLDrv.so")
    # Pi OS can use a 16 KiB page kernel. Keep the module loadable there
    # and on other AArch64 kernels, regardless of the build host page size.
    so=(-shared -Wl,-z,defs,-z,relro,-z,now,-soname,VulkanDrv.so)
    if [[ $system_dir == SystemARM64 ]]; then
        so+=(-Wl,-z,max-page-size=65536)
    fi
    suffix=so
    libs=(-ldl '-Wl,-rpath,$ORIGIN')
    ;;
  Darwin)
    root="${UT2004_ROOT:?Set UT2004_ROOT to the OldUnreal 3374 UT2004.app path}/Contents"
    sys="$root/MacOS"
    sdl="$root/Frameworks/libSDL3.0.dylib"
    engine=("$sys/Engine.dylib" "$sys/Core.dylib" "$sys/SDLDrv.dylib")
    flags+=(-arch x86_64 -arch arm64 -mmacosx-version-min=12.0)
    so=(-dynamiclib -Wl,-install_name,@rpath/VulkanDrv.dylib)
    suffix=dylib
    libs=(-Wl,-rpath,@loader_path -Wl,-rpath,@loader_path/../Frameworks)
    ;;
  *) exit 2 ;;
esac
for lib in "$sdl" "${engine[@]}"; do test -f "$lib"; done
objects=()
for file in Native/Renderer.cpp Native/Bridge/Backend.cpp Native/Unix/BridgeMaterial.cpp Native/Unix/Bridge.cpp; do
    obj="$out/$(basename "$file" .cpp).o"
    echo "Compiling $file"
    "$cxx" "${flags[@]}" -c "$file" -o "$obj"
    objects+=("$obj")
done
"$cxx" "${flags[@]}" "${so[@]}" "${objects[@]}" "${engine[@]}" "$sdl" "${libs[@]}" -o "$out/VulkanDrv.$suffix"
"$cxx" "${flags[@]}" Native/Unix/Probe.cpp "$out/Renderer.o" "$sdl" "${libs[@]}" -o "$out/probe"
"$cxx" "${flags[@]}" Native/Unix/Load.cpp "${libs[@]}" -o "$out/load"
if [[ ${UTVK_TEST_D24S8:-0} == 1 && $suffix == so ]]; then
    # The extra probe exercises the Pi depth path without changing the shipped driver.
    "$cxx" "${flags[@]}" -DUTVK_PROBE_D24S8 Native/Unix/Probe.cpp Native/Renderer.cpp \
        "$sdl" "${libs[@]}" -o "$out/probe-d24"
fi
echo "Built $out/VulkanDrv.$suffix"
