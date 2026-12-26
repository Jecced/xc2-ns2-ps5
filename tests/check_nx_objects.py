#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""核对各分片的 PS5 目标符号，区分来宾函数缺口与待链接的宿主引用。"""
import hashlib
import re
import subprocess
import sys
import tempfile
from pathlib import Path


def audit(directory, classifier=None, source=None, link=None):
    log = (directory / "1.log").read_text(encoding="utf-8")
    match = re.search(r"functions=(\d+)/(\d+) instructions=\d+ units=(\d+) hits=0 bytes=(\d+)", log)
    if not match:
        raise ValueError("缺少首次编译统计")
    expected, entries, units, size = map(int, match.groups())
    if entries != 110631 or expected > entries:
        raise ValueError("七模块总入口数不符")
    defined, used, host = set(), set(), set()
    total = 0
    for i in range(units):
        data = (directory / f"part-{i}.trial").read_bytes()
        obj = memoryview(data)[64:]
        if hashlib.sha256(obj).digest() != data[32:64] or bytes(obj[:6]) != b"\x7fELF\x02\x01":
            raise ValueError("缓存数据不完整")
        if bytes(obj[16:20]) != b"\x01\x00\x3e\x00":
            raise ValueError("需要 x86-64 可重定位目标")
        total += len(obj)
        if link:
            (link[0] / f"part-{i}.o").write_bytes(obj)
        symbols = subprocess.check_output(["llvm-nm-18", "--format=posix", "-"], input=obj)
        for line in symbols.splitlines():
            name, kind, *_ = line.split()
            if not re.fullmatch(rb"f_[0-9a-f]+", name):
                if kind == b"U":
                    host.add(name)
                continue
            if kind == b"U":
                used.add(name)
            elif kind == b"T" and name not in defined:
                defined.add(name)
            else:
                raise ValueError("重复定义或意外的来宾符号类型")
    if not units or not expected or len(defined) != expected or size != total:
        raise ValueError("目标符号数量或总大小不一致")
    print(f"目标定义 {len(defined)}，未解析来宾入口 {len(used-defined)}，宿主及其他外部引用 {len(host)}")
    if link:
        work, runtime = link
        required = {b"xc_pacibsp", b"xc_autibsp", b"xc_retab"}
        if not required <= host:
            raise ValueError("未找到完整的返回认证调用")
        joined = work / "joined.o"
        subprocess.run(["ld.lld-18", "-r", "-o", joined, runtime,
                        *(work / f"part-{i}.o" for i in range(units))], check=True)
        symbols = subprocess.check_output(["llvm-nm-18", "--format=posix", joined])
        external, functions = set(), set()
        for line in symbols.splitlines():
            name, kind, *_ = line.split()
            if kind == b"U":
                external.add(name)
            if kind == b"T":
                functions.add(name)
        guest = {s for s in external if re.fullmatch(rb"f_[0-9a-f]+", s)}
        if guest != used-defined or not defined <= functions:
            raise ValueError("合并前后来宾定义或缺失项不符")
        if required & external or not required <= functions or b"sceRandomGetRandomNumber" not in external:
            raise ValueError("认证运行库或随机源绑定失败")
        print(f"可重定位链接通过，认证入口 {len(required)}，待绑定宿主及其他外部引用 {len(external-guest)}")
    if classifier is not None:
        symbols = b"".join(kind + b" " + name[2:] + b"\n"
                           for kind, names in ((b"T", defined), (b"U", used-defined)) for name in names)
        subprocess.run([classifier, source], input=symbols, check=True)
    return expected != entries or bool(used-defined)


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser()
    parser.add_argument("directory", type=Path)
    parser.add_argument("--allow-partial", action="store_true")
    parser.add_argument("--link-pauth", type=Path, help="附带 PS5 目标认证运行库进行可重定位链接检查")
    parser.add_argument("--classify", nargs=2, metavar=("TOOL", "EXEFS"))
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        link = (Path(work), args.link_pauth) if args.link_pauth else None
        unresolved = audit(args.directory, *(args.classify or []), link=link)
    if unresolved and not args.allow_partial:
        sys.exit(1)
