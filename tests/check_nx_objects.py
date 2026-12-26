#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""核对各分片的 PS5 目标符号，区分来宾函数缺口与待链接的宿主引用。"""
import hashlib
import re
import subprocess
import sys
import tempfile
from pathlib import Path


def audit(directory, classifier=None, source=None, link=None, prior=None, incremental=False, registry=None):
    log = (directory / "1.log").read_text(encoding="utf-8")
    match = re.search(r"functions=(\d+)/(\d+) instructions=\d+ units=(\d+) hits=(\d+) bytes=(\d+)", log)
    if not match:
        raise ValueError("缺少首次编译统计")
    expected, entries, units, hits, size = map(int, match.groups())
    if hits > units or (hits and not incremental):
        raise ValueError("首次编译应使用空目录，复用验证请指定 --incremental")
    if entries != 110631 or expected > entries:
        raise ValueError("七模块总入口数不符")
    defined, used, host, resume = set(), set(), set(), set()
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
            if kind == b"T" and re.fullmatch(rb"u_[0-9a-f]+", name):
                resume.add(name)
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
        other = {b"xc_pacia", b"xc_autia", b"xc_pacga"}
        if host & other or expected == entries:
            required.update(other)
        if not required <= host:
            raise ValueError("未找到完整的返回认证调用")
        joined = work / "joined.o"
        tables = []
        targets, owners = set(), set()
        if registry:
            for name in "main sdk subsdk0 rtld subsdk1 subsdk2 subsdk3".split():
                obj = registry / (name + ".o")
                tables.append(obj)
                lines = subprocess.check_output(["llvm-nm-18", "--format=posix", obj])
                for line in lines.splitlines():
                    sym, kind, *_ = line.split()
                    if kind == b"U" and re.fullmatch(rb"[fu]_[0-9a-f]+", sym):
                        (targets if sym.startswith(b"f_") else owners).add(sym)
            if len(targets) != entries or not defined <= targets or not used <= targets or not resume <= owners:
                raise ValueError("登记的地址范围与调用或定义不一致")
        subprocess.run(["ld.lld-18", "-r", "-o", joined, runtime, *tables,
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
        if guest != (used|targets)-defined or not defined <= functions:
            raise ValueError("合并前后来宾定义或缺失项不符")
        if registry:
            missing = {s for s in external if re.fullmatch(rb"u_[0-9a-f]+", s)}
            if missing != owners-resume or not resume <= functions:
                raise ValueError("恢复入口不符")
            print(f"登记后缺少普通入口 {len(guest)}，恢复函数 {len(missing)}")
            external -= missing
        if required & external or not required <= functions or b"sceRandomGetRandomNumber" not in external:
            raise ValueError("认证运行库或随机源绑定失败")
        print(f"可重定位链接通过，认证入口 {len(required)}，待绑定宿主及其他外部引用 {len(external-guest)}")
    if classifier is not None:
        symbols = b"".join(kind + b" " + name[2:] + b"\n"
                           for kind, names in ((b"T", defined), (b"U", used-defined)) for name in names)
        subprocess.run([classifier, source], input=symbols, check=True)
    if prior:
        if prior.resolve().is_relative_to(Path(__file__).resolve().parents[1]):
            raise ValueError("只允许在仓库外写入私有分片清单")
        with prior.open("x", encoding="utf-8", newline="\n") as out:
            for entry in sorted(int(name[2:], 16) for name in defined):
                out.write(f"{entry:x}\n")
    return expected != entries or bool(used-defined) or bool(registry and owners-resume)


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser()
    parser.add_argument("directory", type=Path)
    parser.add_argument("--allow-partial", action="store_true")
    parser.add_argument("--incremental", action="store_true")
    parser.add_argument("--registry", type=Path, help="附带 nx_registry.sh 的七张表做链接检查")
    parser.add_argument("--partition", type=Path, help="在私有目录导出已核验的入口清单")
    parser.add_argument("--link-pauth", type=Path, help="附带 PS5 目标认证运行库进行可重定位链接检查")
    parser.add_argument("--classify", nargs=2, metavar=("TOOL", "EXEFS"))
    args = parser.parse_args()
    if args.registry and not args.link_pauth:
        parser.error("--registry 需要 --link-pauth")
    with tempfile.TemporaryDirectory() as work:
        link = (Path(work), args.link_pauth) if args.link_pauth else None
        unresolved = audit(args.directory, *(args.classify or []), link=link,
                           prior=args.partition, incremental=args.incremental, registry=args.registry)
    if unresolved and not args.allow_partial:
        sys.exit(1)
