#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""对照匀速水平转动时的镜头、主线程帧边界和主机换帧。只读元数据，不导出画面。"""
import argparse
import math
from pathlib import Path
import statistics
import struct

HEADER = struct.Struct("<10I")
ROW = struct.Struct("<3Q2i2If16fI")
FLIP = struct.Struct("<3Q")


def samples(path):
    with path.open("rb") as f:
        header = f.read(HEADER.size)
        if len(header) != HEADER.size:
            raise ValueError("缺少采样头")
        magic, version, size, count, w, h, _, images, ready, _ = HEADER.unpack(header)
        if ((magic, version, size) != (0x314e5254, 1, ROW.size) or not 1 <= count <= 5400 or
                (w, h) != (384, 216) or not 0 <= images == ready <= 180 or
                path.stat().st_size != HEADER.size + count * size + w * h * 4 * images):
            raise ValueError("采样版本、数量或长度不符")
        rows = list(ROW.iter_unpack(f.read(size * count)))
    if len(rows) != count or any(b[0] <= a[0] or b[1] <= a[1] for a, b in zip(rows, rows[1:])):
        raise ValueError("帧号或时钟不递增")
    return rows


def yaw(row):
    # 投影矩阵最后一行不受水平视野角和抖动采样影响。接近竖直时方位角无定义。
    x, z = row[8+3], row[8+11]
    if (row[5] & 11) != 3 or not math.isfinite(x+z) or math.hypot(x, z) < 1e-5:
        return None
    return math.degrees(math.atan2(x, z))


def turn_steps(rows, lo, hi):
    for a, b in zip(rows, rows[1:]):
        if not (lo <= a[1] < b[1] < hi and a[0]+1 == b[0] and a[3] == b[3] and abs(b[3]) >= 30000):
            continue
        x, y = yaw(a), yaw(b)
        if x is None or y is None:
            continue
        yield b[0], math.remainder(x-y, 360), bool(b[5] & 4)


def measure(rows, lo, hi):
    data = {}
    generated = 0
    for frame, angle, sent in turn_steps(rows, lo, hi):
        data[frame] = angle
        generated += sent
    diffs = [abs(v-data[i-1]) for i, v in data.items() if i-1 in data]
    if not diffs:
        raise ValueError("窗口内没有连续的满幅水平转动")
    return len(data), generated, statistics.mean(data.values()), statistics.pstdev(data.values()), statistics.mean(diffs)


def per_output(rows, lo, hi):
    """按实际提交张数分摊两次真实视图间的转角。不能据此推断插帧图像的光流质量。"""
    angles = sorted(abs(angle)/(1+sent) for _, angle, sent in turn_steps(rows, lo, hi))
    if not angles:
        raise ValueError("缺少连续的转动样本")
    return tuple(angles[round((len(angles)-1)*q)] for q in (0, .05, .5, .95, 1))


def paired_steps(rows, lo, hi):
    """逐次核对提交时的计划和结果。旧采样无计划位，不能用实际转角倒推提交意图。"""
    pairs = missed = extra = late = no_image = busy = reset = single = 0
    missed_frame = None
    waits = []
    for r in rows:
        detail = r[-1]
        span = detail & 3
        if not (lo <= r[1] < hi and span in (1, 2) and yaw(r) is not None):
            missed_frame = None
            continue
        generated = bool(r[5] & 4)
        if span == 2:
            pairs += 1
            missed += not generated
            no_image += bool(detail & 4)
            busy += bool(detail & 8)
            reset += bool(detail & 16)
            waits.append(detail >> 8)
        else:
            single += 1
            extra += generated
            late += generated and missed_frame == r[0]-1
        missed_frame = r[0] if span == 2 and not generated else None
    return dict(single=single, pairs=pairs, missed=missed, extra=extra, late=late,
                no_image=no_image, busy=busy, reset=reset, max_wait_us=max(waits, default=0))


def times(path, layout):
    data = path.read_bytes()
    if not data or len(data) % layout.size:
        raise ValueError(f"{path.name} 没有完整数据")
    return list(layout.iter_unpack(data))


def report(directory, start, stop):
    lo, hi = start * 1e6, stop * 1e6
    rows = samples(directory / "turn.bin")
    n, gen, avg, sd, delta = measure(rows, lo, hi)
    print(f"连续转角 {n} 次，伴随生成帧 {gen} 次。每步均值 {avg:.4f}°，标准差 {sd:.4f}°，相邻步幅平均差 {delta:.4f}°")
    print("按实际提交数折算的绝对转角（最小、P5、中位、P95、最大）",
          " ".join(f"{angle:.4f}°" for angle in per_output(rows, lo, hi)))
    p = paired_steps(rows, lo, hi)
    if p["single"] or p["pairs"]:
        print("计划补帧 {pairs}，漏补 {missed}，多补 {extra}，其中错后一帧 {late}。"
              "无图 {no_image}，队列忙 {busy}，历史重置 {reset}，最长取图 {max_wait_us} 微秒".format(**p))
    for kind, title in ((1, "主线程到达"), (2, "主线程放行")):
        marks = [v >> 3 for v, in times(directory / "turn.cpu", struct.Struct("<I"))
                 if (v & 7) == kind and lo <= (v >> 3) < hi]
        if len(marks) >= 2:
            dt = [(b-a)*0.001 for a, b in zip(marks, marks[1:])]
            print(f"{title}间隔 {statistics.mean(dt):.3f} ms，标准差 {statistics.pstdev(dt):.3f} ms")
    flips = [v for us, v, _ in times(directory / "turn.flip", FLIP) if lo <= us < hi]
    if len(flips) >= 2:
        print(f"垂直同步采样 {len(flips)} 次，相邻计数差不为一 {sum(b != a+1 for a, b in zip(flips, flips[1:]))} 次")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--start", type=float, default=44.5)
    parser.add_argument("--stop", type=float, default=60.)
    args = parser.parse_args()
    report(args.directory, args.start, args.stop)
