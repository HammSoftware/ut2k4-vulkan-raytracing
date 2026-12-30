"""Read the HammRoute.Run telemetry, validate all six shots, and export a portable report."""
import argparse
import csv
import hashlib
import html
import json
import math
from pathlib import Path
import re
import shutil
import struct
import sys

NAMES = ("Licht", "Spiegel", "Schatten", "Außenbereich", "Bewegung", "Materialien")
IDS = ("licht", "spiegel", "schatten", "aussen", "bewegung", "materialien")
SHOT = re.compile(r"Shot(\d+)\.(png|bmp)", re.I)


def stats(times):
    """The slowest one percent of *intervals*, rounded up, define the 1% low."""
    order = sorted(times)
    n = len(order)
    tail = math.ceil(n / 100)
    total = sum(order)
    return dict(frames=n, fps=1e6*n/total, low1_fps=1e6*tail/sum(order[-tail:]),
                mean_ms=total/(n*1000), p99_ms=order[math.ceil(0.99*n)-1]/1000,
                max_ms=order[-1]/1000, elapsed_ms=total/1000,
                near_1ms_pct=100*sum(abs(us-1000)<=4 for us in order)/n)


def read_log(log, label=None):
    raw = log.read_bytes()
    text = raw.decode("utf-16" if raw.startswith((b"\xff\xfe", b"\xfe\xff")) else "utf-8-sig",
                      errors="replace")
    matches = re.findall(r"^.*?\bHAMM (BEGIN|SHOT|SAMPLE|US|ROTOR|END|ABORT|DISABLED)\b(.*)$",
                         text, flags=re.M)
    if not matches or matches[0][0] != "BEGIN":
        raise ValueError("Keine abgeschlossene HammRoute-Messung im Protokoll.")
    mode = matches[0][1].split()
    if len(mode) != 3 or mode[:2] != ["1", "6"] or mode[2] not in ("0", "1"):
        raise ValueError("Nicht unterstützte HammRoute-Version oder ungültiger Modus.")
    short = mode[2] == "1"
    if matches[-1][0] != "END" or matches[-1][1].strip() != "6":
        raise ValueError("Test wurde vor Ende der sechsten Szene abgebrochen.")
    if re.search(r"^(Critical|ScriptWarning):.*(HammRoute|VulkanLab|HammLab)", text, re.M | re.I):
        raise ValueError("Die Kamerafahrt oder die Testkarte hat einen Laufzeitfehler gemeldet.")
    previous = -1
    frames = [[] for _ in NAMES]
    scenes = []
    notes = []
    rotor = False
    for cmd, payload in matches[1:-1]:
        fields = payload.split()
        if cmd == "ROTOR":
            if previous != 4 or rotor or short:
                raise ValueError("Unerwartete Rotor-Meldung.")
            rotor = True
        elif cmd == "SHOT":
            if len(fields) < 3 or int(fields[0]) != previous+1 or previous+1 >= len(NAMES):
                raise ValueError("Fehlerhafte Reihenfolge der Standbilder.")
            previous += 1
            scenes.append(dict(id=IDS[previous], name=NAMES[previous], camera=" ".join(fields[1:])))
        elif cmd == "SAMPLE":
            if (short or len(fields) != 3 or previous < 0 or int(fields[0]) != previous
                    or "frames" in scenes[-1]):
                raise ValueError("Ungültiges Messintervall.")
            count, wall = map(int, fields[1:])
            if not 1 <= count <= 16384 or not 1 <= wall < 60000:
                raise ValueError("Unzulässige Dauer oder Länge der Messung.")
            scenes[-1].update(frames=count, wall_ms=wall)
        elif cmd == "US":
            if (short or previous < 0 or len(fields) < 3 or int(fields[0]) != previous
                    or "frames" not in scenes[-1] or int(fields[1]) != len(frames[previous])):
                raise ValueError("Fehlende oder doppelte Zeile mit Framezeiten.")
            chunk = list(map(int, fields[2:]))
            if not 1 <= len(chunk) <= 32 or min(chunk) <= 0:
                raise ValueError("Ungültige Framezeiten.")
            frames[previous].extend(chunk)
        else:
            raise ValueError(f"Unerwarteter Datensatz {cmd}. Bitte nur einen Lauf auswerten.")
    if previous != len(NAMES)-1:
        raise ValueError("Unvollständige Kamerafahrt.")
    if not short:
        for scene, sample in zip(scenes, frames):
            if len(sample) != scene.get("frames"):
                raise ValueError(f"Unvollständige Messreihe für {scene['name']}.")
            scene.update(stats(sample))
            scene["wall_fps"] = len(sample)*1000/scene["wall_ms"]
            if abs(scene["wall_ms"] - scene["elapsed_ms"]) > scene["wall_ms"]*0.05:
                notes.append(f"{scene['name']} · Engine-Zeit weicht um über 5 % von der Echtzeit ab.")
        if not rotor:
            notes.append("Kein gesteuerter Rotor im Bewegungsraum erkannt.")
    def extract(pattern):
        found = re.findall(pattern, text, re.M | re.I)
        return found[-1].strip() if found else None
    driver = extract(r"^Log: Initializing (\w+Drv) ")
    # Keep earlier protocol-1 logs attached to the map that actually ran.
    level = extract(r"^Log: Browse:\s*(DM-(?:Vulkan|Hamm)Lab)(?:\.ut2)?(?=[?\s]|$)")
    level = "DM-HammLab" if level and level.casefold()=="dm-hammlab" else "DM-VulkanLab"
    size = extract(r"\bSetRes\s+(\d+x\d+)")
    version = extract(r"^Init: Version:\s*([^\r\n]+)")
    adapter = extract(r"^Log: (?:\w+Drv: Adapter|GL_RENDERER\s*)\s*:\s*([^\r\n]+)")
    all_times = [i for sample in frames for i in sample]
    summary = stats(all_times) if not short else None
    if summary:
        if summary["near_1ms_pct"] >= 25:
            notes.append(f"{fmt(summary['near_1ms_pct'])} % der Intervalle liegen bei 1 ms ± 4 µs. "
                         "Ein mögliches Limit von 1.000 FPS kann Unterschiede zwischen Treibern verdecken.")
        summary["wall_ms"] = sum(i["wall_ms"] for i in scenes)
        summary["wall_fps"] = summary["frames"]*1000/summary["wall_ms"]
    report = dict(protocol=1, map=level, label=label or driver or "UT2004",
                  version=version, driver=driver, adapter=adapter, resolution=size, rotor=rotor,
                  log_sha256=hashlib.sha256(raw).hexdigest(),
                  measurement="UT2004 client tick / TimeDilation", generated_fps=None,
                  displayed_fps=None, warnings=notes, summary=summary, scenes=scenes)
    return report, frames


