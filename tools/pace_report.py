#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""分析一次对照测试的连续真实帧。所有耗时单位为微秒，时间窗口为秒。"""
import argparse
import math
import re
import statistics as st
from pathlib import Path


def decode(log):
    headers = re.findall(r"\[\s*([\d.]+) [^\n]*?xc2\.trace: end_us=(\d+) count=(\d+)", log)
    if len(headers) != 1:
        raise ValueError("需要一次完整的 pace_trace 采样")
    end, elapsed, count = headers[0]
    origin = float(end) - int(elapsed) / 1e6
    data = [tuple(map(int, line.split())) for line in re.findall(r"xc2\.frame: ([^\n]+)", log)]
    if len(data) != int(count) or any(len(row) != 14 or row[2] <= 0 for row in data):
        raise ValueError("帧记录缺失或格式错误")
    if any(b[0] <= a[0] or b[1] <= a[1] for a, b in zip(data, data[1:])):
        raise ValueError("帧号或时间不递增")
    return origin, data


def correlation(rows, lag):
    # 过滤切场或重复帧产生的断点，恒定帧间隔没有相关系数。
    pairs = [(a[2], b[2]) for a, b in zip(rows, rows[lag:]) if b[0]-a[0] == lag]
    if len(pairs) < 30:
        return None
    a, b = zip(*pairs)
    if min(a) == max(a) or min(b) == max(b):
        return None
    return round(st.correlation(a, b), 3)


def periodic(rows):
    # 与引擎分组保持一致，重合帧单列，缺失帧不改变后续相位。
    groups = [[] for _ in range(4)]
    for row in rows:
        frame = row[0]
        groups[int(frame % 31 == 0) + 2 * int(frame % 60 == 0)].append(row[2])
    return [(len(v), sum(t > 18000 for t in v), st.median(v) if v else None) for v in groups]


def report(log, start, stop):
    origin, data = decode(log)
    rows = [r for r in data if start <= origin+(r[1]-r[2])/1e6 and origin+r[1]/1e6 < stop]
    if not rows:
        raise ValueError("窗口内没有完整帧")
    dt = sorted(r[2] for r in rows)
    n = len(dt)
    print(f"{start:g}–{stop:g} s  帧数 {n}  间断 {sum(b[0]!=a[0]+1 for a,b in zip(rows, rows[1:]))}")
    print(f"真实提交 FPS {1e6/st.mean(dt):.2f}  1% Low {1e6/st.mean(dt[-math.ceil(n/100):]):.2f}"
          f"  P99 {dt[math.ceil(.99*n)-1]}  最大 {dt[-1]}")
    print("滞后 1–8 帧相关系数", [correlation(rows, k) for k in range(1, 9)])
    for label, (count, slow, median) in zip(("普通", "31", "60", "重合"), periodic(rows)):
        if count:
            print("周期组", label, "帧数", count, "超过 18ms", slow, "中位数", median)
    for i, label in enumerate(("游戏缓冲", "渲染槽", "交换链图像"), 3):
        for slot in sorted(set(r[i] for r in rows)):
            part = [r for r in rows if r[i] == slot]
            print(label, slot, "帧数", len(part), "中位数", st.median(r[2] for r in part),
                  "超过 18ms", sum(r[2] > 18000 for r in part))
    print("最慢帧  秒  帧号  间隔  游戏缓冲等待  围栏  取图  队列锁  提交  插帧段  送显  上传")
    for row in sorted(rows, key=lambda x: -x[2])[:8]:
        print(f"{origin+row[1]/1e6:.4f}", row[0], row[2], row[6] if row[3]>=0 else "-", *row[7:])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("start", type=float)
    parser.add_argument("stop", type=float)
    args = parser.parse_args()
    report(args.log.read_text(encoding="utf-8"), args.start, args.stop)
