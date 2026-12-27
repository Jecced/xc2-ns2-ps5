#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""从开发者实玩记录生成绘制状态清单。只接受当前版本的图形组合和本地着色器索引。"""
import argparse
import re
import struct
from pathlib import Path

LIMIT = 1024
HEADER = struct.Struct("<8sII")
STAGES = struct.Struct("<4Q")
TARGETS = struct.Struct("<13I")
ATTR = struct.Struct("<BBHI")
STRIDE = 312


def group(items):
    return "{" + ",".join(str(i) for i in items) + "}"


def state_fields(raw):
    # 逐字段解码，未使用的属性和结构体尾部必须为零。不复制任意文件内容。
    targets = TARGETS.unpack_from(raw)
    count, depth, stencil, samples, attrs = targets[8:]
    if (count > 8 or max(targets[:8]) > 184 or depth > 130 or stencil > 130
            or samples != 1 or attrs > 16 or any(raw[52 + attrs * 8:180])):
        raise ValueError("渲染目标或顶点属性不匹配")
    inputs = []
    for i in range(attrs):
        location, binding, offset, fmt = ATTR.unpack_from(raw, 52 + i * 8)
        if location >= 16 or binding >= 16 or not 1 <= fmt <= 184:
            raise ValueError("顶点格式不匹配")
        inputs.append(group((location, binding, offset, fmt)))
    inst = raw[180:196]
    blend = [raw[i:i+8] for i in range(196, 260, 8)]
    if (max(inst) > 1 or any(max(row) > limit for row, limit in
                             zip(blend, (1, 18, 18, 18, 18, 4, 4, 15)))):
        raise ValueError("实例或混合状态不匹配")
    flags = raw[260:273]
    if any(raw[273:]) or any(b > limit for b, limit in
            zip(flags, (1, 15, 10, 2, 1, 1, 1, 0, 16, 1, 1, 1, 1))):
        raise ValueError("光栅状态或对齐字段不匹配")
    return group((group(targets[:8]), *targets[8:], group(inputs), group(inst),
                  group(map(group, blend)), group(flags), "{}"))


def generate(data, shaders):
    if (len(data) <= HEADER.size or len(data) > HEADER.size + STRIDE * 400000
            or (len(data) - HEADER.size) % STRIDE
            or HEADER.unpack_from(data) != (b"NXPKEYS2", 280, 0)):
        raise ValueError("需要完整的 3.0.1 图形管线记录")
    states, records = {}, {}
    for i in range(HEADER.size, len(data), STRIDE):
        vs, fs, gs, mask = STAGES.unpack_from(data, i)
        if not vs or any(h and h not in shaders for h in (vs, fs, gs)):
            raise ValueError("组合未命中本地着色器索引")
        state = state_fields(data[i + STAGES.size:i + STRIDE])
        index = states.setdefault(state, len(states))
        records.setdefault((vs, fs, gs, mask, index), None)
        if len(records) > LIMIT:
            raise ValueError("组合超过上限，请先筛选常用场景")
    lines = ["// SPDX-License-Identifier: GPL-3.0-or-later",
             "// 用 tools/pipeline_recipes.py 生成。仅含绘制参数和阶段编号，按首次出现顺序排列。",
             "inline constexpr State states[] = {"]
    lines += ["    " + s + "," for s in states]
    lines += ["};", "inline constexpr Recipe recipes[] = {"]
    for vs, fs, gs, mask, index in records:
        ids = group(f"0x{v:016x}ULL" if v else "0" for v in (vs, fs, gs))
        lines.append("    " + group((ids, f"0x{mask:x}ULL", index)) + ",")
    return "\n".join(lines + ["};", ""])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("records", type=Path)
    parser.add_argument("index", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    with args.index.open(encoding="utf-8") as source:
        ids = {int(s[:16], 16) for s in source if re.match(r"[0-9a-fA-F]{16}\t", s)}
    if args.records.stat().st_size > HEADER.size + STRIDE * 400000 or args.output.suffix != ".inc":
        parser.error("输入过大或输出不是 .inc")
    text = generate(args.records.read_bytes(), ids)
    args.output.write_text(text, encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
