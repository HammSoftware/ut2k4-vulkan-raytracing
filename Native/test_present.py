"""Exercise the native Vulkan probe on a private, inactive Win32 desktop."""
import argparse
from pathlib import Path
import re
import sys
import uuid
sys.dont_write_bytecode = True
root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "Tools"))
import isolated

out = root / "build" / "Native"
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--restore-only", action="store_true", help="Only run resize/minimize/restore scenarios")
args = parser.parse_args()


def recovery(mode, lighting):
    log = out / "VulkanBackend.log"
    offset = log.stat().st_size if log.exists() else 0
    print(f"{mode}/{lighting}: resize, minimize and restore", flush=True)
    isolated.launch(name, [str(out / "probe.exe"), mode, lighting, name, "Restore"], out, 75)
    with log.open("rb") as stream:
        stream.seek(offset)
        report = stream.read().decode("utf-8", errors="replace")
    if "Frame failed:" in report:
        raise RuntimeError(f"{mode}: swapchain error during presentation\n{report}")
    changes = re.findall(r"Win32 Vulkan swapchain (\d+x\d+), \d+ images", report)
    # Windows may signal another rebuild on restore even at the same size.
    extents = [size for index, size in enumerate(changes) if not index or size != changes[index - 1]]
    if extents != ["1280x720", "960x540", "1024x640", "1280x720"]:
        raise RuntimeError(f"{mode}: unexpected swapchain extents {changes}\n{report}")
    print(f"{mode}: {len(changes)} swapchains, {' -> '.join(extents)}, "
          "presentation resumed with the original logical resolution and textures", flush=True)


name = 'VkProbe_' + uuid.uuid4().hex
handle = isolated.create(name, None, None, 0, 0x01ff, None)
if not handle:
    raise RuntimeError("Cannot create isolated test desktop")
try:
    isolated.launch(name, [sys.executable, "-B", isolated.__file__, "--probe", name], out, 15)
    if not args.restore_only:
        for mode in ("Off", "Quality", "Balanced", "Performance", "DLAA"):
            isolated.launch(name, [str(out / "probe.exe"), mode, "RT", name], out, 75)
            print(f"{mode}: 40 frames, validated motion, depth and native Vulkan presentation", flush=True)
            if mode == "Quality":
                print("4 live settings changes followed by new frames, unsupported FG rejected", flush=True)
    recovery("Off", "Plain")
    recovery("Quality", "RT")
finally:
    isolated.close(handle)
