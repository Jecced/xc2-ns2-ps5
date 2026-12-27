# SPDX-License-Identifier: GPL-3.0-or-later
import contextlib
import io
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from boot_report import compare, decode


def boot(cold):
    lines = [
        "runtime: nxrt starting",
        "package: NUP direct: test no directory fallback",
        "package: index plan pending=10 reused=0 bytes=42" if cold else
        "package: index plan pending=0 reused=10 bytes=0",
        "package: setup begin steps=7 locale=zh" if cold else "package: setup begin steps=2 locale=en",
        "overlay_ps5: LIVE FRAME #1 (59.9 FPS)",
        "program: functions=110631 resume=742 image=1 hits=" +
        ("0/104 direct=0" if cold else "104/104 direct=1") +
        " repaired=0 read_ms=1 prepare_ms=200 link_ms=100 bind_ms=300",
        "program: shaders ready=1 " + ("reuse=0 compiled=12137" if cold else "reuse=1 compiled=0") +
        " time_ms=100",
        "package: setup finish failures=0 cancelled=0 bytes=0 painted=42 elapsed_ms=4000",
        "package: native modules=7 shader directory ready",
        "nvn: shader cache /tmp/shader-nup-1/spirv: 12137 records",
    ]
    for i, count in enumerate([110625] + [1]*6):
        lines.append(f"loader: registered lifted module test{i} (index {i}): {count} of {count} functions,")
    if cold:
        lines.append("overlay_ps5: LIVE FRAME #2")
    lines += ["nvn.replay: first frame with 16+ draws",
              "nvn.dlss: network 2: first evaluation, taau: colour RGB 2560x1440 region 0,0 -> output RGBA 3840x2160"]
    return "\n".join(f"[ {i}.100000 I t1 test] {line}" for i, line in enumerate(lines))


