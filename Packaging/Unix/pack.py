# SPDX-License-Identifier: MPL-2.0
"""Package already compiled, tested native drivers. This tool never installs."""
import argparse
import hashlib
import importlib.util
import struct
from pathlib import Path
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

here = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('release', here.parent / 'pack.py')
release = importlib.util.module_from_spec(spec)
spec.loader.exec_module(release)
version = release.VERSION
root = release.ROOT
mvk_hash = 'aef00b13bcc808adf15b85bef9ae67393d92be7ed5dfe41cad16fa809e4a4c5f'


targets = ('Linux-x86_64', 'Linux-ARM64', 'macOS-Universal')


def verify_elf(plugin, arm):
    # ELF64 little-endian ET_DYN. Keep the two Linux plugins out of each
    # other's packages, even if the input folders were accidentally swapped.
    machine = 183 if arm else 62
    if (len(plugin) < 64 or plugin[:7] != bytes.fromhex('7f454c46020101') or
            struct.unpack_from('<HH', plugin, 16) != (3, machine)):
        raise ValueError('Expected a shared Linux binary for ' + ('AArch64' if arm else 'x86_64'))
    offset, = struct.unpack_from('<Q', plugin, 32)
    size, count = struct.unpack_from('<HH', plugin, 54)
    if size != 56 or not count or offset + size * count > len(plugin):
        raise ValueError('Invalid ELF program headers')
    loads = 0
    for pos in range(offset, offset + size * count, size):
        kind, _, filepos, vaddr, _, filesz, memsz, align = struct.unpack_from('<II6Q', plugin, pos)
        if kind != 1:  # PT_LOAD
            continue
        loads += 1
        if filepos + filesz > len(plugin) or memsz < filesz:
            raise ValueError('Invalid ELF load segment')
        if arm and (align < 65536 or (vaddr - filepos) % 65536):
            raise ValueError('Rebuild for ARM64 with -Wl,-z,max-page-size=65536')
    if not loads:
        raise ValueError('No loadable ELF segments')


def build(platform, binaries, out, sources):
    mac = platform == 'macOS-Universal'
    arm = platform == 'Linux-ARM64'
    os_name = 'macOS' if mac else 'Linux-ARM64' if arm else 'Linux'
    prefix = f'UT2K4-Vulkan-{os_name}-{version}/'
    name = f'Vulkan-for-UT2K4-v{version}-{platform}.zip'
    entries = {
        'VERSION': (root/'VERSION').read_bytes(),
        'LICENSE': (root/'LICENSE').read_bytes(),
        'THIRD-PARTY-NOTICES.md': release.source_file('THIRD-PARTY-NOTICES.md'),
        'START-HERE.txt': (here/os_name/'START-HERE.txt').read_bytes(),
        'ANLEITUNG.txt': (here/os_name/'ANLEITUNG.txt').read_bytes(),
        'Driver/VulkanMenu.u': (root/release.FILES['Driver/VulkanMenu.u']).read_bytes(),
        **sources,
    }
    if mac:
        plugin = (binaries/'VulkanDrv.dylib').read_bytes()
        if plugin[:8] != bytes.fromhex('cafebabe00000002'):
            raise ValueError('Expected a universal Mach-O')
        if {int.from_bytes(plugin[i:i+4], 'big') for i in [8, 28]} != {0x01000007, 0x0100000c}:
            raise ValueError('Need x86_64 and arm64')
        entries['Driver/VulkanDrv.dylib'] = plugin
        mvk = (binaries/'libMoltenVK.dylib').read_bytes()
        if hashlib.sha256(mvk).hexdigest() != mvk_hash:
            raise ValueError('Use MoltenVK 1.4.2 macOS public API build')
        entries['Driver/libMoltenVK.dylib'] = mvk
        entries['MoltenVK-LICENSE.txt'] = (binaries/'LICENSE').read_bytes()
        if hashlib.sha256(entries['MoltenVK-LICENSE.txt']).hexdigest() != 'cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30':
            raise ValueError('Expected MoltenVK LICENSE')
    else:
        plugin = (binaries/'VulkanDrv.so').read_bytes()
        verify_elf(plugin, arm)
        entries['Driver/VulkanDrv.so'] = plugin
    if b'autoclassUVulkanRenderDevice' not in plugin or version.encode('utf-32le') not in plugin:
        raise ValueError('Missing render device export or version')
    if ('Vulkan ' + version).encode() not in entries['Driver/VulkanMenu.u']:
        raise ValueError('Rebuild the menu for the current version')
    path = out/name
    with ZipFile(path, 'w') as archive:
        for relative, data in sorted(entries.items()):
            item = ZipInfo(prefix + relative, (2004, 3, 16, 0, 0, 0))
            item.create_system = 3
            item.external_attr = (0o100755 if relative.endswith(('.so','.dylib')) else 0o100644) << 16
            archive.writestr(item, data, compress_type=ZIP_DEFLATED, compresslevel=6)
    with ZipFile(path) as archive:
        if sorted(archive.namelist()) != sorted(prefix+k for k in entries):
            raise ValueError('Unexpected archive members')
        for k, data in entries.items():
            if archive.read(prefix+k) != data:
                raise ValueError(k)
    print(hashlib.sha256(path.read_bytes()).hexdigest(), name)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binaries', type=Path)
    parser.add_argument('--out', type=Path, default=root/'Dist')
    parser.add_argument('--target', choices=targets,
                        help='Package one native build from the given directory.')
    args = parser.parse_args()
    args.out.mkdir(exist_ok=True, parents=True)
    sources = release.bridge_files()
    for target in ([args.target] if args.target else targets):
        path = args.binaries
        if not args.target and target == 'Linux-ARM64':
            path = path / target
        build(target, path, args.out, sources)
