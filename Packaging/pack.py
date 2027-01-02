# SPDX-License-Identifier: MPL-2.0
"""Assemble and verify the portable UT2004 Vulkan Win64 distribution."""
import argparse
import hashlib
from io import BytesIO
import json
from pathlib import Path
import re
import stat
import subprocess
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

ROOT = Path(__file__).resolve().parents[1]
FOLDER = 'Vulkan for UT2K4'
COMPANY = 'Hamm Software'
HOMEPAGE = 'https://www.hamm-software.com'


def release_version():
    """Keep tag, VERSION and the updater's numeric comparison in sync."""
    raw = (ROOT / 'VERSION').read_bytes().decode('utf-8-sig')
    if not re.fullmatch(r'(?:0|[1-9][0-9]{0,4})(?:\.(?:0|[1-9][0-9]{0,4})){2}(?:\r?\n)?', raw):
        raise ValueError('VERSION must contain exactly one x.y.z release number.')
    version = raw.rstrip('\r\n')
    if max(map(int, version.split('.'))) > 65534:
        raise ValueError('Each VERSION component must be at most 65534.')
    return version


VERSION = release_version()
ARCHIVE = f'Vulkan-for-UT2K4-v{VERSION}-Win64.zip'
# Keep this allowlist explicit. In particular, never recurse into game profiles,
# build trees, logs, screenshots or the installed UT2004 directory.
FILES = {
    'Vulkan for UT2K4.exe': 'Launcher/out/Vulkan for UT2K4.exe',
    'VERSION': 'VERSION',
    'LICENSE': 'LICENSE',
    'THIRD-PARTY-NOTICES.md': 'THIRD-PARTY-NOTICES.md',
    'README.md': 'README.md',
    'Driver/VulkanDrv.dll': 'build/Native/VulkanDrv.dll',
    'Driver/VulkanMenu.u': 'Native/Menu/System/VulkanMenu.u',
    'Scaling/amd_fidelityfx_vk.dll': 'external/FSR/PrebuiltSignedDLL/amd_fidelityfx_vk.dll',
    'Scaling/libxess.dll': 'external/XeSS/bin/libxess.dll',
    'Scaling/AMD-FSR-LICENSE.txt': 'external/FSR/LICENSE.txt',
    'Scaling/Intel-XeSS-LICENSE.txt': 'external/XeSS/LICENSE.txt',
    'Scaling/Intel-XeSS-Third-Party.txt': 'external/XeSS/third-party-programs.txt',
    'DLSS/nvngx_dlss.dll': 'external/DLSS/lib/Windows_x86_64/rel/nvngx_dlss.dll',
    'DLSS/nvngx_dlssg.dll': 'external/DLSS/lib/Windows_x86_64/rel/nvngx_dlssg.dll',
    'DLSS/LICENSE.txt': 'external/DLSS/LICENSE.txt',
    'Lab/DM-VulkanLab.ut2': 'Benchmark/Map/DM-VulkanLab.ut2',
    'Lab/DM-VulkanLab.ucl': 'Benchmark/Map/DM-VulkanLab.ucl',
    'Lab/HammLabMaterials.utx': 'Benchmark/Map/HammLabMaterials.utx',
    'Lab/HammRoute.u': 'Benchmark/Route/System/HammRoute.u',
}
MEMBERS = FILES.keys() | {'Driver/UrGLDrv-LICENSE.txt', 'Driver/NOTICE.txt', 'Driver/Bridge-source.zip'}
URGL_COMMIT = '6ac91d4715c2ff626f9e778af816163732edaef0'
# SHA-256 of the sorted path + NUL + LF-normalized contents + NUL for each
# selected Git blob. Covers unpacked, offline source trees without .git as well.
URGL_SHA256 = 'd4d86a742327b6b4ebe1f8a6f1de087efd54ddd2c82a0238803f6ee225d3abab'
URGL_FILES = """
LICENSE
include/ue2_abi_3374_win64.h
include/ue2_abi_3374_linux.h
src/abi/linux_3374/UrGLRenderDevice.cpp
src/abi/win64_3374/UrGLRenderDevice.cpp
src/abi/win32_3369/win32_platform.h
src/abi/linux_3374/material_translate.cpp
src/abi/linux_3374/material_translate.h
src/gl/gl_backend.h
src/gl/gl_loader.h
src/gl/gl_shaders.h
src/gl/gl_types.h
src/gl/sidecar_pbr.h
src/gl/sidecar_pbr.cpp
src/gl/urgl_config.h
""".split()
PROJECT_SOURCES = """
VERSION LICENSE THIRD-PARTY-NOTICES.md README.md DEVELOPMENT.md Build.ps1
.gitignore .gitattributes
Benchmark/Map/build.txt Benchmark/Map/DM-VulkanLab.t3d Benchmark/Map/generate.py Benchmark/Map/loadout.py Benchmark/Map/navigation.py
Benchmark/Map/preview.py Benchmark/Map/Preview.bmp
Benchmark/Map/hammtiles.py Benchmark/Map/materials.txt Benchmark/Map/README.md
Benchmark/Map/rebuild.py Benchmark/Map/verify.py Benchmark/Map/LabTiles.uc
Benchmark/Route/build.ps1 Benchmark/Route/compare.html Benchmark/Route/compare.py
Benchmark/Route/README.md Benchmark/Route/report.py Benchmark/Route/test_route.py
Benchmark/Route/HammRoute/Classes/Eye.uc Benchmark/Route/HammRoute/Classes/Run.uc
Benchmark/Route/HammRoute/Classes/Stills.uc
Launcher/build.ps1 Launcher/Controls.cs Launcher/Dialogs.cs Launcher/Activity.cs Launcher/ReadmeView.cs Launcher/Hamm.manifest
Launcher/Launcher.cs Launcher/Preview.cs Launcher/preview.ps1 Launcher/preview.py
Launcher/LocalInstall.cs Launcher/Lease.cs Launcher/InstallIni.cs Launcher/InstallAuth.cs Launcher/GameBuild.cs
Launcher/Settings.cs Launcher/test_startup.py Launcher/test_updates.ps1 Launcher/Updates.cs
Upscaling/providers.inl Packaging/providers.ps1
Core/effects.inl DLSS/extensions.inl DLSS/resolve.inl DLSS/generation.inl Lighting/lighting.comp Lighting/ammo.glsl Lighting/glow.glsl Lighting/fireflies.glsl
Lighting/finishes.inl Lighting/shafts.glsl
RayTracing/query.inl RayTracing/reflections.glsl RayTracing/rays.comp RayTracing/README.md
RayTracing/poses.inl RayTracing/receivers.inl RayTracing/receivers_test.cpp RayTracing/sky.inl RayTracing/moving_sky.inl
Native/Device.inl Native/Renderer.cpp Native/Renderer.h Native/Textures.inl
Native/Display.inl Native/display.comp Native/DisplayTest.cpp Native/FrameGraph.inl Native/FrameTimes.inl
Native/WorldPipeline.inl Native/PipelineWarmup.inl Native/world.frag Native/world.vert Native/probe.cpp Native/test_present.py
Native/Profile.h Native/Unix/Bridge.cpp Native/Unix/BridgeMaterial.cpp Native/Unix/Window.h Native/Unix/Probe.cpp Native/Unix/Load.cpp
Packaging/Unix/build.sh Packaging/Unix/pack.py Packaging/Unix/README.md
Packaging/Unix/Linux/START-HERE.txt Packaging/Unix/Linux/ANLEITUNG.txt
Packaging/Unix/Linux-ARM64/START-HERE.txt Packaging/Unix/Linux-ARM64/ANLEITUNG.txt
Packaging/Unix/macOS/START-HERE.txt Packaging/Unix/macOS/ANLEITUNG.txt
Native/Bridge/RenderInterface.inl Native/Bridge/Backend.cpp Native/Bridge/Decode.inl Native/Bridge/Geometry.inl Native/Bridge/Projector.inl Native/Bridge/FixtureLights.inl
Native/Bridge/LevelBsp.inl Native/Bridge/LevelMeshes.inl Native/Bridge/LevelTerrain.inl
Native/Bridge/StreamTests/bsp.cpp Native/Bridge/StreamTests/canvas.cpp
Native/Bridge/Batch.inl Native/Bridge/StreamTests/scene.cpp Native/Bridge/StreamTests/batch.cpp
Native/Bridge/Hud.inl Native/Bridge/PaydorDoor.inl Native/Bridge/StreamTests/hud.cpp
Native/Bridge/VertexHistory.inl Native/Bridge/StreamTests/motion.cpp
Native/Bridge/Surface.inl Native/Bridge/Terrain.inl Native/Bridge/ViewHistory.inl Native/Bridge/VulkanDrv.cpp Native/Bridge/WinUtil.cpp Native/Bridge/WinUtil.h
Native/Bridge/StreamTests/tests.cpp Native/Bridge/StreamTests/fullscreen.cpp Native/test_fullscreen.py
Native/Bridge/Startup.h Native/Bridge/StartupArtwork.inl Tools/StartupArtwork.cpp
Native/Menu/MenuProtocol.h Native/Menu/build.ps1 Native/Menu/test_protocol.cpp
Native/Menu/README.md Native/Menu/test_menu.ps1 Native/Menu/Smoke/Travel.uc Native/Menu/Smoke/Startup.uc
Native/ImpactTrace.inl Native/Menu/Smoke/Impacts.uc Native/Menu/check_impacts.py Native/Menu/Smoke/Materials.uc
Native/Menu/check_shadows.ps1 Native/Menu/check_materials.ps1 Native/Menu/Smoke/Performance.uc Native/Menu/check_benchmark.ps1
Native/Menu/check_contact.ps1 Native/Menu/check_pickups.ps1
Native/Menu/Smoke/Court.uc Native/Menu/Smoke/Skin.uc Native/Menu/Smoke/Optics.uc Native/Menu/Smoke/Combat.uc Native/Menu/Smoke/Ammo.uc Native/Menu/Smoke/Seams.uc Native/Menu/Smoke/Rates.uc Native/Menu/Smoke/Sight.uc Native/Menu/Smoke/Joinery.uc Native/Menu/Smoke/Edges.uc Native/Menu/Smoke/LabMatch.uc
Native/Menu/Smoke/ReleaseLab.uc Native/Menu/Smoke/ReleaseMenu.uc Native/Menu/Smoke/ReleaseMaps.uc
Native/Menu/Smoke/Wide.uc Native/Menu/check_wide.ps1 Native/Menu/Smoke/Glow.uc Native/Menu/Smoke/Lighting.uc
Native/Menu/Smoke/Noise.uc Native/Menu/check_noise.ps1 Native/Menu/Smoke/Preview.uc Native/Menu/Smoke/Fireflies.uc
Native/Menu/Smoke/Water.uc Native/Menu/Smoke/LabSign.uc Native/Menu/Smoke/Showcase.uc Native/Menu/Smoke/Foundry.uc
Native/Menu/Smoke/Sweep.uc Native/Menu/Smoke/Sparks.uc Native/Menu/Smoke/Basins.uc Native/Menu/Smoke/Detail.uc Native/Menu/Smoke/Pads.uc Native/Menu/Smoke/Room.uc Native/Menu/Smoke/Contact.uc Native/Menu/Smoke/Tour.uc Native/Menu/tour.py
Native/Menu/Smoke/Paydor.uc Native/Menu/Smoke/Weapons.uc Native/Menu/Smoke/Mirror.uc Native/Menu/Smoke/HammRoute/Classes/Stills.uc
Native/Menu/MenuTest/Classes/MenuCheckCommandlet.uc
Native/Menu/VulkanMenu/Classes/DisplayPanel.uc
Native/Menu/VulkanMenu/Classes/MenuController.uc
Native/Menu/VulkanMenu/Classes/MirrorPoses.uc
Native/Menu/VulkanMenu/Classes/OptionsPage.uc
Native/Menu/VulkanMenu/Classes/VulkanPanel.uc
Packaging/native.cmd Packaging/bridge.cmd Packaging/bridge-deps.ps1
Packaging/deps.ps1 Packaging/dlss-deps.ps1 Packaging/pack.py
Packaging/driver.rc Packaging/version.ps1 Packaging/README.md
Tools/isolated.py Tools/test_installer.ps1
""".split()
NOTICE = rf"""{FOLDER} v{VERSION} · VulkanDrv.VulkanRenderDevice · UT2004 3374 RC3
Developed by {COMPANY}
{HOMEPAGE}
https://github.com/HammSoftware/ut2k4-vulkan-raytracing

The UT2004 adapter uses parts of UrGLDrv v0.3.6 by the urPackage contributors.
https://github.com/urpackage-org/UrGLDrv/tree/{URGL_COMMIT}

The UrGLDrv files and the modified native render-device bridges are available
under the Mozilla Public License 2.0. See UrGLDrv-LICENSE.txt and the full
corresponding source in the adjacent Bridge-source.zip. The adapter registers
VulkanDrv, uses the game's Win32 or SDL3 viewport, handles VULKANMENU and presents
through the Vulkan backend. The upstream OpenGL renderer is not linked.

The source archive includes the native renderer, menu, installer, benchmark,
build scripts and tests. See LICENSE and THIRD-PARTY-NOTICES.md.
The Windows tools, Vulkan headers, shader compiler, GPU SDKs and game
are separate dependencies. See Packaging/Unix/README.md for macOS and Linux.

To rebuild from the extracted source directory with Windows PowerShell,
Python 3.9+, Visual Studio C++ x64 with C++20 and the Windows SDK, run

    .\Packaging\bridge-deps.ps1 -VerifyOnly
    .\Native\Menu\build.ps1 -GameRoot $GameRoot
    .\Benchmark\Route\build.ps1 -GameRoot $GameRoot
    python.exe -B Benchmark/Map/rebuild.py $GameRoot
    .\Build.ps1 -FetchDependencies -Compile

Set $GameRoot to a compatible UT2004 installation directory first. See
Benchmark/Map/README.md for the map compiler requirements. The build downloads
its external development dependencies separately.
""".encode('utf-8')


