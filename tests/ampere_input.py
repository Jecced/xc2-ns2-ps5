#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""按已验证的程序标识过滤旧版样本，向本机转换测试提供记录流。"""
from pathlib import Path
import csv
import struct
import sys

blocks,results=map(Path,sys.argv[1:])
with results.open(encoding="utf-8",newline="") as stream:
    keys={r["hash"] for r in csv.DictReader(stream,delimiter="\t") if r["status"]=="ok"}
if len(keys)!=12137:
    raise ValueError("参考清单数量不匹配")
out=sys.stdout.buffer
with (blocks/"manifest.tsv").open(encoding="utf-8",newline="") as stream:
    for row in csv.DictReader(stream,delimiter="\t"):
        key=row["code_sha1_16"]
        if key not in keys:
            continue
        if len(key)!=16 or any(c not in "0123456789abcdef" for c in key):
            raise ValueError("标识无效")
        code=(blocks/f"code_{key}.bin").read_bytes()
        ctrl=(blocks/f"ctrl_{key}.bin").read_bytes()
        if len(ctrl)!=216 or not 0<len(code)<=1048576:
            raise ValueError("样本长度无效")
        out.write(struct.pack("<QI",int(key,16),len(code)))
        out.write(ctrl)
        out.write(code)
        keys.remove(key)
if keys:
    raise ValueError("缺少样本")
