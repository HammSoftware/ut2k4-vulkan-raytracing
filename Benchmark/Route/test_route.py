"""Fixture tests for parsing and comparing route protocol 1 without a game client."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import struct
import tempfile
import unittest

import compare
import report


def records(short=False):
    yield f"BEGIN 1 6 {int(short)}"
    for i in range(6):
        yield f"SHOT {i} 0,705.00,166.00 0,0,0"
        if short:
            continue
        if i == 4:
            yield "ROTOR 13000,0,0"
        yield f"SAMPLE {i} 320 3200"
        for start in range(0,320,32):
            yield f"US {i} {start}" + " 10000"*32
    yield "END 6"


def fixture(short=False):
    return ("Init: Version: 3374 (128.29)\nLog: Initializing D3D11Drv (Direct3D 11 renderer)...\n"
            "Log: D3D11Drv: SetRes 1x1 fullscreen=0\n"
            + "".join(f"ScriptLog: HAMM {s}\n" for s in records(short)))


def pixel_bmp():
    return (struct.pack("<2sIHHI", b"BM", 58, 0, 0, 54)
            + struct.pack("<IiiHHIIiiII", 40, 1, 1, 1, 24, 0, 4, 0, 0, 0, 0)
            + bytes((90,124,80,0)))


class RouteTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.temp = Path(tmp.name)
        self.log = self.temp/"test.log"
        self.log.write_text(fixture(),encoding="utf-8")
        self.opts = argparse.Namespace(log=self.log, out=self.temp/"first", label=None,
                                       reference=None, shots=None, first=None, map=None)

    def test_stats(self):
        times = [1000]*98+[2000,5000]
        self.assertEqual(report.stats(times)["low1_fps"],200)
        self.assertEqual(report.stats(times)["p99_ms"],2)
        self.assertEqual(report.stats(times)["max_ms"],5)
        self.assertAlmostEqual(report.stats(times)["fps"],1e8/105000)

    def test_full_export(self):
        result = report.export(self.opts)
        data = json.loads((self.opts.out/"report.json").read_text(encoding="utf-8"))
        self.assertEqual(result,data)
        self.assertEqual(data["map"],"DM-VulkanLab")
        self.assertEqual(data["driver"],"D3D11Drv")
        self.assertEqual(data["warnings"],[])
        self.assertIsNone(data["generated_fps"])
        self.assertIsNone(data["displayed_fps"])
        self.assertEqual(data["summary"]["fps"],100)
        self.assertEqual(data["summary"]["wall_fps"],100)
        self.assertEqual(data["summary"]["frames"],1920)
        with (self.opts.out/"frames.csv").open(newline="",encoding="utf-8") as file:
            rows = list(csv.reader(file))
            self.assertEqual(len(rows),1921)
            self.assertEqual(rows[-1],["materialien","319","3200000","10000"])

    def test_map_provenance(self):
        (self.temp/"Maps").mkdir()
        (self.temp/"System").mkdir()
        self.opts.log=self.temp/"System"/"test.log"
        for n in range(6):
            (self.temp/f"Shot{n:05d}.bmp").write_bytes(pixel_bmp())
        self.opts.shots=self.temp
        for name in ("DM-VulkanLab","DM-HammLab"):
            (self.temp/"Maps"/(name+".ut2")).write_bytes(name.encode())
            self.opts.log.write_text(f"Log: Browse: {name}?Game=XGame.xDeathMatch\n"+fixture(),encoding="utf-8")
            self.opts.out=self.temp/name
            self.opts.label=name
            data=report.export(self.opts)
            self.assertEqual(data["map"],name)
            self.assertEqual(data["map_sha256"],hashlib.sha256(name.encode()).hexdigest())
            self.assertIn(name,(self.opts.out/"report.html").read_text(encoding="utf-8"))
        self.assertEqual([r["tag"] for r in compare.read_folders(self.temp)],["DM-VulkanLab"])
        self.opts.reference=self.temp/"DM-VulkanLab"/"report.json"
        self.assertRaises(ValueError,report.export,self.opts)

    def test_cap_notice(self):
        self.log.write_text(fixture().replace(" 10000"," 1000").replace("320 3200","320 320"), encoding="utf-8")
        data = report.export(self.opts)
        self.assertEqual(data["summary"]["near_1ms_pct"],100.0)
        self.assertIn("1.000 FPS",data["warnings"][0])

    def test_layer_summary(self):
        path = self.temp/"HammLayer.log"
        path.write_text("presentations 0 / effect passes 0\n"
                        "Hamm FG 4x: input 6123 / interpolated presents 18366 / missed 0\n"
                        "presentations 6123 / effect passes 0\n"
                        "Hamm FG 2x: input 5 / interpolated presents 3 / missed 1\n"
                        "presentations 8 / effect passes 7\n",encoding="utf-8")
        self.opts.layer = path
        result = report.export(self.opts)
        data = result["layer"]
        self.assertEqual(len(data["devices"]),3)
        self.assertEqual(data["presentations"],6131)
        self.assertEqual(data["fg_input"],6128)
        self.assertEqual(data["interpolated_presents"],18369)
        self.assertEqual(data["total_presents"],24500)
        self.assertEqual(data["missed"],1)
        self.assertEqual(data["effect_passes"],7)
        self.assertEqual(result["summary"]["fps"],100)
        self.assertIsNone(result["displayed_fps"])
        self.assertIsNone(result["generated_fps"])
        page=(self.opts.out/"report.html").read_text(encoding="utf-8")
        self.assertIn("24.500",page)
        self.assertIn("2× / 4×",page)
        self.assertIn("Gesamtes Layer-Protokoll",page)

    def test_layer_no_fg_and_partial(self):
        path = self.temp/"HammLayer.log"
        path.write_text("presentations 19 / effect passes 12",encoding="utf-8")
        self.assertEqual(report.read_layer(path)["total_presents"],19)
        for text in ["presentations 0 / effect passes 0", "Hamm FG 4x ready",
                     "Hamm FG 2x: input 7 / interpolated presents 6 / missed 0\npresentations 1 / effect passes 0",
                     "presentations 1 / effect passes 0\nHamm FG 4x: input 5 / interpolated presents"]:
            path.write_text(text,encoding="utf-8")
            self.assertRaises(ValueError,report.read_layer,path)

    def test_short_run(self):
        self.log.write_text(fixture(True),encoding="utf-16")
        result = report.export(self.opts)
        self.assertIsNone(result["summary"])
        self.assertEqual(len(result["scenes"]),6)

    def test_no_partial_data(self):
        for text in [fixture().replace("US 1 0","US 1 32"),
                     fixture().replace("US 4 0 ","US 4 0 0 "),
                     fixture().replace("SHOT 2","SHOT 3"),
                     fixture().replace("END 6","ABORT"),
                     fixture().replace("320 3200","319 3200"),
                     fixture()+fixture()]:
            self.log.write_text(text,encoding="utf-8")
            self.assertRaises(ValueError, report.export, self.opts)

    def test_compare_and_escaping(self):
        for n in range(0,6):
            (self.temp/f"Shot{n:05d}.bmp").write_bytes(pixel_bmp())
        self.opts.shots = self.temp
        self.opts.label = "<script>Hello</script>"
        report.export(self.opts)
        self.opts.reference = self.opts.out/"report.json"
        self.assertRaises(ValueError,report.export,self.opts)
        self.opts.label = "second"
        self.opts.out = self.temp/"second"
        report.export(self.opts)
        html = (self.opts.out/"report.html").read_text(encoding="utf-8")
        self.assertIn("&lt;script&gt;",html)
        self.assertNotIn("<script>",html)
        self.assertEqual(html.count("<img "),12)
        self.assertTrue((self.opts.out/"ref-bewegung.bmp").is_file())
        self.assertTrue((self.opts.out/"bewegung.bmp").is_file())
        self.assertNotIn(str(self.temp), html)

    def test_screenshot_conflicts(self):
        self.assertRaises(ValueError,report.select_shots,self.temp,None)
        for n in range(500,507):
            (self.temp/f"Shot{n}.png").write_bytes(b"X")
        self.assertRaises(ValueError,report.select_shots,self.temp,None)
        self.assertEqual(report.select_shots(self.temp,501)[0].name,"Shot501.png")
        self.assertRaises(ValueError,report.select_shots,self.temp,502)
        self.assertRaises(ValueError,report.resolution,self.temp/"Shot501.png")


if __name__ == "__main__":
    unittest.main()
