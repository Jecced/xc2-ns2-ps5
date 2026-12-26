# SPDX-License-Identifier: GPL-3.0-or-later
"""匀速与交替转动、跨越 ±180°、丢帧及不完整回读。"""
from pathlib import Path
import math
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from turn_report import HEADER, ROW, measure, samples


def sequence(angles):
    chunks = []
    for i, angle in enumerate(angles):
        vp = [0.] * 16
        vp[3], vp[11] = math.sin(math.radians(angle)), math.cos(math.radians(angle))
        chunks.append(ROW.pack(i, 100+i*16683, 200+i*16683, 32767, -1, 3, 0, .0167, *vp, 0))
    return HEADER.pack(0x314e5254, 1, ROW.size, len(chunks), 384, 216, 44, 0, 0, 0) + b"".join(chunks)


with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp) / "turn.bin"
    path.write_bytes(sequence([-179, -180.5, -182, -183.5, -185]))
    n, gen, avg, sd, delta = measure(samples(path), 0, 1e6)
    assert (n, gen) == (4, 0) and abs(avg-1.5) < 1e-5 and sd < 1e-5 and delta < 1e-5
    path.write_bytes(sequence([0, -2, -3, -5, -6]))
    rows = samples(path)
    n, gen, avg, sd, delta = measure(rows, 0, 1e6)
    assert (n, gen) == (4, 0) and abs(avg-1.5) < 1e-5 and abs(sd-.5) < 1e-5 and abs(delta-1) < 1e-5
    for invalid in [rows[:2] + rows[3:], rows[:2] + [(*rows[2][:5], 11, *rows[2][6:])] + rows[3:]]:
        try:
            measure(invalid, 0, 1e6)
        except ValueError:
            pass
        else:
            raise AssertionError("不可跨越中断计算步幅差")
    data = path.read_bytes()
    for broken in (data[:12], data[:-1], data+b"0"):
        path.write_bytes(broken)
        try:
            samples(path)
        except ValueError:
            pass
        else:
            raise AssertionError("截断或多余数据未拒绝")
print("镜头跨角、交替转动、断点和采样边界检查通过")
