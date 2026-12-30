# SPDX-License-Identifier: MPL-2.0
"""Batch the local UT2004 map tour. Only ut-isolated.py may launch the game."""
import argparse
import csv
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from datetime import datetime
from pathlib import Path

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[1]
ISOLATOR = PROJECT.parent / "CTF-Paydor/Source/Alpha-2/Build/ut-isolated.py"
BOOT = "CTF-Paydor-Alpha-2"
URL = BOOT + "?Game=XGame.xCTFGame?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False"
PROFILE = "VULKANMENU APPLY 3 1 0 1 1 1 4"
NORMAL = re.compile(r"^(DM|ONS|CTF|BR|DOM|AS|TUT)-", re.I)
LOGS = ("Start.log", "VKDriver.log", "VulkanBackend.log")
COLUMNS = "Map Status SameAs Frames Milliseconds FPS DropDetail Image1 Image2 Warnings Batch".split()


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def inventory(game, requested):
    files = {f.stem.casefold(): f for f in (game / "Maps").glob("*.ut2") if f.is_file()}
    if requested:
        selected = {s.strip().casefold() for s in requested.split(",")}
        unknown = selected - files.keys()
        if unknown:
            raise ValueError(f"Unknown map(s): {sorted(unknown)}")
        files = {k: files[k] for k in selected}
    if not files:
        raise ValueError("No map packages found")
    # Prefer the named, playable map over an identical autosave or editor copy.
    order = sorted(files.values(), key=lambda p: (p.stem != BOOT, not NORMAL.match(p.stem), p.name.casefold()))
    table, hashes = {}, {}
    for path in order:
        if not re.fullmatch(r"[a-zA-Z0-9_-]+", path.stem) or path.resolve().parent != game / "Maps":
            raise ValueError(f"Unsupported map path: {path}")
        key = digest(path)
        source = hashes.setdefault(key, path.stem)
        table[path.stem] = {"sha256": key, "SameAs": source if source != path.stem else ""}
    return table


def batches(names, size):
    group = []
    for name in names:
        # Cinematics, the menu/entry levels and editor copies can change
        # game modes themselves. Isolate these from ordinary map travel.
        if not NORMAL.match(name):
            if group:
                yield group
                group = []
            yield [name]
        else:
            group.append(name)
            if len(group) == size:
                yield group
                group = []
    if group:
        yield group


def image_ok(path):
    if not path.is_file() or path.stat().st_size < 45:
        return False
    with path.open("rb") as f:
        start = f.read(24)
        f.seek(-12, 2)
        return (start.startswith(b"\x89PNG\r\n\x1a\n") and start[12:16] == b"IHDR" and
                struct.unpack(">II", start[16:24]) == (1920, 1200) and
                f.read() == b"\0\0\0\0IEND\xaeB\x60\x82")


def save(run, records):
    # Publish complete snapshots after each batch, including aliases. The
    # CSV can be viewed while the next process uses the private test copy.
    path = run / "Tour.csv"
    with path.with_suffix(".tmp").open("w", encoding="utf-8-sig", newline="") as stream:
        writer = csv.DictWriter(stream, COLUMNS, extrasaction="ignore")
        writer.writeheader()
        for name, row in records.items():
            src = records[row["SameAs"]] if row["SameAs"] else row
            status = "Duplicate" if row["SameAs"] and src["Status"] == "OK" else src["Status"]
            writer.writerow(dict(src, Map=name, Status=status, SameAs=row["SameAs"]))
    path.with_suffix(".tmp").replace(path)


def read(path):
    return path.read_text(encoding="cp1252", errors="replace") if path.is_file() else ""


