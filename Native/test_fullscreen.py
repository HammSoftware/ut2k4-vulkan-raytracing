# SPDX-License-Identifier: MPL-2.0
"""Build a standalone Win32 client-area test and run it only on an inactive desktop."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
native = Path(__file__).resolve().parent
sys.path.insert(0, str(native.parent / "Tools"))
import isolated


def build(work):
    vswhere = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio/Installer/vswhere.exe"
    vs = subprocess.check_output(
        [vswhere, "-latest", "-products", "*", "-requires",
         "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath", "-utf8"],
        creationflags=subprocess.CREATE_NO_WINDOW, encoding="utf-8").strip()
    if not vs:
        raise RuntimeError("Visual C++ x64 compiler required")
    version = (native.parent / "VERSION").read_text(encoding="utf-8-sig").strip()
    (work / "VulkanVersion.h").write_text(f'#define UTVK_VERSION_WIDE L"{version}"\n', encoding="ascii")
    (work / "compile.cmd").write_text(r"""@echo off
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cl.exe /nologo /EHsc /W4 /std:c++17 /O2 /MT /utf-8 /I. /Fe:Fullscreen.exe "%BRIDGE%\StreamTests\fullscreen.cpp" "%BRIDGE%\WinUtil.cpp" user32.lib
""", encoding="ascii")
    subprocess.run([os.environ["COMSPEC"], "/d", "/c", "compile.cmd"], cwd=work, check=True,
                   env=dict(os.environ, VSROOT=vs, BRIDGE=str(native / "Bridge")),
                   creationflags=subprocess.CREATE_NO_WINDOW)


def test(work, require_4k):
    log = work / "fullscreen.log"
    try:
        with isolated.verified_desktop(work) as (station, name, _):
            isolated.launch(station, name, [str(work / "Fullscreen.exe"), station, name], work, 15)
    finally:
        if log.exists():
            print(log.read_text(encoding="ascii"), end="")
    if require_4k and "3840x2160" not in log.read_text(encoding="ascii"):
        raise RuntimeError("No active 3840x2160 monitor. Display settings were not changed.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--require-4k", action="store_true", help="Require a 3840x2160 monitor")
    parser.add_argument("--preview", type=Path, help="Save the offscreen 1920x1080 splash BMP")
    opts = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="Vulkan-Fullscreen-") as directory:
        build(Path(directory))
        test(Path(directory), opts.require_4k)
        if opts.preview:
            shutil.copyfile(Path(directory) / "startup.bmp", opts.preview)