def read_layer(log):
    """Count device and interpolation statistics independently.

    QueuePresent on the game increments the device presentation counter even
    when interpolation is skipped. A swapchain has its own (overlapping)
    input count, so adding those inputs to the device count would double it.
    """
    raw = log.read_bytes()
    text = raw.decode("utf-16" if raw.startswith((b"\xff\xfe", b"\xfe\xff")) else "utf-8-sig",
                      errors="replace")
    devices, chains = [], []
    for line in text.splitlines():
        device = re.search(r"\bpresentations\s+(\d+)\s*/\s*effect passes\s+(\d+)\s*$",line)
        fg = re.search(r"\b(?:Hamm )?FG (\d+)x:\s*input (\d+)\s*/\s*interpolated presents (\d+)"
                       r"\s*/\s*missed (\d+)\s*$",line)
        if device:
            devices.append(dict(presentations=int(device[1]), effect_passes=int(device[2])))
        elif fg:
            mode, count, generated, missed = map(int,fg.groups())
            if mode not in (2,4) or generated+missed > count*(mode-1):
                raise ValueError("Unplausible Daten zur Frame Generation im Layer-Protokoll.")
            chains.append(dict(factor=mode, input=count, interpolated_presents=generated, missed=missed))
        elif re.search(r"\b(presentations\s+\d+|(?:Hamm )?FG \d+x:)",line):
            raise ValueError("Unvollständige Zählerzeile im Layer-Protokoll.")
    if not devices:
        raise ValueError("Im Layer-Protokoll fehlen die abschließenden Präsentationszähler.")
    calls = sum(i["presentations"] for i in devices)
    inputs = sum(i["input"] for i in chains)
    added = sum(i["interpolated_presents"] for i in chains)
    if inputs>calls or calls==0:
        raise ValueError("Kein vollständiger Lauf im Layer-Protokoll. Bitte das Testende abwarten.")
    return dict(log_sha256=hashlib.sha256(raw).hexdigest(),
                scope="all logged sessions, including menu, warm-up and captures",
                presentations=calls, effect_passes=sum(i["effect_passes"] for i in devices),
                fg_input=inputs, interpolated_presents=added,
                missed=sum(i["missed"] for i in chains),
                total_presents=calls+added, submission_ratio=(calls+added)/calls,
                devices=devices, swapchains=chains)


