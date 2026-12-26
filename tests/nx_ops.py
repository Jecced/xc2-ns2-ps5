#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""对照静态代码段。测试时只向本地转换器传入原始字和地址，不使用旧版结果补全转换。"""
import collections
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

tool, nx, src = map(Path, sys.argv[1:4])
sys.path[:0] = [str(nx), str(Path(__file__).resolve().parents[1] / "engine")]
from nxrecomp.lift import Lifter, Unimpl
from nxrecomp.image import Image
from check_title import profile
from module_input import module_input
from nx_reference import extended

groups = {"reserved": {0, 1, 2, 3}, "memory": {4, 6, 12, 14}, "register": {13}, "float": {7, 15},
          "branch": {10, 11}, "integer": {5, 8, 9}}
selected = set().union(*(groups[key] for key in sys.argv[4:])) if sys.argv[4:] else set().union(*groups.values())
counts = collections.Counter()
missing = collections.Counter()
class TestEnv:
    jt = {}
    tailbr = set()

    def call(self, target):
        return f"f_{target:x}(c);"


# 逐条验证时按同一虚拟范围处理分支，模块边界单独验证。
oracle = Lifter(0, (1 << 64)-1, TestEnv())


def compare(image):
    start, size = image.text
    view = memoryview(image.mem)[start:start + size]
    def pairs():
        for i, (word,) in enumerate(struct.iter_unpack("<I", view)):
            if (word >> 25) & 15 in selected:
                yield image.base + start + i * 4, word
    with tempfile.TemporaryFile() as batch:
        for pc, word in pairs():
            batch.write(f"{pc:x} {word:x}\n".encode())
        batch.seek(0)
        with subprocess.Popen([tool], stdin=batch, stdout=subprocess.PIPE) as proc:
            for line, (pc, word) in zip(proc.stdout, pairs(), strict=True):
                actual = line.decode().rstrip("\n")
                if not actual:
                    missing[word >> 24] += 1
                    counts["rejected"] += 1
                    continue
                try:
                    oracle.targets.clear()
                    expected = extended[word] if word in extended else oracle.lift(word, pc)
                except Unimpl:
                    expected = None
                counts["same" if actual == expected else "different"] += 1
            if proc.wait():
                raise RuntimeError("C++ 转换进程失败")


ids, modules = profile(nx / "games/xc2ns2/config.py")
with module_input(src) as source:
    for name, base in modules:
        raw = (source / name).read_bytes()
        if raw[:4] != b"NSO0" or raw[64:84].hex().lower() != ids[name].lower():
            raise ValueError("模块版本错误")
        compare(Image.from_nso(raw, base))
print(dict(counts), "rejected groups", [(hex(k), v) for k, v in missing.most_common(12)])
if counts["different"] or not counts["same"]:
    sys.exit(1)
