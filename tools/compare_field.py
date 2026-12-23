"""按游戏启动时间对齐实机场景与镜头日志，排除标题画面和跨次启动的样本。"""
import argparse
from pathlib import Path
import re
from statistics import mean, median


def fields(line):
    return dict(re.findall(r"(\w+)=([^ ]+)", line))


def measure(boot, performance, mode=2):
    samples = []
    for line in boot.splitlines():
        match = re.match(r"^\[\s*([0-9.]+) .*?\] xc2\.perf: (.*)", line)
        if match and 30 <= float(match[1]) < 65:
            samples.append((float(match[1]), fields(match[2])))
    if len(samples) < 33 or any(not 0.9 < b[0] - a[0] < 1.5 for a, b in zip(samples, samples[1:])):
        raise ValueError("需要单次启动日志，30 至 65 秒连续采样")
    rows = [fields(line) for line in performance.splitlines() if "cam_turn=" in line]
    # 详细日志的时间从系统启动算起。先按 P95 和帧率找锚点，再要求全部窗口一致。
    def matches(a, b):
        return (all(a[k] == b[k] for k in ("p95_us", "render", "out", "mode")) and
                all(abs(float(a[k])-float(b[k])) < 0.061 for k in ("real", "gen", "total", "rep")))

    anchors = []
    for sec, sample in samples:
        times = [float(row["t"]) for row in rows if matches(sample, row)]
        if len(times) == 1:
            anchors.append(times[0]-sec)
    if len(anchors) < 8:
        raise ValueError("无法可靠匹配两份日志")
    offset = median(anchors)
    result = []
    for label, start, end in (("静止", 35, 48), ("转动", 50, 63)):
        values, details = [], []
        for sec, sample in samples:
            if not start <= sec < end:
                continue
            row, = [r for r in rows if abs(float(r["t"])-offset-sec) < 0.04 and matches(sample, r)]
            valid, turns = int(row["cam_valid"]), int(row["cam_turn"])
            if valid < 20 or (start == 35 and turns) or (start == 50 and turns < valid * .9):
                raise ValueError(f"{sec} 秒镜头与预设动作不符")
            if sample["render"] != "2560x1440" or sample["out"] != "3840x2160" or sample["mode"] != str(mode):
                raise ValueError(f"对照需要 1440p 内部渲染、4K 输出和帧生成模式 {mode}")
            if mode==0 and (float(sample["gen"]) or float(sample["rep"])):
                raise ValueError("纯实帧对照中出现生成或重复帧")
            values.append(sample)
            details.append(row)
        if len(values) < 12:
            raise ValueError("取样窗口不完整")
        result.append(dict(scene=label, n=len(values),
                           **{key: mean(float(v[key]) for v in values)
                              for key in ("real", "gen", "rep", "total", "p95_us")},
                           replay=mean(float(v["replay"]) for v in details),
                           max_gap=max(int(v["cam_max_us"]) for v in details),
                           holds=sum(int(v["cam_hold"]) for v in details)))
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("boot", type=Path)
    parser.add_argument("performance", type=Path)
    parser.add_argument("--mode", type=int, choices=[0,1,2], default=2)
    args = parser.parse_args()
    for result in measure(args.boot.read_text(encoding="utf-8"), args.performance.read_text(encoding="utf-8"),args.mode):
        print(("{scene} {n} 个窗口，真实 {real:.2f}，生成 {gen:.2f}，重复 {rep:.2f}，输出 {total:.2f} FPS，"
               "滚动 P95 均值 {p95_us:.0f} µs，CPU 回放 {replay:.2f} ms，"
               "镜头最大间隔 {max_gap} µs，停更 {holds} 帧").format(**result))