def layer_panel(result):
    data = result.get("layer")
    if not data:
        return ""
    def number(n):
        return f"{int(n):,}".replace(",",".")
    modes = sorted({int(s["factor"]) for s in data["swapchains"] if s["input"]})
    mode = " / ".join(f"{n}×" for n in modes) if modes else "ohne FG-Messreihe"
    title = html.escape(result["label"])
    blocks = [f'<section><h2>Vulkan-Ausgabe · {title}</h2>',
              '<p>Gesamtes Layer-Protokoll einschließlich Menü, Aufwärmphase und Standbildern.</p>',
              '<div class="metrics"><table><thead><tr><th>Modus</th><th>Spiel</th>'
              '<th>Zwischenbilder</th><th>Summe</th><th>Ausgelassen</th><th>Effektdurchläufe</th>'
              '</tr></thead><tbody><tr>', f'<td>{mode}</td>']
    blocks.extend("<td>"+number(data[k])+"</td>" for k in
                  ("presentations","interpolated_presents","total_presents","missed","effect_passes"))
    blocks.append("</tr></tbody></table></div>")
    if data["interpolated_presents"]:
        blocks.append(f'<p>Für {number(data["presentations"])} Übergaben des Spiels kamen '
                      f'{number(data["interpolated_presents"])} interpolierte Bilder hinzu. '
                      f'Das entspricht im Mittel {fmt(data["submission_ratio"],3)} Übergaben pro Original. '
                      f'Die Interpolation verarbeitete {number(data["fg_input"])} Originalbilder.</p>')
    blocks.append('<p>Die Zähler erfassen Aufrufe zur Bildausgabe. Wie viele Bilder der Monitor '
                  'tatsächlich angezeigt hat, bleibt offen. Engine-FPS beziehen sich ausschließlich '
                  'auf die gemessenen Kamerafahrten.</p></section>')
    return "".join(blocks)


def select_shots(folder, first):
    picks = {}
    for image in folder.iterdir():
        hit = SHOT.fullmatch(image.name)
        if not hit or not image.is_file():
            continue
        i = int(hit[1])
        if first is not None and not first <= i < first+len(NAMES):
            continue
        if i in picks:
            raise ValueError(f"Mehrere Bilder für Shot {i} im selben Verzeichnis.")
        picks[i] = image
    if first is None:
        if len(picks) != len(NAMES):
            raise ValueError(f"{len(picks)} Bilder gefunden. Für sechs bestimmte Bilder --first NUMMER setzen.")
        first = min(picks)
    missing = [i for i in range(first, first+len(NAMES)) if i not in picks]
    if missing:
        raise ValueError(f"Fehlende Bildnummern {missing}.")
    return [picks[i] for i in range(first, first+len(NAMES))]


def resolution(path):
    with path.open("rb") as stream:
        head = stream.read(32)
    if len(head) >= 24 and head.startswith(b"\x89PNG\r\n\x1a\n") and head[12:16] == b"IHDR":
        w, h = struct.unpack_from(">II", head, 16)
    elif len(head) >= 26 and head.startswith(b"BM"):
        w, h = struct.unpack_from("<ii", head, 18)
    else:
        raise ValueError(f"Unbekannte Bilddaten in {path.name}.")
    if w <= 0 or h == 0:
        raise ValueError(f"Ungültige Bildgröße in {path.name}.")
    return f"{w}x{abs(h)}"


def attach_images(report, shots, out):
    size = {resolution(p) for p in shots}
    if len(size) != 1:
        raise ValueError("Die Aufnahmeauflösungen stimmen nicht überein.")
    report["resolution"] = size.pop()
    for scene, image in zip(report["scenes"], shots):
        scene["image"] = scene["id"] + image.suffix.lower()
        target = out/scene["image"]
        if target.resolve() != image.resolve():
            shutil.copyfile(image, target)
        scene["image_sha256"] = hashlib.sha256(target.read_bytes()).hexdigest()


