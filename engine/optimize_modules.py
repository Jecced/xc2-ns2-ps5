#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""在仓库外复用 lift_modules.py 的生成结果，编译训练库或真机反馈优化库。"""
import argparse
import concurrent.futures
import hashlib
import os
from pathlib import Path
import subprocess as sp
from module_flags import module_flags

MODULES = "main rtld sdk subsdk0 subsdk1 subsdk2 subsdk3".split()


def build(args):
    source, out = args.source.resolve(), args.out.resolve()
    sdk = Path(os.environ["PS5_PAYLOAD_SDK"]).resolve() / "bin"
    if out.is_relative_to(Path(__file__).resolve().parents[1]) or out.is_relative_to(source):
        raise ValueError("请在仓库和生成目录以外创建新目录")
    if not 1 <= args.jobs <= 64:
        raise ValueError("并行数须为 1 至 64")
    inc = source / "tool/third_party/fefw-recomp/recomp/include"
    flags = module_flags(inc) + ["-fno-autolink", "-mllvm", "-disable-vp"]
    if args.generate:
        if args.thinlto:
            raise ValueError("同一份非 LTO 训练数据用于两组反馈构建")
        flags += ["-fprofile-generate"]
        mode = "generate"
    else:
        profile = args.use.resolve(strict=True)
        flags += [f"-fprofile-use={profile}", "-Werror=profile-instr-out-of-date"]
        with profile.open("rb") as stream:
            digest = hashlib.file_digest(stream, "sha256").hexdigest()
        mode = ("thin " if args.thinlto else "use ") + digest
        if args.thinlto:
            flags += ["-flto=thin"]
    inputs = []
    for mod in MODULES:
        files = list((source / "lift" / mod).glob("*.cpp"))
        if len(files) < 2 or not any(f.name == f"module_{mod}.cpp" for f in files):
            raise ValueError(f"{mod} 缺少生成源码")
        inputs.extend(files)
    os.umask(0o077)
    out.mkdir(parents=True)
    for mod in MODULES:
        (out / "obj" / mod).mkdir(parents=True)

    def compile_one(src):
        obj = out / "obj" / src.parent.name / (src.stem + ".o")
        sp.run([sdk / "prospero-clang++", *flags, "-c", src, "-o", obj], check=True)

    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        tasks = [pool.submit(compile_one, src) for src in sorted(inputs, key=lambda f: -f.stat().st_size)]
        for i, task in enumerate(concurrent.futures.as_completed(tasks), 1):
            try:
                task.result()
            except Exception:
                for other in tasks:
                    other.cancel()
                raise
            if i % 50 == 0 or i == len(inputs):
                print(f"{mode} {i}/{len(inputs)}", flush=True)
    for mod in MODULES:
        objects = sorted((out / "obj" / mod).glob("*.o"))
        sp.run([sdk / "llvm-ar", "rcs", out / f"libxc2_{mod}.a", *objects], check=True)
    (out / "optimization.txt").write_text(mode + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--jobs", type=int, default=12)
    parser.add_argument("--thinlto", action="store_true", help="反馈构建生成 ThinLTO 位码库")
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--generate", action="store_true")
    group.add_argument("--use", type=Path)
    build(parser.parse_args())
