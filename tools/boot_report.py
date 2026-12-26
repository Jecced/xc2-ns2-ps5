#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""对照 PS5 独立版两次启动日志，区分加载页、七模块准备和首次 3D 合成。"""
import argparse
import re
from pathlib import Path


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
                draws=draws, first=first)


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


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cold", type=Path)
    parser.add_argument("warm", type=Path)
    args = parser.parse_args()
    try:
        compare(*(decode(p.read_text(encoding="utf-8")) for p in (args.cold, args.warm)))
    except (ValueError, OSError) as exc:
        parser.error(str(exc))
