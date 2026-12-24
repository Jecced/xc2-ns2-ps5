# SPDX-License-Identifier: GPL-3.0-or-later
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from pace_report import decode, correlation, periodic


def sample(deltas):
    t = 0
    lines = []
    for i, delta in enumerate(deltas):
        t += delta
        lines.append(f"xc2.frame: {i} {t} {delta} 1 1 1 1 1 1 1 1 1 1 1")
    return f"[ {5+t/1e6:.6f} I t1 render] xc2.trace: end_us={t} count={len(lines)}\n" + "\n".join(lines)


log = sample([14000, 20000]*100)
origin, rows = decode(log)
assert abs(origin-5) < 1e-6
assert correlation(rows, 1) == -1 and correlation(rows, 2) == 1
assert correlation(rows[::2], 1) is None
assert periodic([(1,0,18000),(31,0,19000),(60,0,16667),(93,0,18001),(1860,0,20000)]) == [
    (1,0,18000), (2,2,18500.5), (1,0,16667), (1,1,20000)]
assert periodic([]) == [(0,0,None)]*4
assert correlation(decode(sample([16667]*100))[1], 2) is None
assert abs(correlation(decode(sample([16667]*50+[100000]+[16667]*49))[1], 2)) < .1
try:
    decode(log.rsplit("\n", 1)[0])
except ValueError:
    pass
else:
    raise AssertionError("截断日志必须拒绝")
print("周期、缺帧、恒定间隔、孤立尖峰与截断检查通过")