class Report(unittest.TestCase):
    def test_compare(self):
        cold, warm = map(decode, (boot(True), boot(False)))
        self.assertEqual(cold["cpu"], .601)
        self.assertEqual(cold["hits"], 0)
        self.assertEqual(warm["hits"], 104)
        self.assertEqual((cold["first"], warm["first"]), (19.1, 18.1))
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            compare(cold, warm)
        self.assertIn("节省 1.000 秒", output.getvalue())

    def test_overlapping(self):
        lines = boot(True).splitlines()
        a, b = [line.split("] ", 1) for line in lines[5:7]]
        lines[5:7] = [a[0] + "] " + b[1], b[0] + "] " + a[1]]
        self.assertEqual(decode("\n".join(lines)), decode(boot(True)))

    def test_reject_partial(self):
        log = boot(True)
        for a, b in [("hits=0", "hits=1"), ("repaired=0", "repaired=1"), ("compiled=12137", "compiled=0"),
                     ("pending=10", "pending=9"), ("steps=7", "steps=2")]:
            with self.subTest(a=a), self.assertRaises(ValueError):
                compare(decode(log.replace(a, b)), decode(boot(False)))
        with self.assertRaises(ValueError):
            compare(decode(boot(False)), decode(log))

    def test_invalid_or_incomplete(self):
        log = boot(True)
        for a, b in [("NUP direct", "other"), ("index 3", "index 4"), ("110625 of", "110620 of"),
                     ("failures=0", "failures=1"), ("cancelled=0", "cancelled=1"), ("ready=1", "ready=0"),
                     ("elapsed_ms=4000", "elapsed_ms=7"), ("19.100000", "1.100000")]:
            with self.subTest(a=a), self.assertRaises(ValueError):
                decode(log.replace(a, b))
        for bad in (log.rsplit("\n", 1)[0], log + "\n" + log, "", log.split("\n", 1)[1]):
            with self.assertRaises(ValueError):
                decode(bad)

    def test_optional_observations(self):
        log = boot(True)
        self.assertNotIn("heap", decode(log)["observations"])
        extra = [
            "program: heap trim visited=8 released=3 before_mib=1700 after_mib=1100 time_ms=4.15",
            "nvn.pool: host heap mapped_mib=1300 peak_mib=2000 segments=70 arenas=8 libc_fallbacks=1",
            "nvn.pool: RADV driver_kib=100 available_range_mib=85",
            "nvn.pool: RADV driver_kib=90 available_range_mib=170",
            "ps5_gpu: GPU HANG CHECKPOINT REPORT: last_frame=3 stage=record timeouts=0 result=0",
            "watchdog: FREEZE",
            "hitch: frame 3 took 91.2 ms (pipeline creation 22.3)",
            "hitch: frame 5 took 90.1 ms (pipeline creation 49.2)",
        ]
        cold = decode(log + "".join(f"\n[ {i+20}.110 I test] {line}" for i, line in enumerate(extra)))
        info = cold["observations"]
        self.assertEqual(info["end"], 27.11)
        self.assertEqual((info["gpu_alerts"], info["freezes"]), (1, 1))
        self.assertEqual(info["heap"], (1300, 2000, 1))
        self.assertEqual(info["range_min"], 85)
        self.assertEqual(info["trim"], (8, 3, 1700, 1100, 4.15))
        self.assertEqual((info["frame"], info["hitch_ms"], info["pipeline_ms"]), (3, 91.2, 22.3))
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            compare(cold, decode(boot(False)))
        self.assertIn("收缩 3/8", output.getvalue())
        self.assertIn("22.3 毫秒", output.getvalue())
        self.assertEqual(output.getvalue().count("主机堆映射"), 1)
        bigger = decode(log + "\n[ 21.0 W test] hitch: frame 12 took 1000 ms")
        self.assertIsNone(bigger["observations"]["pipeline_ms"])

    def test_pipeline_progress(self):
        extra = [
            "nvn.prewarm: prewarm so far: 0 recorded, 12 loaded, 12 queued (0 moved ahead), "
            "4 built ahead (0 failed), 1 taken by draws (0 waited 0.0 ms)",
            "nvn.prewarm: prewarm so far: 1 recorded, 12 loaded, 12 queued (3 moved ahead), "
            "11 built ahead (1 failed), 9 taken by draws (0 waited 0.0 ms)",
            "nvn.gpl: libraries so far: 3 pipelines linked (0.1 ms in all), "
            "parts built ahead 8 (15 ms on workers), at the draw 2 (0.1 ms), ready 9, 2 link failures",
            "hitch: frame 3 took 700 ms (pipeline creation 490.2)",
            "hitch: frame 10 took 900 ms",
            "hitch: frame 11 took 70 ms (pipeline creation 67.4)",
        ]
        cold = decode(boot(True) + "".join(f"\n[ {i+20}.110 I test] {line}" for i, line in enumerate(extra)))
        info = cold["observations"]
        self.assertEqual(info["warm"], (12, 12, 11, 1, 9))
        self.assertEqual(info["parts"], (3, 8, 2))
        self.assertEqual((info["creation_frame"], info["creation_elapsed"], info["creation_max"]), (3, 700, 490.2))
        self.assertEqual((info["frame"], info["pipeline_ms"]), (10, None))
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            compare(cold, decode(boot(False)))
        self.assertEqual(output.getvalue().count("提前构建"), 2)
        self.assertIn("其中管线创建 490.2 毫秒", output.getvalue())

    def test_cover(self):
        cold = decode(boot(True))
        self.assertNotIn("cover", cold["observations"])
        line = "\n[ 32.1 I test] package: loader cover bytes=8294548 uploaded=1 plan_us=35491 upload_us=6252"
        released = "\n[ 33.2 I test] overlay_ps5: released loading cover"
        for log, expected in ((line, "未见回收记录"), (line + released, "已回收"),
                              (line.replace("uploaded=1", "uploaded=0"), "封面上传失败"),
                              (line.replace("uploaded=1", "uploaded=0").replace("8294548", "0"), "使用云海。")):
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                compare(cold, decode(boot(False) + log))
            self.assertIn(expected, out.getvalue())
            self.assertIn("35.491 毫秒", out.getvalue())
            self.assertIn("6.252 毫秒", out.getvalue())

    def test_first_cover(self):
        image = "\n[ 1.24 I test] package: loader cover bytes=8294548 uploaded=1 plan_us=14 upload_us=51"
        ready = "\n[ 1.25 I test] package: loader artwork ready elapsed_ms=1204"
        cold = decode(boot(True) + image + ready)
        warm = decode(boot(False) + image)
        self.assertEqual(cold["observations"]["artwork_ms"], 1204)
        self.assertNotIn("artwork_ms", warm["observations"])
        self.assertNotIn("artwork_ms", decode(boot(True) + ready)["observations"])
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            compare(cold, warm)
        self.assertEqual(out.getvalue().count("当次生成的封面在准备开始后 1.204 秒可用"), 1)

    def test_fade(self):
        cold = decode(boot(True))
        self.assertNotIn("fade", cold["observations"])
        for black, label in ((0, "未确认黑帧"), (1, "已提交黑帧")):
            msg = f"\n[ 32.1 I test] package: handoff fade frames=20 black={black} elapsed_us=320193"
            warm = decode(boot(False) + msg)
            self.assertEqual(warm["observations"]["fade"], (20, black, 320193))
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                compare(cold, warm)
            self.assertIn(f"淡出 20 帧，320.193 毫秒，{label}", out.getvalue())

    def test_forecast(self):
        cold = boot(True).replace("pending=10 reused=0", "pending=0 reused=10")
        cold += "\n[ 21.1 I x] package: shader parts finished=1 saved=1 cancelled=0 failed=0 elapsed_ms=120"
        cold += "\n[ 21.2 I x] package: pipeline forecast done=12/12 failed=0 elapsed_ms=160"
        cold += "\n[ 21.3 I x] package: pipeline boot built=3 failed=0 jobs=3 background=0 elapsed_ms=3"
        warm = boot(False).replace("steps=2", "steps=3")
        warm += "\n[ 21.1 I x] package: shader parts reuse=1 bytes=1024"
        warm += "\n[ 21.2 I x] package: pipeline forecast reuse=1 built=12"
        warm += "\n[ 21.3 I x] package: pipeline boot cold=0 jobs=3"
        warm += "\n[ 21.4 I x] nvn.prewarm: coverage scene=1 kind=2 first=3 exact=1 ready=1 predicted=1 new=1"
        with contextlib.redirect_stdout(io.StringIO()):
            compare(decode(cold), decode(warm))
        with self.assertRaises(ValueError):
            compare(decode(cold), decode(warm.replace("built=12", "built=11")))
        with self.assertRaises(ValueError):
            decode(warm.replace("new=1", "new=2"))

    def test_incomparable(self):
        for a, b in [("2560", "1280"), ("3840", "1920"), ("taau", "fsr"), ("nup-1", "nup-2")]:
            with self.subTest(a=a), self.assertRaises(ValueError):
                compare(decode(boot(True)), decode(boot(False).replace(a, b)))


if __name__ == "__main__":
    unittest.main()
