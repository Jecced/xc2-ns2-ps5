#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""对比先前的私有 nxrecomp 输出，只忽略空白、声明及末尾重复的 return。"""
from pathlib import Path
import re
import sys

pattern = re.compile(
    r'^(?:__attribute__\(\(noinline\)\) |NX_OPTNONE )?void (f_[0-9a-f]+)\(Ctx \*__restrict c\) '
    r'\{(?:([^\n]*)\}$|\n(.*?)^\})', re.M | re.S)


def bodies(text):
    for key, short, long in pattern.findall(text):
        body = " ".join((short or long).split())
        body = re.sub(r"NX_IMPORT_ID\((\d+), (\d+)\)",
                      lambda m: str((int(m[1]) << 20) | int(m[2])), body)
        if body.endswith("return; return;"):
            body = body[:-len(" return;")]
        yield key, body


expected = int(sys.argv[2]) if len(sys.argv) > 2 else 4114
new = {}
for key, body in bodies(sys.stdin.read().replace('extern "C" ', '')):
    if key in new:
        raise ValueError("重复生成函数")
    new[key] = body
if len(new) != expected or not new:
    raise ValueError(f"本批预期 {expected} 个候选，实际 {len(new)}")
seen = set()
same = calls = other = 0
for p in Path(sys.argv[1]).glob("*/c_*.cpp"):
    for key, body in bodies(p.read_text(encoding="utf-8")):
        if key not in new:
            continue
        if key in seen:
            raise ValueError("重复入口")
        seen.add(key)
        if body == new[key]:
            same += 1
        elif "nx_site_" in body or "nx_hook_" in body:
            calls += 1
        else:
            other += 1
print("same", same, "hooks", calls, "other", other, "missing", len(new)-len(seen))
if same != len(new):
    sys.exit(1)
