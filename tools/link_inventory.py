#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""从链接图核对静态库。只输出通用库名、输入摘要和成员计数。"""
import argparse
from collections import defaultdict
import hashlib
from pathlib import Path
import re

from check_release import require, sha

EXPECTED = {
    "libps5platform.a": "a9da87dec0fde1ebc1f55d969c4fd3f36ed6befa7ee8dc3f8646b05e3a09dfca",
    "libvulkan_radeon.ps5.a": "0513f789edf6702f5ae092e78d67c8baf526bc611bfb6edb5611992244180816",
}
CORE = {"libc++.a", "libc++abi.a", "libunwind.a", "libcapstone.a", "libshaderc_combined.a",
        "libLLVMCore.a", "libclangBasic.a", "libclang_rt.builtins-x86_64.a", *EXPECTED}
ENTRY = re.compile(rb"^\s*[\da-f]+\s+[\da-f]+\s+[\da-f]+\s+\d+\s+([^\s(]+\.a)\(([^)]+)\):\(")


def parse(lines):
    members = defaultdict(set)
    sources = {}
    for line in lines:
        if b".a(" not in line:
            continue
        entry = ENTRY.match(line)
        require(entry, "无法识别的归档格式")
        archive = Path(entry[1].decode("utf-8"))
        name = archive.name
        require(name in CORE or re.fullmatch(r"lib(?:LLVM|clang)[A-Za-z0-9_]+\.a", name),
                "发现未登记的静态库")
        require(archive.is_absolute(), "链接图缺少绝对输入路径")
        require(archive == sources.setdefault(name, archive), "静态库名称冲突")
        members[name].add(entry[2])
    require(CORE <= set(members), "关键静态库缺失")
    return sources, members


def inventory(path):
    with path.open("rb") as f:
        sources, members = parse(f)
    rows = []
    for name in sorted(sources):
        p = sources[name].resolve(strict=True)
        digest = sha(p)
        if name in EXPECTED:
            require(digest == EXPECTED[name], "平台或驱动摘要变化")
        fingerprint = hashlib.sha256(b"\0".join(sorted(members[name]))).hexdigest()
        rows.append((name, len(members[name]), digest, fingerprint))
    return rows


def summary(rows):
    return "archive\tmembers\tsha256\tmember_names_sha256\n" + "".join(
        f"{name}\t{count}\t{digest}\t{fingerprint}\n" for name, count, digest, fingerprint in rows)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("link", type=Path)
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    rows = inventory(args.link / "link-map.txt")
    target = args.link / "linked-libraries.tsv"
    if args.check:
        require(not target.is_symlink() and target.read_bytes() == summary(rows).encode("ascii"),
                "静态库清单与链接图不一致")
    else:
        with target.open("x", encoding="ascii", newline="\n") as f:
            f.write(summary(rows))
    print("链接图静态库", len(rows), "不同成员名合计", sum(r[1] for r in rows))