def source_file(name):
    source = ROOT / name
    for path in (source, *source.parents):
        if path == ROOT:
            break
        safe_target(path)
    data = source.read_bytes()
    if name == 'Benchmark/Map/Preview.bmp':
        # The map verifier checks pixel layout and compares every mip.
        # Never normalize CRLF sequences in binary texture data.
        if not data.startswith(b'BM'):
            raise ValueError('Missing Vulkan Lab preview bitmap')
        return data
    data = data.replace(b'\r\n', b'\n')
    if not data or b'\0' in data:
        raise ValueError(f'Empty or non-text source: {name}')
    data.decode('utf-8')
    if source.suffix == '.cmd':
        return data.replace(b'\n', b'\r\n')
    return data


def upstream():
    base = ROOT / 'external/UrGLDrv'
    if (base / '.git').exists():
        head = subprocess.check_output(['git', '-C', str(base), 'rev-parse', '--verify', 'HEAD'],
                                       text=True).strip()
        if head != URGL_COMMIT:
            raise ValueError(f'Expected UrGLDrv v0.3.6 ({URGL_COMMIT}), found {head}')
    files = {}
    digest = hashlib.sha256()
    for name in sorted(URGL_FILES):
        path = 'external/UrGLDrv/' + name
        files[path] = source_file(path)
        digest.update(name.encode() + b'\0' + files[path] + b'\0')
    if digest.hexdigest() != URGL_SHA256:
        raise ValueError('UrGLDrv source digest mismatch. Check the pinned v0.3.6 files.')
    return files


