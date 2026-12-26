#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""对比先前的私有 nxrecomp 输出，只忽略空白、声明及末尾重复的 return。"""
from pathlib import Path
import re
import sys

pattern = re.compile(
    r'^(?:__attribute__\(\(noinline\)\) |NX_OPTNONE )?void ([fu]_[0-9a-f]+)'
    r'\(Ctx \*__restrict c(, uint64_t rp)?\) '
    r'\{(?:([^\n]*)\}$|\n(.*?)^\})', re.M | re.S)


def bodies(text):
    for key, resume, short, long in pattern.findall(text):
        if key.startswith("u_") != bool(resume):
            raise ValueError("恢复入口签名错误")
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
regular = {key[2:] for key in new if key.startswith("f_")}
resume = {key[2:] for key in new if key.startswith("u_")}
required = {key[2:] for key in new if key.startswith("f_") and "u_"+key[2:]+"(" in new[key]}
required.update(key[2:] for key in new if key.startswith("f_") and "nx_catch_call(c, u_"+key[2:]+")" in new[key])
if len(regular) != expected or not regular or required != resume:
    raise ValueError(f"预期 {expected} 个候选，实际 {len(regular)}，恢复入口 {len(resume)}/{len(required)}")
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
print("same", same, "hooks", calls, "other", other, "missing", len(new)-len(seen), "resume", len(resume))
if same != len(new):
    sys.exit(1)
