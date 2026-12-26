#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""核对原包两轮生成的目标和登记表。缺入口时保留非零退出码。"""
import hashlib
import re
import subprocess
import sys
import tempfile
from pathlib import Path

from check_nx_objects import audit

modules = "main sdk subsdk0 rtld subsdk1 subsdk2 subsdk3".split()


def report(path):
    results = re.findall(r"^functions=(\d+)/(\d+) instructions=(\d+) units=(\d+) hits=(\d+) bytes=(\d+) "
                         r"tables=(\d+) reused=(\d+) tableBytes=(\d+) total=[0-9.]+ complete=([01])$",
                         path.read_text(encoding="utf-8"), re.M)
    if len(results) != 1:
        raise ValueError("缺少唯一编译结果")
    return tuple(map(int, results[0]))


def check(directory, runtime, independent=None):
    first, second = (report(directory / f"{n}.log") for n in (1, 2))
    if (first[4] or first[7] or first[6] != len(modules) or second[4] != first[3] or
            second[7] != len(modules) or first[:4] != second[:4] or first[5:7] != second[5:7] or first[8:] != second[8:]):
        raise ValueError("冷启动和复用结果不一致")
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        total = 0
        for i, name in enumerate(modules):
            data = (directory / f"{name}.trial").read_bytes()
            obj = data[64:]
            if hashlib.sha256(obj).digest() != data[32:64] or not obj.startswith(b"\x7fELF\x02\x01"):
                raise ValueError("登记缓存内容错误")
            if independent and obj != (independent / f"{name}.o").read_bytes():
                raise ValueError("原包登记表和独立参考不一致")
            path = work / f"{name}.o"
            path.write_bytes(obj)
            total += len(obj)
            names = subprocess.check_output(["llvm-nm-18", "--format=posix", path], text=True)
            defs = {line.split()[0] for line in names.splitlines() if line.split()[1] in ("R", "D")}
            expected = {f"xc_native_fns_{i}", f"xc_native_abi_{i}"}
            if re.search(r"^u_[0-9a-f]+ U", names, re.M):
                expected.add(f"xc_native_resume_{i}")
            if defs != expected:
                raise ValueError("模块 ABI 或表索引不符")
        if total != first[8]:
            raise ValueError("登记表总长度不符")
        print(f"七张原包登记表校验通过，共 {total} 字节")
        missing = audit(directory, link=(work, runtime), registry=work)
        if bool(first[9]) == missing:
            raise ValueError("完整性标志与实际未解析引用冲突")
        return int(missing)


if __name__ == "__main__":
    sys.exit(check(*map(Path, sys.argv[1:])))
