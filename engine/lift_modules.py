#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""在独立新目录调用上游转换器并编译个人模块，固定版本不修改参考工作树。"""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import re
import shutil
import subprocess as sp
import sys
import tarfile
import tempfile
from check_title import profile, require
from module_input import module_input
from stage import SOURCES
import assist_sites


def stage(repo, dest):
    dest.mkdir()
    rev = SOURCES["xc2"][1]
    sub = "third_party/fefw-recomp/recomp"
    with tempfile.TemporaryFile(dir=dest) as stream:
        sp.run(["git", "-C", repo, "archive", rev, sub, "xc2/sites", "xc2/recomp", "tools/lifter"],
               stdout=stream, check=True)
        stream.seek(0)
        with tarfile.open(fileobj=stream) as tar:
            tar.extractall(dest, filter="data")
    compiler = dest / sub
    patch, = (dest / "tools/lifter/patches").glob("0001-*.patch")
    sp.run(["patch", "--batch", "--fuzz=0", "-p1", "-i", patch], cwd=compiler.parent, check=True)
    shutil.copytree(dest / "xc2/recomp/xc2ns2", compiler / "games/xc2ns2")
    return compiler


def build(repo, exefs, out, jobs, sdk):
    os.umask(0o077)
    require(not out.is_relative_to(Path(__file__).resolve().parents[1]) and
            not out.is_relative_to(repo) and not out.is_relative_to(exefs), "构建目录须在输入与仓库之外")
    require(1 <= jobs <= 64, "并行数须为 1 至 64")
    with module_input(exefs) as source:
        compile_modules(repo, source, out, jobs, sdk)


def compile_modules(repo, exefs, out, jobs, sdk):
    out.mkdir(parents=True, exist_ok=False)
    compiler = stage(repo, out / "tool")
    config = compiler / "games/xc2ns2/config.py"
    ids, modules = profile(config)
    for mod, _ in modules:
        with (exefs / mod).open("rb") as src:
            h = src.read(84)
        require(h[:4] == b"NSO0" and h[64:84].hex().upper() == ids[mod].upper(),
                f"{mod} 与 3.0.1 程序不符")
    flags = ["-std=c++20", "-I", compiler / "include", "-DNX_NOESCAPE_CTX", "-DNX_INLINE_INDIRECT",
             "-DNDEBUG", "-Os", "-mfma", "-mcx16", "-fno-strict-aliasing", "-ffp-contract=off",
             "-fno-exceptions", "-fno-rtti", "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
             "-fvisibility=hidden", "-femulated-tls", "-Wno-everything"]
    for mod, base in modules:
        target = out / "lift" / mod
        sites = out / "tool/xc2/sites" / f"sites-{mod}.txt"
        if mod == "main":
            assist_sites.prepare(exefs / mod, sites, base)
        args = [sys.executable, "-B", "-m", "nxrecomp", "lift", exefs / mod, target,
                "--game", "xc2ns2", "--name", mod, "--base", hex(base), "--jobs", str(jobs)]
        if sites.is_file():
            args.extend(["--sites", sites])
        elif mod in {"rtld", "main", "sdk"}:
            raise ValueError(f"{mod} 缺少必需的挂钩位置表")
        log = out / f"{mod}.log"
        with log.open("x", encoding="utf-8", newline="\n") as f:
            sp.run(args, cwd=compiler, stdout=f, stderr=sp.STDOUT, check=True)
        text = log.read_text(encoding="utf-8")
        require(re.findall(r"not translated\s+(\d+)", text) == ["0"], f"请检查 {log}")
        if mod == "main":
            assist_sites.verify(target, base)
        print(text.rstrip().splitlines()[-1], flush=True)
        objects = out / "obj" / mod
        objects.mkdir(parents=True)

        def compile_one(src):
            obj = objects / (src.stem + ".o")
            sp.run([sdk / "bin/prospero-clang++", *flags, "-c", src, "-o", obj], check=True)
            return obj

        sources = sorted(target.glob("*.cpp"), key=lambda p: -p.stat().st_size)
        require((target / f"module_{mod}.cpp").is_file() and len(sources) > 1, f"{mod} 输出不全")
        with ThreadPoolExecutor(jobs) as pool:
            compiled = sorted(pool.map(compile_one, sources))
        sp.run([sdk / "bin/llvm-ar", "rcs", out / f"libxc2_{mod}.a", *compiled], check=True)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("repo", type=Path)
    ap.add_argument("exefs", type=Path)
    ap.add_argument("out", type=Path)
    ap.add_argument("--jobs", type=int, default=8)
    opt = ap.parse_args()
    build(opt.repo.resolve(), opt.exefs.resolve(), opt.out.resolve(), opt.jobs,
          Path(os.environ["PS5_PAYLOAD_SDK"]).resolve())