def read_reference(path, report, out):
    ref = json.loads(path.read_text(encoding="utf-8-sig"))
    if (ref.get("protocol") != 1 or ref.get("map") != report["map"]
            or [s["id"] for s in ref["scenes"]] != list(IDS)):
        raise ValueError("Die Referenz gehört nicht zu dieser Kamerafahrt.")
    if path.resolve() == (out/"report.json").resolve():
        raise ValueError("Ein separates Ziel für den Vergleich auswählen.")
    for key in ("map_sha256", "resolution", "version", "rotor"):
        if (ref.get(key) is not None and report.get(key) is not None
                and ref[key] != report[key]):
            report["warnings"].append(f"Vergleich unter abweichenden Bedingungen bei {key}.")
    for a,b in zip(report["scenes"], ref["scenes"]):
        if a["camera"] != b["camera"]:
            raise ValueError(f"Abweichende Kamerakoordinaten in {a['name']}.")
        if "image" not in b:
            continue
        suffix = Path(b["image"]).suffix.lower()
        if suffix not in (".png", ".bmp") or b["image"] != b["id"]+suffix:
            raise ValueError("Ungültiger relativer Bildname.")
        source = path.parent/b["image"]
        if source.resolve().parent != path.parent.resolve() or not source.is_file():
            raise ValueError("Referenzbild fehlt oder liegt außerhalb des Verzeichnisses.")
        if hashlib.sha256(source.read_bytes()).hexdigest() != b["image_sha256"]:
            raise ValueError("Referenzbild passt nicht zum Protokoll.")
        b["image"] = "ref-"+b["image"]
        shutil.copyfile(source, out/b["image"])
    return ref

STYLE = """
*{box-sizing:border-box} html{color-scheme:dark;scroll-behavior:smooth}
body{margin:0 auto;width:min(1280px,93%);background:#101618;color:#f2f6f7;font:16px/1.5 system-ui,sans-serif}
header{margin:3rem 0 1.25rem;border-bottom:1px solid #384648;padding-bottom:1.75rem}
h1,h2,p{margin:0}h1{font-size:clamp(2rem,4vw,3.8rem);letter-spacing:-.05em;line-height:1.1;margin:.75rem 0}
h2{font-size:1.65rem;letter-spacing:-.02em}h2 span,header span,.change{color:#8feac0}
header span,h2 span,small{font:600 .85rem/1.6 ui-monospace,Consolas,monospace;letter-spacing:.07em}
small{color:#b4c6ce}h2 span{margin-right:1rem}a{color:inherit;text-underline-offset:.25rem}
a:hover{color:#8feac0}p,figcaption,footer{color:#b8c6c8}aside{color:#ffd49f;margin:1.3rem 0}
nav,.quick,.views{display:flex;flex-wrap:wrap;gap:.8rem}nav{gap:1.6rem;margin:1.6rem 0 2.8rem}
nav a,.links a{font-size:.9rem}.links a{margin-right:1.3rem}.quick div{flex:1;min-width:9rem;
background:#1b2529;border-radius:.6rem;padding:1rem 1.35rem}
.quick strong{font:550 clamp(1.7rem,2.7vw,2.6rem)/1.4 system-ui,sans-serif;display:block;font-variant-numeric:tabular-nums}
.quick div:first-child strong{color:#8feac0}section{border-top:1px solid #354346;padding:1.75rem 0}
figure{margin:.75rem 0;min-width:min(100%,21rem);flex:1}img{border-radius:.5rem;display:block;width:100%;height:auto}
figcaption{margin-bottom:.55rem;font-size:.95rem}.metrics{overflow:auto}table{width:100%;border-collapse:collapse;white-space:nowrap}
th,td{text-align:right;font-size:.92rem;padding:.6rem .7rem;font-variant-numeric:tabular-nums}
td{border-top:1px solid #2e393c}th{font-weight:500;color:#a6bbc1}
th:first-child,td:first-child{padding-left:0;text-align:left}th:last-child,td:last-child{padding-right:0}
svg{display:block;width:100%;height:4.7rem;background:#141e22;border-radius:.35rem;margin-top:.7rem}
.graph{color:#a7bbbb;font-size:.8rem;display:flex;justify-content:space-between;margin-top:.25rem}
footer{padding:1.65rem 0 3rem;border-top:1px solid #3b4548;font-size:.91rem;max-width:84ch}
"""


