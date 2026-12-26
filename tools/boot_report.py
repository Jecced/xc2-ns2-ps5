#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""对照 PS5 独立版两次启动日志，区分加载页、七模块准备和首次 3D 合成。"""
import argparse
import re
from pathlib import Path


def observations(events):
    """附带当前日志覆盖范围内的现象，缺失采样时不补零。"""
    info = dict(end=max(t for t, _ in events), gpu_alerts=0, freezes=0)
    for _, line in events:
        cover = re.match(r"package: loader cover bytes=(\d+) uploaded=([01]) plan_us=(\d+) upload_us=(\d+)\b", line)
        if cover:
            info["cover"] = tuple(map(int, cover.groups()))
        fresh = re.match(r"package: loader artwork ready elapsed_ms=(\d+)\b", line)
        if fresh and info.get("cover", (0, 0))[1]:
            info["artwork_ms"] = int(fresh[1])
        if line.endswith(": released loading cover") and "cover" in info:
            info["cover_released"] = True
        fade = re.match(r"package: handoff fade frames=(\d+) black=([01]) elapsed_us=(\d+)\b", line)
        if fade:
            info["fade"] = tuple(map(int, fade.groups()))
        if line.startswith("ps5_gpu: GPU HANG CHECKPOINT REPORT"):
            info["gpu_alerts"] += 1
        if line.startswith("watchdog: FREEZE"):
            info["freezes"] += 1
        trim = re.match(r"program: heap trim visited=(\d+) released=(\d+) before_mib=(\d+) "
                        r"after_mib=(\d+) time_ms=(\d+(?:\.\d+)?)\b", line)
        if trim:
            info["trim"] = (*map(int, trim.groups()[:4]), float(trim[5]))
        heap = re.match(r"nvn\.pool: host heap mapped_mib=(\d+) peak_mib=(\d+) .*libc_fallbacks=(\d+)\b", line)
        if heap:
            info["heap"] = tuple(map(int, heap.groups()))
        space = re.match(r"nvn\.pool: RADV .*available_range_mib=(\d+)\b", line)
        if space:
            available = int(space[1])
            info["range_min"] = min(available, info.get("range_min", available))
        # 日志反复输出累计值，只读末次快照。管线部件与完整管线分别计数。
        warm = re.match(r"nvn\.prewarm: prewarm so far: \d+ recorded, (\d+) loaded, "
                        r"(\d+) queued .*?(\d+) built ahead \((\d+) failed\), (\d+) taken by draws\b", line)
        if warm:
            info["warm"] = tuple(map(int, warm.groups()))
        parts = re.match(r"nvn\.gpl: libraries so far: (\d+) pipelines linked .*?"
                         r"parts built ahead (\d+) .*?(\d+) link failures\b", line)
        if parts:
            info["parts"] = tuple(map(int, parts.groups()))
        hitch = re.match(r"hitch: frame (\d+) took (\d+(?:\.\d+)?) ms\b", line)
        if hitch:
            frame, elapsed = int(hitch[1]), float(hitch[2])
            creation = re.search(r"\bpipeline creation (\d+(?:\.\d+)?)\b", line)
            ms = float(creation[1]) if creation else None
            if elapsed > info.get("hitch_ms", -1):
                info.update(frame=frame, hitch_ms=elapsed, pipeline_ms=ms)
            if ms is not None and ms > info.get("creation_max", 0):
                info.update(creation_frame=frame, creation_max=ms, creation_elapsed=elapsed)
    return info


def decode(text):
    """以引擎日志的秒数为准。多次启动、内容截断或不完整登记不能当作成功。"""
    events = [(float(m[1]), m[2]) for line in text.splitlines()
              if (m := re.match(r"^\[\s*(\d+\.\d+)\s+[^\]]+\] (.+)$", line))]

    def match(pattern):
        return [(t, m) for t, msg in events if (m := re.match(pattern, msg))]

    def one(pattern, label):
        rows = match(pattern)
        if len(rows) != 1:
            raise ValueError(f"{label}应有一条记录，实际 {len(rows)} 条")
        return rows[0]

    start, _ = one(r"runtime: nxrt starting\b", "启动")
    mount, _ = one(r"package: NUP direct: .*no directory fallback", "原包直读")
    plan, indexes = one(r"package: index plan pending=(\d+) reused=(\d+) ", "索引计划")
    begin, steps = one(r"package: setup begin steps=(\d+) ", "初始化")
    cpu, objects = one(
        r"program: functions=110631 resume=742 image=[1-9]\d* hits=(\d+)/104 direct=([01]) "
        r"repaired=([01]) read_ms=(\d+) prepare_ms=(\d+) link_ms=(\d+) bind_ms=(\d+)\b", "七模块转换")
    gpu, shaders = one(r"program: shaders ready=1 reuse=([01]) compiled=(\d+) time_ms=(\d+)\b", "着色器")
    finish, setup = one(
        r"package: setup finish failures=0 cancelled=0 .* painted=[1-9]\d* elapsed_ms=(\d+)\b", "加载页完成")
    ready, _ = one(r"package: native modules=7 shader directory ready", "原包程序就绪")
    library, folder = one(r"nvn: shader cache .*/(shader-nup-\d+)/spirv: 12137 records\b", "运行时着色器")
    modules = match(r"loader: registered lifted module (\w+) \(index (\d+)\): (\d+) of (\d+) functions,")
    if (len(modules) != 7 or len({m[1] for _, m in modules}) != 7
            or {int(m[2]) for _, m in modules} != set(range(7))
            or any(m[3] != m[4] for _, m in modules)
            or sum(int(m[3]) for _, m in modules) != 110631):
        raise ValueError("七模块登记记录不完整")
    draws, _ = one(r"nvn\.replay: first frame with 16\+ draws\b", "游戏绘制")
    first, image = one(
        r"nvn\.dlss: .*first evaluation, (.+?): colour \S+ (\d+x\d+) .*? -> output \S+ (\d+x\d+)\b", "首次 3D 合成")
    times = [start, mount, plan, begin, min(cpu, gpu), max(cpu, gpu), finish, ready, library,
             *(t for t, _ in modules), draws, first]
    if times != sorted(times) or abs(finish-begin-int(setup[1])/1000) > .05:
        raise ValueError("时间戳或阶段耗时不一致")
    pending, reused = map(int, indexes.groups())
    hits, direct, repaired, read, prepare, link, bind = map(int, objects.groups())
    reuse, compiled, shader_ms = map(int, shaders.groups())
    tag = "部分复用"
    if not repaired:
        if (hits, direct, reuse, compiled, pending, reused, int(steps[1])) == (0, 0, 0, 12137, 10, 0, 7):
            tag = "全新生成"
        elif (hits, direct, reuse, compiled, pending, reused, int(steps[1])) == (104, 1, 1, 0, 0, 10, 2):
            tag = "完整复用"
    return dict(tag=tag, inputs=(folder[1], *image.groups()), hits=hits, compiled=compiled,
                cpu=(read+prepare+link+bind)/1000, shaders=shader_ms/1000, setup=int(setup[1])/1000,
                draws=draws, first=first, observations=observations(events))


