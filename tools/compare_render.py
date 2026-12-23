"""对比开机后同一时间段的 XC2 标题场景。每个参数是一次独立的启动日志。"""
from pathlib import Path
import re
import statistics
import sys


def measure(log):
    rows = []
    for line in log.splitlines():
        match = re.match(r"^\[\s*([0-9.]+) .*?\] xc2\.perf: (.*)", line)
        if match:
            t = float(match[1])
            if 25 <= t < 55:
                rows.append((t, dict(pair.split("=", 1) for pair in match[2].split())))
    if len(rows) < 27 or rows[0][0] > 26.5 or rows[-1][0] < 53.5:
        raise ValueError("缺少第 25 至 55 秒的完整采样")
    if any(not 0.9 <= b[0]-a[0] <= 1.5 for a, b in zip(rows, rows[1:])):
        raise ValueError("重复启动、漏采或长停顿，需单独核对")
    size = rows[0][1]["render"]
    if size not in ("2560x1440", "3200x1800", "3840x2160"):
        raise ValueError("未识别内部尺寸")
    if not re.search(r"rt_rebuild #\d+ render=" + size + r"\b", log):
        raise ValueError("无对应的场景渲染目标")
    for _, row in rows:
        if row["render"] != size or row["out"] != "3840x2160":
            raise ValueError("渲染或输出尺寸发生变化")
        if row["mode"] != "0" or float(row["gen"]) != 0:
            raise ValueError("帧生成未关闭")
    def values(key):
        return [float(row[key]) for _, row in rows]
    real = values("real")
    return (f"{size}  样本 {len(rows)}  真实均值 {statistics.mean(real):.2f} FPS  "
            f"逐秒范围 {min(real):.2f}–{max(real):.2f}  "
            f"重复均值 {statistics.mean(values('rep')):.2f}  "
            f"输出均值 {statistics.mean(values('total')):.2f}  "
            f"滚动 P95 中位数 {statistics.median(values('p95_us')) / 1000:.2f} ms")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit("用法：python tools/compare_render.py 启动日志 [更多启动日志]")
    for path in sys.argv[1:]:
        print(measure(Path(path).read_text(encoding="utf-8", errors="replace")))
