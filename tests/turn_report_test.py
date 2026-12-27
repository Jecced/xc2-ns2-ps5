# SPDX-License-Identifier: GPL-3.0-or-later
"""匀速与交替转动、跨越 ±180°、丢帧及不完整回读。"""
from pathlib import Path
import math
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from turn_report import HEADER, ROW, measure, paired_steps, per_output, samples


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
    assert not any(paired_steps(rows, 0, 1e6).values())

    def tagged(row, span, sent, detail=0):
        return (*row[:5], row[5] | (4 if sent else 0), *row[6:-1], span | detail)

    # 模拟补帧图像短缺时，将一次长步漏补和下一次短步多补分别计数。
    pair = [tagged(rows[0], 2, False, 4 | (750 << 8)), tagged(rows[1], 1, True),
            tagged(rows[2], 2, True), tagged(rows[3], 2, False, 8), tagged(rows[4], 1, False)]
    assert paired_steps(pair, 0, 1e6) == dict(single=2, pairs=3, missed=2, extra=1, late=1,
                                            no_image=1, busy=1, reset=0, max_wait_us=750)
    assert paired_steps(pair, rows[1][1], 1e6)["late"] == 0
    assert paired_steps([pair[0], tagged(rows[2], 1, True)], 0, 1e6)["late"] == 0
    assert not paired_steps([tagged(rows[0], 2, True), tagged(rows[1], 1, False)], 0, 1e6)["late"]
    matched = [tagged(r, 2 if i%2 else 1, bool(i%2)) for i, r in enumerate(rows)]
    assert all(abs(v-1) < 1e-5 for v in per_output(matched, 0, 1e6))
    # 相同的转角和补帧总数，只要后移一帧，分摊后的最小和最大角度都会错误。
    low, *_, high = per_output(pair, 0, 1e6)
    assert abs(low-.5) < 1e-5 and abs(high-2) < 1e-5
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