def assess(batch, names, records):
    logs = [read(batch / log) for log in LOGS]
    events, driver, backend = logs
    issues = {}
    shots = []
    turns = {}
    completed = set()
    attempted = set()
    canonical = {name.casefold(): name for name in names}
    current = names[0]
    for line in events.splitlines():
        if "TOUR_TEST " in line:
            args = line.split("TOUR_TEST ", 1)[1].split()
            # UE2 FNames may reuse another package's capitalization.
            if len(args) >= 2:
                args[1] = canonical.get(args[1].casefold(), args[1])
            if len(args) >= 2 and args[0] in ("load", "start") and args[1] in names:
                current = args[1]
                attempted.add(current)
            elif len(args) >= 3 and args[0] == "shot":
                shots.append((args[1], args[2]))
            elif len(args) >= 5 and args[0] == "turn" and all(x.isdecimal() for x in args[2:4]):
                turns[args[1]] = (int(args[2]), int(args[3]), args[4])
            elif len(args) >= 2 and args[0] == "done":
                completed.add(args[1])
            elif args and args[0] == "FAILED":
                issues.setdefault(current, []).append(" ".join(args))
        elif re.search(r"Warning:|Error:|Critical:|Failed to load|Accessed None", line, re.I):
            issues.setdefault(current, []).append(line[:190])
    warnings = [line for line in (driver + "\n" + backend).splitlines()
                if re.search(r"failed|device lost|warning|unavailable|error:", line, re.I)]
    files = sorted((p for p in batch.glob("Shot*.png") if re.fullmatch(r"Shot\d+\.png", p.name, re.I)),
                   key=lambda p: int(p.stem[4:]))
    # Refuse to associate an image with the wrong level after a dropped shot.
    images = {}
    if len(files) == len(shots) and len(set(shots)) == len(shots):
        for (name, number), path in zip(shots, files):
            if name in names and number in ("1", "2") and image_ok(path):
                target = batch / f"{name}-{number}.png"
                path.rename(target)
                images[name, number] = target
    else:
        for name in completed:
            issues.setdefault(name, []).append(f"Ambiguous screenshot count {len(files)}/{len(shots)}")
    if not attempted:
        attempted.add(names[0])
    for name in names:
        if name not in attempted:
            continue
        row = records[name]
        hints = issues.setdefault(name, [])
        if warnings:
            hints.append("See batch Warnings.txt")
        ms, frames, drop = turns.get(name, (0, 0, ""))
        fps = round(frames * 1000 / ms, 2) if ms else 0
        if drop.lower() == "true":
            hints.append("bDropDetail")
        if 0 < fps < 100:
            hints.append("under 100 FPS")
        for i in ("1", "2"):
            file = images.get((name, i))
            if file:
                row["Image" + i] = f"{batch.name}/{file.name}"
                if file.stat().st_size < 30000:
                    hints.append(f"low image detail in {i}")
        ok = name in completed and ms >= 1300 and frames > 0 and (name, "1") in images and (name, "2") in images
        if ok and digest(images[name, "1"]) == digest(images[name, "2"]):
            hints.append("identical captures")
        if not ok:
            hints.insert(0, "incomplete tour markers or missing image")
        row.update(Status="OK" if ok else "Failed", Frames=frames, Milliseconds=ms,
                   FPS=fps, DropDetail=drop, Batch=batch.name, Warnings=" | ".join(hints[:6]))
        print(f"{name}: {row['Status']} {fps} FPS {row['Warnings']}", flush=True)
    (batch / "Warnings.txt").write_text("\n".join(
        [f"{name} {msg}" for name, group in issues.items() for msg in group] + warnings), encoding="utf-8")
    return [name for name in names if name not in attempted]


