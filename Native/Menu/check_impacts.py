"""Match the rifle attachment's real hits against native projector readback."""

import argparse
import math
import re
from pathlib import Path


def xyz(text):
    return tuple(map(float, text.split(",")))


def visible_change(sample):
    _, dark, changed, _ = sample
    return dark >= 3 or changed >= 6


def faint_change(sample):
    alpha, _, _, detail = sample
    # Legacy traces only have brightness and the two depths. A low alpha
    # alone is never evidence that a mark reached the image.
    return 0 < alpha < 64 and len(detail) >= 6 and int(detail[3]) >= 6


def check(game, renderer, generation):
    shots = [line.split("IMPACT_TEST ")[1].split() for line in game.splitlines()
             if re.search(r"IMPACT_TEST (shot|control) ", line)]
    if ([s[0] for s in shots] != ["shot"] * 24 + ["control"] * 4
            or "IMPACT_TEST END" not in game or "IMPACT_TEST FAILED" in game
            or not re.search(rf"IMPACT_TEST status VKM1 4318 \d+ 1 {generation} 1 1\b", game)):
        print("Incomplete game log or unexpected settings.")
        return 1
    frames, samples = {}, []
    for line in renderer.splitlines():
        if line.startswith("Impact frame "):
            fields = line.split()
            frames[int(fields[2])] = tuple(map(int, fields[4::2]))
        elif line.startswith("Impact sample "):
            _, _, frame, phase, centre, _, alpha, dark, changed, *detail = line.split()
            samples.append((int(frame), float(phase), xyz(centre), int(alpha), int(dark), int(changed), detail))

    failed = missing = delivered = strong = observed = faint = 0
    print("FG", generation, "frames", len(frames), "with projectors",
          sum(raw > 0 for raw, _, _ in frames.values()), "native",
          sum(native > 0 for _, _, native in frames.values()))
    series = {"single": [0, 0], "burst": [0, 0], "control": [0, 0]}
    positions = []
    for i, shot in enumerate(shots):
        kind, number, frame, time, drop, centre = shot[:6]
        start, pos = int(frame), xyz(centre)
        if any(math.dist(pos, old) < 14 for old in positions):
            print("Overlapping hit footprints", centre)
            return 1
        positions.append(pos)
        if kind == "shot":
            kind = "single" if i < 16 else "burst"
            if int(number) != i + 1 or shot[8] != shot[9]:
                print("Missing hit effect or incorrect shot sequence", shot)
                return 1
            if 16 < i < 24 and not 0 < float(time) - float(shots[i - 1][3]) < .5:
                print("Invalid burst cadence", time)
                return 1
        # UE2 submits alpha=0 when a decal is born. Test the first nonzero
        # fade value even if only one display frame has already elapsed.
        rows = [s for s in samples if s[0] >= start and math.dist(s[2], pos) <= 6.]
        submitted = min((s[0] for s in rows), default=None)
        first = min((s[0] for s in rows if s[3]), default=None)
        label = f"{kind} {number:>2} at {time}s drop={drop} frame={start}"
        if first is None or first > start + 3 or first not in frames:
            print(label, "NO MATCHING PROJECTOR" if submitted is None else "LATE OR ZERO ALPHA",
                  f"centre={submitted} first={first} batches / vertices / native",
                  [frames.get(i) for i in range(start, start + 4)])
            missing += 1
            continue
        raw, verts, native = frames[first]
        series[kind][0] += 1
        # Terrain can include another projected surface slightly below the
        # hit. Match each phase to the closest receiver and count frames once.
        measurements = {}
        for s in sorted(rows, key=lambda row: math.dist(row[2], pos)):
            if s[3]:
                measurements.setdefault((s[0], s[1]), s[3:])
        phases = {phase: values for (n, phase), values in measurements.items() if n == first}
        expected = {1., .5} if generation else {1.}
        # Also catch intermittent losses during the fully visible part of
        # the fade. A zero-alpha final frame is normal for retired marks.
        gaps = [key for key, values in measurements.items()
                if values[0] >= 64 and not visible_change(values)]
        # A low-contrast first frame on a dark receiver counts only if
        # six pixels darken in all three channels and the same phase then
        # reaches normal visibility. Never excuse a blank first frame.
        normal = {}
        for (n, phase), values in measurements.items():
            if values[0] >= 64 and visible_change(values):
                normal[phase] = min(n, normal.get(phase, n))
        low = {phase for phase, values in phases.items() if not visible_change(values)}
        present = {(s[0], s[1]) for s in rows}
        last = max(s[0] for s in rows)
        absent = [(n, phase) for n in range(submitted, last + 1) for phase in expected
                  if (n, phase) not in present]
        visible = (native and not gaps and not absent and set(phases) == expected
                   and all(faint_change(phases[phase]) and phase in normal for phase in low))
        real = sum(phase == 1. for _, phase in present)
        observed += real
        print(label, f"centre={submitted} first={first} submitted={raw}/{verts} native={native}",
              f"last={last} real={real}",
              "phase:(alpha,dark,changed)", {p: v[:3] for p, v in phases.items()},
              "OK" if visible else "NO OUTPUT")
        if low or not visible:
            print("First frame brightness / projected Z / scene Z / all-channel pixels / total RGB drop / peak",
                  {p: v[3] for p, v in phases.items()}, "normal contrast at alpha >=64", normal)
        if visible:
            series[kind][1] += 1
            delivered += 1
            strong += int(all(v[1] >= 3 for v in phases.values()))
            faint += int(bool(low))
        else:
            failed += 1
            if absent:
                print("Missing phases", len(absent), "starting at", absent[0])
            if gaps:
                lost = min(frame for frame, _ in gaps)
                detail = measurements.get((lost, 1.), (None, None, None, []))[3]
                print("Missing samples", len(gaps), "from", lost, "brightness / projected Z / scene Z", detail[:3])
    for key, count in zip(("single", "burst", "control"), (16, 8, 4)):
        print(f"{key} hits {count}, matching native projectors {series[key][0]}, visible {series[key][1]}")
    print(f"FG{generation} visible from first nonzero alpha {delivered}/{len(shots)},"
          f" first-frame contrast >=25% {strong}/{len(shots)},"
          f" faint fade-in confirmed {faint},"
          f" no matching projector {missing}, missing output {failed},"
          f" real frame observations {observed}")
    return int(bool(failed or missing))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game_log", type=Path)
    parser.add_argument("renderer_log", type=Path)
    parser.add_argument("generation", type=int, choices=[0, 2])
    args = parser.parse_args()
    raise SystemExit(check(args.game_log.read_text(encoding="utf-8", errors="replace"),
                           args.renderer_log.read_text(encoding="utf-8", errors="replace"),
                           args.generation))
