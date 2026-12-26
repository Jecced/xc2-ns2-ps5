#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""链接图清单只允许已识别的开源静态库。"""
from pathlib import Path
import sys
import os

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import link_inventory as report


def reject(lines):
    try:
        report.parse(lines)
    except ValueError:
        return
    raise AssertionError("应拒绝异常链接图")


def record(name, folder="toolchain"):
    absolute = Path(os.path.abspath(folder)) / name
    return f"  131abc  131abc  270   16   {absolute}(member.o):(.text)\n".encode("utf-8")


lines = [record(name) for name in sorted(report.CORE)]
files, members = report.parse(lines + lines)
assert set(files) == report.CORE and all(x == {b"member.o"} for x in members.values())
reject(lines[1:])
reject(lines + [record("libother.a")])
reject(lines + [record("libps5platform.a", "conflict")])
reject(lines + [b"unexpected.a(object)"])
print("静态库去重、缺失、额外输入、冲突和异常格式检查通过")