def write_zip(target, data, prefix=''):
    with ZipFile(target, 'w') as package:
        package.comment = f'{FOLDER} {VERSION} | {COMPANY} | {HOMEPAGE}'.encode('ascii')
        for name, payload in sorted(data.items()):
            item = ZipInfo(prefix + name, (2004, 3, 16, 0, 0, 0))
            item.create_system = 0
            item.external_attr = 0x20
            package.writestr(item, payload, compress_type=ZIP_DEFLATED, compresslevel=6)


def bridge_files():
    sources = upstream()
    sources.update({name: source_file(name) for name in PROJECT_SOURCES})
    for name in PROJECT_SOURCES:
        if Path(name).suffix not in ('.h', '.cpp', '.inl'):
            continue
        for local in re.findall(r'^\s*#include\s+"([^"]+)"', sources[name].decode(), re.M):
            include = (ROOT / name).parent / local
            relative = include.resolve().relative_to(ROOT).as_posix()
            if relative.startswith('build/') or local in ('gl_backend.h', 'VulkanVersion.h'):
                continue  # Generated shader/version headers or the stream test's include directory.
            if relative not in sources:
                raise ValueError(f'Missing local include in source archive: {relative}')
    license_text = sources['external/UrGLDrv/LICENSE']
    sources.update({'NOTICE.txt': NOTICE, 'UrGLDrv-LICENSE.txt': license_text})
    buffer = BytesIO()
    write_zip(buffer, sources)
    return {'Driver/Bridge-source.zip': buffer.getvalue(), 'Driver/NOTICE.txt': NOTICE,
            'Driver/UrGLDrv-LICENSE.txt': license_text}


