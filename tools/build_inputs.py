#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""在长时间编译前集中检查源码提交、工具、库和可选的离线依赖。"""
import argparse
import hashlib
import importlib.util
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "engine"))
from stage import SOURCES

SW = "9abe0fb672ad3394cef85037640ef05edefb1183"
SUBSET = ("third_party/stb/stb_image.h", "tools/ffx_shaders.py", "third_party/FidelityFX", "runtime/nvn/vulkan/fsr3.cpp",
          "runtime/nvn/vulkan/fsr3.h", "runtime/nvn/vulkan/ffx_shaders.cpp",
          "runtime/gamecode_link.c", "runtime/gamecode_link.h",
          "runtime/gamecode_exports.h", "ps5/runtime/libc.prx.sha256", "ps5/tooling",
          "ps5/tools/link-recipe.sh", "ps5/tools/check-title-imports.py")
BINS = ("build/ps5/llvm", "build/ps5/capstone", "build/s9-cpp/deps/capstone-5.0.9/src/include",
        ".deps/ps5/shaderc")
FORBIDDEN = ("XC_EXEFS", "XC_CACHE", "XC_SITE_DIR", "XC_BENCH_DIR", "XC_BENCH_KEYS",
             "XC_LTO_JOBS", "LSFG_CACHE", "AGC_IMPORTS", "XC_COMPILER_DIR", "XC_SHADER_TRIAL")


def file_sha(file):
    digest = hashlib.sha256()
    with file.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def validate(refs):
    errors = []
    def path(name):
        p = os.getenv(name)
        if p:
            return Path(p).resolve()
        errors.append("缺少变量 " + name)
        return Path("/__xc2_missing_input__")

    def need(key, p, digest=None):
        if not p.is_file():
            errors.append("缺少 " + key)
        elif digest and file_sha(p) != digest:
            errors.append("摘要不符 " + key)

    def commit(root, name, rev):
        if not root.is_dir() or sp.run(["git", "-C", str(root), "cat-file", "-e", rev+"^{commit}"],
                                       stderr=sp.DEVNULL).returncode:
            errors.append("缺少提交 " + name + " " + rev)

    for name in FORBIDDEN:
        if os.getenv(name):
            errors.append("正式构建不接受 " + name)
    if os.getenv("XC_DEVTOOLS", "0") != "0":
        errors.append("开发构建不可发布")
    for tool in ("git", "tar", "cmake", "ninja", "nasm", "clang-18", "clang++-18", "llvm-objcopy-18",
                 "glslangValidator", "glslc", "spirv-val", "ld.lld-18", "g++", "sha256sum"):
        if not shutil.which(tool):
            errors.append("缺少命令 " + tool)
    if importlib.util.find_spec("elftools") is None:
        errors.append("当前 python3 缺少 pyelftools")
    sdk = path("PS5_PAYLOAD_SDK")
    sw = path("SW_SOURCE")
    mh = path("MIHAWK_ROOT")
    if shutil.which("git"):
        for name, rev, _ in SOURCES.values():
            commit(refs/name, name, rev)
        commit(sw, "SavageWindRecomp", SW)
    for f in ("prospero-clang++", "prospero-clang", "prospero-lld", "llvm-nm", "ld.lld", "llvm-ar"):
        need("SDK / "+f, sdk/"bin"/f)
    need("libps5platform.a", sdk/"target/lib/libps5platform.a",
         "a9da87dec0fde1ebc1f55d969c4fd3f36ed6befa7ee8dc3f8646b05e3a09dfca")
    for f in ("libc++.a", "libc++abi.a", "libunwind.a", "libkernel.so"):
        need(f, sdk/"target/lib"/f)
    need("Vulkan 头文件", path("VK_INCLUDE")/"vulkan/vulkan.h")
    need("RADV", path("RADV_ARCHIVE"), "0513f789edf6702f5ae092e78d67c8baf526bc611bfb6edb5611992244180816")
    need("MihawkGen 头文件", mh/"framegen/include/framegen.h")
    need("QEMU 9.2.0 源文件", path("XC_QEMU_PAUTH"),
         "6359019622866d3520455269d142bd635acc76d08d602e01f7939eb8661358eb")
    need("Zstandard 1.5.7 归档", path("XC_ZSTD_ARCHIVE"),
         "37d7284556b20954e56e1ca85b80226768902e2edabd3b649e9e72c0c9012ee3")
    need("Ampere 头文件", ROOT/"third_party/ampere/lower_to_maxwell.h",
         "6ee3e24d23f18c907e2d9b5437e44a533c277d39857e5c77c8c9d21d2ad17684")
    for f in ("build/ps5/llvm/host/bin/llvm-config", "build/ps5/llvm/target/lib/libLLVMCore.a",
              "build/ps5/llvm/target/lib/libclangBasic.a", "build/ps5/capstone/libcapstone.a",
              "build/ps5/llvm/llvm-project-18.1.8.src/clang/include/clang/AST/AST.h",
              ".deps/ps5/shaderc/lib/libshaderc_combined.a",
              "build/s9-cpp/deps/capstone-5.0.9/src/include/capstone/capstone.h"):
        need(f, sw / f)
    if os.getenv("XC_MEDIA_MIRROR") and shutil.which("git"):
        media = path("XC_MEDIA_MIRROR")
        commit(media/"ogg", "Ogg", "e1774cd77f471443541596e09078e78fdc342e4f")
        commit(media/"vorbis", "Vorbis", "0657aee69dec8508a0011f47f3b69d7538e9d262")
    if os.getenv("BC7ENC_ROOT"):
        need("BC7", path("BC7ENC_ROOT")/"bc7enc.cpp",
             "b90444a091530a13c61fa6375583fcc9bc9ca47e474fd71f818876de68c1b581")
    if errors:
        raise ValueError("\n".join(errors))
    return sw


def stage(sw, dest):
    if dest.exists() or dest.is_symlink() or dest.resolve().is_relative_to(ROOT):
        raise ValueError("依赖输出必须为仓库外新目录")
    dest.mkdir(parents=True)
    with sp.Popen(["git", "-C", str(sw), "archive", SW, "--", *SUBSET], stdout=sp.PIPE) as archive:
        sp.run(["tar", "-xf", "-", "--no-same-owner", "-C", str(dest)], stdin=archive.stdout, check=True)
        if archive.wait():
            raise ValueError("固定上游源码导出失败")
    # 只引用通用工具链目录，不导出其他游戏的工作目录或已有程序。
    for item in BINS:
        target = dest/item
        target.parent.mkdir(parents=True, exist_ok=True)
        target.symlink_to((sw/item).resolve(strict=True), target_is_directory=True)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("refs", type=Path)
    cli.add_argument("--stage", type=Path)
    opts = cli.parse_args()
    try:
        sw = validate(opts.refs)
        if opts.stage:
            stage(sw, opts.stage)
        print("主机独立构建输入预检通过")
    except (ValueError, OSError, sp.CalledProcessError) as e:
        sys.exit(f"构建预检失败\n{e}")
