#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""旧版解析只用于事后对照，按模块流式核对，错误信息不打印游戏内容。"""
from pathlib import Path
import sys

nx, exefs = map(Path, sys.argv[1:3])
sys.path[:0] = [str(nx), str(Path(__file__).resolve().parents[1] / "engine")]
from nxrecomp import eh
from nxrecomp.image import Image
from check_title import profile

total = 0
row_count = 0
for name, base in profile(nx / "games/xc2ns2/config.py")[1]:
    image = Image.from_nso((exefs / name).read_bytes(), base)
    frames, cies = eh.all_fdes(image)
    reader = eh.Reader(image)
    for frame in frames:
        start, length = frame.insns
        expected = [name, frame.start, frame.end, frame.lsda, start, start + length]
        if sys.stdin.readline().split() != list(map(str, expected)):
            raise ValueError(f"{name} 帧表不一致，已通过 {total} 项")
        total += 1
        for pc, reg, offset, saved in eh.cfi_rows(reader, frame, cies[frame.cie]):
            expected = [base+pc, reg, offset]
            for r, value in sorted(saved.items()):
                if value is not None:
                    expected.extend((r, value))
            for r, value in sorted(saved.items()):
                if value is None:
                    expected.extend((r, "reg"))
            if sys.stdin.readline().split() != list(map(str, expected)):
                raise ValueError(f"{name} 栈规则不一致，已通过 {row_count} 行")
            row_count += 1
if not total or sys.stdin.readline():
    raise ValueError("帧数量不一致")
print("一致的帧表项", total, "栈规则", row_count)