def verify_metadata():
    """Read Windows version resources without loading the game or its DLL."""
    # A previous build of the same version still depended on a separate script.
    launcher = (ROOT / FILES[FOLDER + '.exe']).read_bytes()
    if b'LocalInstall\0' not in launcher or b'GameBuild\0' not in launcher or any(
            name.encode('utf-16le') in launcher.lower() for name in ('install.ps1', 'powershell.exe', 'pwsh.exe')):
        raise ValueError('Rebuild the installer with the built-in installation and game checks.')
    # AnyCPU applies only to the installer. The in-process renderer must match
    # the x64 game, including when Windows emulates it on an Arm64 machine.
    architectures = (b'<supportedArchitectures xmlns="http://schemas.microsoft.com/SMI/2024/WindowsSettings">'
                     b'amd64 arm64</supportedArchitectures>')
    if b'processorArchitecture="*"' not in launcher or architectures not in launcher:
        raise ValueError('The installer manifest must support native x64 and Arm64.')
    driver = (ROOT / FILES['Driver/VulkanDrv.dll']).read_bytes()
    pe = int.from_bytes(driver[60:64], 'little')
    if (driver[:2] != b'MZ' or pe < 64 or driver[pe:pe+6] != b'PE\0\0\x64\x86'
            or driver[pe+24:pe+26] != b'\x0b\x02' or not driver[pe+23] & 0x20):
        raise ValueError('VulkanDrv.dll must be an x64 Windows DLL.')
    script = r"""
$ErrorActionPreference = 'Stop'
$exe = (Resolve-Path -LiteralPath 'Launcher\out\Vulkan for UT2K4.exe').ProviderPath
$module = [Reflection.Assembly]::ReflectionOnlyLoad([IO.File]::ReadAllBytes($exe)).ManifestModule
$kind = [Reflection.PortableExecutableKinds]0
$machine = [Reflection.ImageFileMachine]::I386
$module.GetPEKind([ref]$kind, [ref]$machine)
# AnyCPU is PE32 with pure IL and neither 32BITREQUIRED nor 32BITPREFERRED.
if ($kind -ne [Reflection.PortableExecutableKinds]::ILOnly -or $machine -ne [Reflection.ImageFileMachine]::I386) {
    throw 'Build the installer as AnyCPU without Prefer 32-bit.'
}
[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
foreach ($file in 'Launcher\out\Vulkan for UT2K4.exe','build\Native\VulkanDrv.dll') {
    $info = [Diagnostics.FileVersionInfo]::GetVersionInfo((Resolve-Path -LiteralPath $file).ProviderPath)
    $info | Select-Object CompanyName,ProductName,Comments,OriginalFilename,ProductVersion,FileVersion |
        ConvertTo-Json -Compress
}
"""
    output = subprocess.check_output(
        ['powershell.exe', '-NoProfile', '-NonInteractive', '-Command', script],
        cwd=ROOT, encoding='utf-8-sig', creationflags=subprocess.CREATE_NO_WINDOW)
    entries = [json.loads(row) for row in output.splitlines() if row.strip()]
    binaries = [(FOLDER + '.exe', VERSION + '.0'), ('VulkanDrv.dll', VERSION)]
    if len(entries) != len(binaries):
        raise ValueError('Missing Win64 file metadata.')
    for (name, file_version), info in zip(binaries, entries):
        expected = dict(CompanyName=COMPANY, ProductName=FOLDER, Comments=HOMEPAGE,
                        OriginalFilename=name, ProductVersion=VERSION, FileVersion=file_version)
        for key, value in expected.items():
            if info.get(key) != value:
                raise ValueError(f'{name} has unexpected {key}. Expected {value!r}, found {info.get(key)!r}.')

    menu = (ROOT / FILES['Driver/VulkanMenu.u']).read_bytes()
    device = f'Vulkan {VERSION}'.encode('ascii')
    if any(field not in menu for field in (device + b'\0', b'VulkanDrv.VulkanRenderDevice\0',
                                           HOMEPAGE.encode('ascii'))) or b'@VERSION@' in menu:
        raise ValueError(f'Please rebuild VulkanMenu.u for {device.decode()}.')
    for member in ('Lab/DM-VulkanLab.ut2', 'Lab/HammRoute.u'):
        raw = (ROOT / FILES[member]).read_bytes()
        # LevelInfo.Author is just the studio name. The in-world sign
        # carries both URLs as pixels, checked by the map verifier.
        fields = (COMPANY,) if member.endswith('.ut2') else (COMPANY, HOMEPAGE)
        if any(value.encode('ascii') not in raw for value in fields):
            raise ValueError(f'Missing developer metadata in {member}.')