def compare(cold, warm):
    if cold["tag"] != "全新生成" or warm["tag"] != "完整复用":
        raise ValueError(f'要求依次提供全新和复用日志，当前为 {cold["tag"]}、{warm["tag"]}')
    if cold["inputs"] != warm["inputs"]:
        raise ValueError("两次着色器目录版本、合成模式或分辨率不同")
    print("计时起点为引擎日志零点。单位为秒，不含系统启动应用、读档与后续游玩。")
    print("程序与着色器可能并行。初始化总计按加载页实际耗时统计。")
    print("  ".join(cold["inputs"][1:]))
    print("阶段          首次       复用")
    for key, name in (("cpu", "程序准备"), ("shaders", "着色器  "), ("setup", "初始化总计"),
                      ("draws", "游戏绘制"), ("first", "首次合成")):
        print(f'{name}  {cold[key]:9.3f}  {warm[key]:9.3f}')
    print(f'首次合成节省 {cold["first"]-warm["first"]:.3f} 秒')

    print("以下统计各自日志中的告警与采样，覆盖时长可能不同。GPU 告警须结合错误码与后续帧判断。")
    for session in (cold, warm):
        info = session["observations"]
        print(f'{session["tag"]}，日志截至 {info["end"]:.2f} 秒，'
              f'GPU 告警 {info["gpu_alerts"]} 次，卡死告警 {info["freezes"]} 次')
        if "cover" in info:
            size, uploaded, plan, upload = info["cover"]
            state = ("封面" if uploaded else "云海（封面上传失败）" if size else "云海")
            if uploaded:
                state += "，已回收" if info.get("cover_released") else "，未见回收记录"
            print(f"  加载页使用{state}。启动计划含缓存校验 {plan/1000:.3f} 毫秒，上传阶段 {upload/1000:.3f} 毫秒")
        if "artwork_ms" in info:
            print(f'  当次生成的封面在准备开始后 {info["artwork_ms"]/1000:.3f} 秒可用')
        if "fade" in info:
            frames, black, us = info["fade"]
            end = "已提交黑帧" if black else "未确认黑帧"
            print(f"  加载页淡出 {frames} 帧，{us/1000:.3f} 毫秒，{end}")
        if "trim" in info:
            visited, released, before, after, ms = info["trim"]
            print(f"  编译后收缩 {released}/{visited} 个堆，映射 {before} → {after} MiB，耗时 {ms:.2f} 毫秒")
        if "heap" in info:
            mapped, peak, fallback = info["heap"]
            print(f"  末次主机堆映射 {mapped} MiB，峰值 {peak} MiB，libc 回退 {fallback} 次")
        if "range_min" in info:
            print(f'  最小可用连续区间读数 {info["range_min"]} MiB，不代表全部剩余内存')
        if "warm" in info:
            loaded, queued, built, failed, taken = info["warm"]
            print(f"  完整管线读取 {loaded}，排队 {queued}，提前构建 {built}，失败 {failed}，绘制取用 {taken}")
        if "parts" in info:
            linked, built, failed = info["parts"]
            print(f"  提前构建 {built} 个管线部件，快速链接 {linked} 条管线，链接失败 {failed}")
        if "hitch_ms" in info:
            extra = "" if info["pipeline_ms"] is None else f'，其中管线创建 {info["pipeline_ms"]:.1f} 毫秒'
            print(f'  已记录最长帧为第 {info["frame"]} 帧，耗时 {info["hitch_ms"]:.1f} 毫秒{extra}')
            if info.get("creation_frame", info["frame"]) != info["frame"]:
                print(f'  已记录管线创建最久的是第 {info["creation_frame"]} 帧，'
                      f'共 {info["creation_elapsed"]:.1f} 毫秒，其中管线创建 {info["creation_max"]:.1f} 毫秒')


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cold", type=Path)
    parser.add_argument("warm", type=Path)
    args = parser.parse_args()
    try:
        compare(*(decode(p.read_text(encoding="utf-8")) for p in (args.cold, args.warm)))
    except (ValueError, OSError) as exc:
        parser.error(str(exc))
