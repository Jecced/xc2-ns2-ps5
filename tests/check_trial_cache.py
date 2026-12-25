#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""可选的生成后核验。转换阶段无须也不能读入旧版输出。"""
import csv
import hashlib
from pathlib import Path
import struct
import sys


def verify(cache, reference):
    with reference.open(encoding="utf-8", newline="") as src:
        expected = {int(row["hash"], 16): row["stage"]
                    for row in csv.DictReader(src, delimiter="\t") if row["status"] == "ok"}
    if len(expected) != 12137:
        raise ValueError("参考清单错误")
    stages = {0: "vertex", 1: "fragment", 2: "geometry", 5: "compute"}
    digest = hashlib.sha256()
    with cache.open("rb") as src:
        version, _, sha = struct.unpack("<Q64s32s", src.read(104))
        if version not in (0x31564B4358545354, 0x32564B4358545354):
            raise ValueError("未知试验格式")
        for _ in range(len(expected)):
            raw = src.read(16)
            key, size, stage = struct.unpack("<QII", raw)
            if not 5 <= size <= 4194304 or stage not in stages or expected.pop(key, None) != stages[stage]:
                raise ValueError("程序标识、阶段或长度错误")
            data = src.read(size * 4)
            if len(data) != size * 4 or data[:4] != b"\x03\x02\x23\x07":
                raise ValueError("不完整的 SPIR-V")
            if version == 0x32564B4358545354:
                digest.update(hashlib.sha256(raw + data).digest())
            else:
                digest.update(raw)
                digest.update(data)
        if expected or src.read(1) or digest.digest() != sha:
            raise ValueError("清单或摘要不匹配")
    print("shader-trial 12137 keys and stages verified")


if __name__ == "__main__":
    verify(*map(Path, sys.argv[1:]))