def inputs():
    verify_metadata()
    data = bridge_files()
    for dest, rel in FILES.items():
        src = ROOT / rel
        if not src.is_file() or src.stat().st_size == 0:
            raise ValueError(f'Missing or empty build input: {rel}')
        data[dest] = src.read_bytes()
    # The installer reads this guide offline. Leave the gallery on GitHub.
    data['README.md'] = re.sub(rb'(?s)<!-- showcase:start -->.*?<!-- showcase:end -->\r?\n', b'', data['README.md'])
    data['README.md'] = re.sub(rb'(?m)^!\[.*?\]\(docs/screenshots/[^)]+\)\r?\n', b'', data['README.md'])
    providers = {
        'amd_fidelityfx_vk.dll': 'a1624cc4238fef046f30c4d80ce3f47be63fc5f5373f49e3ee9edb9960f54c78',
        'libxess.dll': '251659dd84a3e84de67c886a4186e01f3eca49b00641906fe38bb6b807e5d5b7',
        'AMD-FSR-LICENSE.txt': '82cf74fc23885107c7f69249ac3f1dac55898ff68320eb2c753984cae6b2d78a',
        'Intel-XeSS-LICENSE.txt': '784be42c39a4a4d03cf85d88e15e59d75828fca773ce45b8dbfffbd7eaf208df',
        'Intel-XeSS-Third-Party.txt': 'e8d8899dbfc4de0e8ca25560be9358e03c1405d7c956d20a1838c3c709b9b51c',
    }
    for name, digest in providers.items():
        if hashlib.sha256(data["Scaling/" + name]).hexdigest() != digest:
            raise ValueError(f'Unexpected runtime file {name}')
    if hashlib.sha256(data["DLSS/nvngx_dlss.dll"]).hexdigest() != 'd00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e':
        raise ValueError('DLSS runtime checksum mismatch')
    if hashlib.sha256(data["DLSS/nvngx_dlssg.dll"]).hexdigest() != '8d59d49b36410dd6b62fef2503a5871d347415bd85d943fa0848563a95dd50c7':
        raise ValueError('DLSS Frame Generation runtime checksum mismatch')
    if hashlib.sha256(data["DLSS/LICENSE.txt"]).hexdigest() != 'd4216e39ebef5f9b50a6712ebb37beeb5379862a67733a9999c651f21592aaf0':
        raise ValueError('DLSS license checksum mismatch')
    if len(data) > 128 or any(len(data[key]) > 32*1024*1024 for key in ('Driver/VulkanDrv.dll', 'Driver/VulkanMenu.u')):
        raise ValueError('Package exceeds the driver updater limits.')
    return data