def execute(system, run, names, records):
    batch = run / ("Batch-" + datetime.now().strftime("%Y%m%d-%H%M%S-%f"))
    batch.mkdir()
    shots = system.parent / "ScreenShots"
    if any((system / log).exists() for log in LOGS) or any(shots.glob("Shot*.png")):
        raise RuntimeError("Stale logs or screenshots in scratch copy")
    itinerary = "[HammRoute.Paydor]\n" + "".join(f"Itinerary[{i}]={name}\n" for i, name in enumerate(names))
    (system / "HammTour.ini").write_text(itinerary, encoding="ascii")
    (batch / "HammTour.ini").write_text(itinerary, encoding="ascii")
    (system / "VulkanDrv.ini").write_text(PROFILE + "\n", encoding="ascii")
    print(f"{batch}: {', '.join(names)}", flush=True)
    args = [sys.executable, "-B", str(ISOLATOR), "--timeout", str(35 + 15 * len(names)),
            "--system", str(system), URL, "-ini=Start.ini", "-userini=MenuUser.ini", "-log=Start.log"]
    result = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            env=dict(os.environ, UTVK_PROFILE="1"), text=True, errors="replace")
    (batch / "Isolation.txt").write_text(result.stdout, encoding="utf-8")
    for path in [system / name for name in LOGS] + list(shots.glob("Shot*.png")):
        if path.is_file():
            shutil.move(str(path), str(batch / path.name))
    # Never attempt a fallback launch on failure of the isolated desktop,
    # client startup or graphics device. A map error after successful
    # initialization is local to this batch.
    logs = "\n".join(read(batch / name) for name in LOGS)
    if ("Hidden test window verified on separate desktop." not in result.stdout or
            "Vulkan ready: 1920x1200" not in logs or
            "TOUR_TEST " not in logs or
            re.search(r"device.lost|frame failed:|failed graphics|failed itinerary|failed to initialize|no compatible vulkan", logs, re.I) or
            (result.returncode and not re.search(r"CalledProcessError|Isolated process timed out", result.stdout))):
        raise RuntimeError(f"Isolation, graphics or tour initialization failed. Stopping at {batch}")
    remaining = assess(batch, names, records)
    if result.returncode or "TOUR_TEST complete" not in logs or "Log file closed" not in logs:
        print(f"Interrupted batch, see {batch}", flush=True)
    save(run, records)
    return remaining


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, required=True)
    parser.add_argument("--maps", help="comma-separated installed map names")
    parser.add_argument("--batch", type=int, choices=range(1, 13), default=10)
    parser.add_argument("--plan", action="store_true", help="list map batches without copying or launching anything")
    parser.add_argument("--system", type=Path)
    parser.add_argument("--resume", type=Path)
    opts = parser.parse_args()
    game = opts.game.resolve(strict=True)
    if opts.plan:
        maps = inventory(game, opts.maps)
        active = [name for name, row in maps.items() if not row["SameAs"]]
        for group in batches(active, opts.batch):
            print(", ".join(group))
        print(f"{len(maps)} installed packages, {len(active)} distinct maps")
        return 0
    if not opts.system:
        parser.error("Use test_menu.ps1 -SceneCheck Tour")
    system = opts.system.resolve(strict=True)
    scratch = system.parent
    if (system.name != "System" or scratch.parent != Path(tempfile.gettempdir()).resolve() or
            not re.fullmatch(r"UT-Menu-[a-f0-9]{32}-Bench", scratch.name) or
            (scratch / ".hamm-source").read_text(encoding="utf-8-sig") !=
            str(game) + "|" + digest(system / "UT2004.exe").upper()):
        raise RuntimeError("The tour requires test_menu.ps1's isolated copy")
    version = {filename: digest(system / filename) for filename in ("VulkanDrv.dll", "VulkanMenu.u")}
    version["Tour.uc"] = digest(HERE / "Smoke/Tour.uc")
    base = PROJECT / "Results" / ("Tour-" + version["VulkanDrv.dll"][:12].upper())
    if opts.resume:
        run = opts.resume.resolve(strict=True)
        if run.parent != base.resolve() or not re.fullmatch(r"\d{8}-\d{6}-\d{6}", run.name):
            raise ValueError(f"Expected a matching run in {base}")
        manifest = json.loads((run / "Manifest.json").read_text(encoding="utf-8"))
        maps = inventory(game, ",".join(manifest["maps"]))
        if manifest != {"version": version, "maps": maps}:
            raise ValueError("Driver, menu, route or maps changed. Start a fresh tour.")
        with (run / "Tour.csv").open("r", encoding="utf-8-sig", newline="") as stream:
            records = {r["Map"]: r for r in csv.DictReader(stream)}
        if set(records) != set(maps):
            raise ValueError("Incomplete checkpoint")
    else:
        run = base / datetime.now().strftime("%Y%m%d-%H%M%S-%f")
        maps = inventory(game, opts.maps)
        run.mkdir(parents=True)
        (run / "Manifest.json").write_text(json.dumps({"version": version, "maps": maps}, indent=2), encoding="utf-8")
        records = {name: dict(Status="Pending", SameAs=row["SameAs"]) for name, row in maps.items()}
    wanted = {s.strip().casefold() for s in opts.maps.split(",")} if opts.maps else {n.casefold() for n in maps}
    if wanted - {n.casefold() for n in maps}:
        raise ValueError("Requested maps are outside this run")
    selected = {row["SameAs"] or name for name, row in maps.items() if name.casefold() in wanted}
    todo = []
    for name in maps:
        if name not in selected:
            continue
        row = records[name]
        if row["Status"] == "OK" and all(image_ok(run / row[q]) for q in ("Image1", "Image2")):
            continue
        todo.append(name)
        records[name] = dict(Status="Pending", SameAs="")
    print(f"Tour results: {run}\n{len(maps)} packages, {len(todo)} distinct maps to capture", flush=True)
    save(run, records)
    if not todo:
        return 0
    # Native RT loads material dependencies relative to the map. Include
    # indirect mesh imports too. Copy once for all batches in this session.
    for folder, ext in (("Textures", "*.utx"), ("StaticMeshes", "*.usx")):
        dest = scratch / folder
        dest.mkdir(exist_ok=True)
        for f in (game / folder).glob(ext):
            if f.is_file() and not (dest / f.name).exists():
                shutil.copyfile(f, dest / f.name)
    for name in todo:
        if name != BOOT:
            # Opening the engine-reserved name Entry just returns to the
            # resident loading room and never starts the test mutator.
            dest = "TourEntryCopy" if name.casefold() == "entry" else name
            shutil.copyfile(game / "Maps" / (name + ".ut2"), scratch / "Maps" / (dest + ".ut2"))
    for group in batches(todo, opts.batch):
        while group:
            group = execute(system, run, group, records)
    failed = [name for name in todo if records[name]["Status"] != "OK"]
    if failed:
        print(f"Failed maps: {', '.join(failed)}\nResume with -TourResume '{run}'", flush=True)
        return 1
    print(f"Selected maps complete. See {run / 'Tour.csv'}", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