def fmt(x, digits=1):
    return f"{x:.{digits}f}".replace(".", ",")


def plot(series, ymax):
    # Draw the largest frame time within each interval so hitches survive downsampling.
    buckets = min(800, len(series))
    elapsed, now = sum(series), 0
    values = [0]*buckets
    for us in series:
        b = min(buckets-1, now*buckets//elapsed)
        values[b] = max(values[b], us)
        now += us
    columns = " ".join(f"M{i},76V{76 - v/ymax*72:.2f}" for i,v in enumerate(values))
    ref_time = 76 - (1e6/60) / ymax*72
    return (f'<svg viewBox="-1 0 {buckets+2} 78" preserveAspectRatio="none" role="img" '
            'aria-label="Längstes Frameintervall je Zeitabschnitt">'
            f'<path d="{columns}" stroke="#78bca9" stroke-width="1"/>'
            f'<line x1="-1" x2="{buckets}" y1="{ref_time:.2f}" y2="{ref_time:.2f}" '
            'stroke="#e7c088" stroke-dasharray="5 4"/></svg>'
            f'<div class="graph"><span>Framezeiten · 0 bis {fmt(ymax/1000)} ms</span>'
            '<span>Linie bei 16,67 ms</span></div>')


def render(result, frames, ref):
    esc = html.escape
    def metrics(current, old):
        rows = []
        if "fps" in current:
            rows.append((result["label"],current))
        if old and "fps" in old:
            rows.append((ref["label"],old))
        if not rows:
            return ""
        table = ('<div class="metrics"><table><thead><tr><th>Lauf</th><th>FPS</th>'
                 '<th>1 % Low</th><th>Ø ms</th><th>P99 ms</th><th>Max. ms</th>'
                 '<th>Frames</th><th>Echtzeit-FPS</th></tr></thead><tbody>')
        for name, row in rows:
            table += (f'<tr><td>{esc(name)}</td><td>{fmt(row["fps"])}</td>'
                      f'<td>{fmt(row["low1_fps"])}</td><td>{fmt(row["mean_ms"],2)}</td>'
                      f'<td>{fmt(row["p99_ms"],2)}</td><td>{fmt(row["max_ms"],2)}</td>'
                      f'<td>{row["frames"]}</td><td>{fmt(row["wall_fps"])}</td></tr>')
        return table+"</tbody></table></div>"
    title = esc(result["label"])
    meta = " · ".join(esc(s) for s in (result["adapter"],result["resolution"],result["version"]) if s)
    page = ['<!doctype html><html lang="de"><head><meta charset="utf-8">',
            '<meta name="viewport" content="width=device-width, initial-scale=1">',
            f'<title>{esc(result["map"])} · {title}</title><style>{STYLE}</style></head><body>',
            f'<header><span>UT2004 &nbsp; / &nbsp; {esc(result["map"].upper())}</span>',
            f'<h1>{title}</h1><p>{meta}</p></header>']
    summary = result["summary"]
    if summary:
        old_sum = ref and ref["summary"]
        page.append('<div class="quick">')
        for k, v in (("Engine-FPS",fmt(summary["fps"])),("1 % Low",fmt(summary["low1_fps"])),
                     ("P99 in ms",fmt(summary["p99_ms"],2)),("Frames",str(summary["frames"]))):
            page.append(f'<div><small>{k}</small><strong>{v}</strong></div>')
        page.append('</div>')
        if old_sum:
            page.append(metrics(summary,old_sum))
            change = 100*(summary["fps"]/old_sum["fps"]-1)
            page.append(f'<p>Änderung der Engine-FPS gegenüber {esc(ref["label"])} '
                        f'<b class="change">{"+" if change>0 else ""}{fmt(change)} %</b></p>')
    else:
        page.append("<p>Sechs Standbilder ohne Zeitmessung</p>")
    page.extend("<aside>"+esc(w)+"</aside>" for w in result["warnings"])
    page.append(layer_panel(result))
    if ref:
        page.append(layer_panel(ref))
    page.append('<nav>'+"".join(f'<a href="#{s["id"]}">{s["name"]}</a>' for s in result["scenes"])+'</nav>')
    ymax = max(20000, max((max(values) for values in frames if values),default=0))
    for i, scene in enumerate(result["scenes"]):
        old = ref and ref["scenes"][i]
        page.append(f'<section id="{scene["id"]}"><h2><span>0{i+1}</span>{scene["name"]}</h2><div class="views">')
        for data, scene_data in ((result,scene),(ref,old)):
            if not scene_data or "image" not in scene_data:
                continue
            path = esc(scene_data["image"])
            label = esc(data["label"])
            page.append(f'<figure><figcaption>{label}</figcaption><a href="{path}">'
                        f'<img src="{path}" loading="lazy" alt="{scene["name"]} · {label}"></a></figure>')
        page.append('</div>'+metrics(scene,old))
        if frames[i]:
            page.append(plot(frames[i],ymax))
        page.append('</section>')
    page.append('<footer>Die FPS beruhen auf den Zeitabständen zwischen Spiel-Ticks. '
                'Die Spalte Echtzeit-FPS verwendet die Zeit der Systemuhr zur Kontrolle. '
                '1 % Low ist der Kehrwert des mittleren Intervalls der langsamsten 1 % aller Frames. '
                'P99 ist das 99. Perzentil der einzelnen Intervalle. Die Messung erfasst weder '
                'generierte Zwischenbilder noch die Ausgabe am Monitor. '
                'Ladephasen und Standbilder liegen außerhalb der Fahrten.</footer>')
    page.append('<p class="links"><a href="report.json">Messwerte als JSON</a>'
                '<a href="frames.csv">Framezeiten als CSV</a></p><br></body></html>')
    return "\n".join(page)


def export(opts):
    result, frames = read_log(opts.log, opts.label)
    if getattr(opts,"layer",None) is not None:
        result["layer"] = read_layer(opts.layer)
    out = opts.out
    level = opts.map or opts.log.parent.parent/"Maps"/(result["map"]+".ut2")
    if opts.map or level.is_file():
        result["map_sha256"] = hashlib.sha256(level.read_bytes()).hexdigest()
    if opts.reference and opts.reference.resolve() == (out/"report.json").resolve():
        raise ValueError("Ein separates Ziel für den Vergleich auswählen.")
    out.mkdir(parents=True, exist_ok=True)
    if opts.shots:
        attach_images(result, select_shots(opts.shots, opts.first), out)
    ref = read_reference(opts.reference, result, out) if opts.reference else None
    if ref:
        result["reference_log_sha256"] = ref["log_sha256"]
    page = render(result, frames, ref)
    with (out/"frames.csv").open("w", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(["scene","frame","elapsed_us","interval_us"])
        for key, times in zip(IDS, frames):
            elapsed = 0
            for i, us in enumerate(times):
                elapsed += us
                writer.writerow([key,i,elapsed,us])
    (out/"report.json").write_text(json.dumps(result, indent=2, ensure_ascii=False)+"\n", encoding="utf-8")
    (out/"report.html").write_text(page, encoding="utf-8")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log",type=Path)
    parser.add_argument("--out",type=Path,required=True)
    parser.add_argument("--layer",type=Path,help="Optional HammLayer.log including the final presentation counters")
    parser.add_argument("--label",help="Human-readable test label")
    parser.add_argument("--shots",type=Path,help="Directory with six consecutive Shot*.png or Shot*.bmp")
    parser.add_argument("--first",type=int,help="First shot number if directory contains more than six shots")
    parser.add_argument("--reference",type=Path,help="report.json of another run for comparison")
    parser.add_argument("--map",type=Path,help="DM-VulkanLab.ut2 for provenance, default ../Maps relative to log")
    opts = parser.parse_args()
    if opts.first is not None and (not opts.shots or opts.first < 0):
        parser.error("--first requires --shots and a non-negative number")
    try:
        result = export(opts)
    except (OSError,ValueError,TypeError,KeyError,IndexError,ZeroDivisionError) as err:
        parser.error(str(err))
    for text in result["warnings"]:
        print(text,file=sys.stderr)
    print(opts.out/"report.html")
    if "layer" in result:
        print("All sessions | {presentations} original + {interpolated_presents} interpolated "
              "= {total_presents} present calls | {missed} missed | displayed FPS unknown".format(**result["layer"]))
    if result["summary"]:
        print("Engine FPS {fps:.2f} | 1% low {low1_fps:.2f} | P99 {p99_ms:.2f} ms".format(**result["summary"]))


if __name__ == "__main__":
    main()
