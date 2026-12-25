#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""对比先前的私有 nxrecomp 输出，只忽略空白、声明及末尾重复的 return。"""
from pathlib import Path
import re
import sys

pattern = re.compile(r'^void (f_[0-9a-f]+)\(Ctx \*__restrict c\) \{\n(.*?)^\}', re.M | re.S)


def bodies(text):
    for key, body in pattern.findall(text):
        body = " ".join(body.split())
        if body.endswith("return; return;"):
            body = body[:-len(" return;")]
        yield key, body


new = dict(bodies(sys.stdin.read().replace('extern "C" void ', 'void ')))
if len(new) != 4114:
    raise ValueError(f"本批预期 4114 个候选，实际 {len(new)}")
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