def safe_target(path):
    if path.is_symlink():
        raise ValueError(f'Linked output refused: {path}')
    if path.exists():
        info = path.lstat()
        if getattr(info, 'st_file_attributes', 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
            raise ValueError(f'Reparse point refused: {path}')
        if path.is_file() and info.st_nlink > 1:
            raise ValueError(f'Hard-linked output refused: {path}')


def check_folder(folder, complete):
    safe_target(folder)
    dirs = {str(Path(name).parent) for name in MEMBERS} - {'.'}
    found = set()
    if folder.exists():
        if not folder.is_dir():
            raise ValueError(f'Expected a directory: {folder}')
        for file in folder.rglob('*'):
            safe_target(file)
            rel = file.relative_to(folder).as_posix()
            if file.is_dir() and rel in dirs:
                continue
            if not file.is_file() or rel not in MEMBERS:
                raise ValueError(f'Unmanaged output: {rel}. Choose a clean --out folder.')
            found.add(rel)
    if complete and found != MEMBERS:
        raise ValueError(f'Incomplete distribution: {sorted(MEMBERS-found)}')


def build(out):
    data = inputs()
    folder = out / FOLDER
    archive = out / ARCHIVE
    check_folder(folder, False)
    safe_target(archive)
    if archive.is_dir():
        raise ValueError(f'Expected a ZIP file: {archive}')
    for name, payload in data.items():
        target = folder / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(payload)
    # Deterministic entry order and metadata, independent of user and machine.
    write_zip(archive, data, FOLDER + '/')


def verify(out):
    original = inputs()
    folder = out / FOLDER
    archive = out / ARCHIVE
    check_folder(folder, True)
    safe_target(archive)
    if archive.stat().st_size > 128 * 1024 * 1024:
        raise ValueError('Package exceeds the 128 MiB download limit.')
    with ZipFile(archive, 'r') as package:
        if sorted(package.namelist()) != sorted(f'{FOLDER}/{name}' for name in MEMBERS):
            raise ValueError('Unexpected, duplicate or missing ZIP member')
        for name, payload in original.items():
            if (folder / name).read_bytes() != payload:
                raise ValueError(f'Folder mismatch: {name}')
            # ZipFile.read also verifies the CRC for each complete member.
            if package.read(f'{FOLDER}/{name}') != payload:
                raise ValueError(f'ZIP mismatch: {name}')
    print(f'Verified {len(original)} files in folder and ZIP against original inputs.')
    print(f'{archive.name}: {archive.stat().st_size:,} bytes')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, default=ROOT / 'Dist',
                        help='Parent folder for the directory and ZIP (default: project Dist)')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--verify-only', action='store_true',
                      help='Verify both existing outputs without writing')
    mode.add_argument('--check-bridge', action='store_true',
                      help='Check pinned UrGLDrv source files only, including unpacked trees')
    mode.add_argument('--check-metadata', action='store_true',
                      help='Check the launcher, driver and in-game menu against VERSION')
    mode.add_argument('--archive-name', action='store_true', help='Print the release ZIP filename')
    args = parser.parse_args()
    if args.archive_name:
        print(ARCHIVE)
        return
    if args.check_metadata:
        verify_metadata()
        print(f'Verified {FOLDER} v{VERSION} by {COMPANY} ({HOMEPAGE}).')
        return
    if args.check_bridge:
        upstream()
        print(f'Verified UrGLDrv v0.3.6 ({URGL_COMMIT}), {len(URGL_FILES)} source files.')
        return
    out = args.out.resolve()
    if (out / FOLDER).resolve() == ROOT:
        parser.error('Output cannot be the source directory')
    if not args.verify_only:
        build(out)
    verify(out)


if __name__ == '__main__':
    main()
