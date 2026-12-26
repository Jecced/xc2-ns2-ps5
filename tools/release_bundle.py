#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""在本机制作可追溯的候选归档。从已验证的匿名 main 运行，不上传。"""
import argparse
from pathlib import Path
import re
import shutil
import tempfile
import zipfile

from check_release import ROOT, require, sha
from link_inventory import inventory, summary
from package_beta import PREFIX, TITLE, VERSION, package
from public_tree import audit, git, records, scan


ZIP_NAMES = [f"{PREFIX}-{k}.zip" for k in ("install", "update")]
SOURCE = f"{PREFIX}-source.zip"
INFO = "BUILD-INFO.txt"
NOTES = "RELEASE_NOTES.md"
LIBS = "linked-libraries.tsv"
SUMS = "SHA256SUMS"
FILES = {*ZIP_NAMES, SOURCE, INFO, NOTES, LIBS}


def clean(path):
    require(not path.is_symlink() and path.is_file() and path.stat().st_nlink == 1, "交付目录含链接或缺少文件")


def receipt(path, expected):
    clean(path)
    rows = path.read_text(encoding="ascii").splitlines()
    require(len(rows) == len(expected), "实测清单数量不匹配")
    todo = dict(expected)
    for row in rows:
        result = re.fullmatch(r"([a-f0-9]{64})  ([a-z0-9.-]+)", row)
        require(result and result[2] in todo and result[1] == todo.pop(result[2]), "当前程序或压缩包不属于实测版本")
    require(not todo, "实测摘要缺项")


def sources(path, check):
    tracked = {name: mode for name, mode, _ in records(ROOT, "HEAD")}
    prefix = PREFIX + "/"
    if not check:
        with zipfile.ZipFile(path, "x") as z:
            for name in sorted(tracked):
                src = ROOT / name
                clean(src)
                info = zipfile.ZipInfo(prefix + name, date_time=(2026, 12, 26, 0, 0, 0))
                info.create_system = 3
                info.external_attr = int(tracked[name], 8) << 16
                z.writestr(info, src.read_bytes(), compress_type=zipfile.ZIP_DEFLATED, compresslevel=6)
    clean(path)
    with zipfile.ZipFile(path) as z:
        require(not z.comment and z.namelist() == [prefix + k for k in sorted(tracked)], "源码归档清单异常")
        for entry in z.infolist():
            name = entry.filename[len(prefix):]
            require(not entry.extra and not entry.comment and entry.external_attr >> 16 == int(tracked[name], 8),
                    "源码归档元数据异常")
            require(entry.file_size == (ROOT / name).stat().st_size and z.read(entry) == (ROOT / name).read_bytes(),
                    "源码归档内容不符")
    return len(tracked)


def metadata(build, receipt_path):
    tree = audit(ROOT).decode("ascii")
    commit = git(ROOT, "rev-parse", "HEAD").strip().decode("ascii")
    require(git(ROOT, "rev-parse", "--verify", "refs/tags/" + VERSION).strip().decode("ascii") == commit,
            "需要指向匿名快照的本地轻量标签")
    stamp = build / "source.tree"
    clean(stamp)
    require(stamp.read_bytes() == (tree + "\n").encode("ascii"), "构建源码树与发布快照不同")
    package(build, build / "release", True)
    eboot = sha(build / "update/files/eboot.bin")
    tested = {"eboot.bin": eboot, **{name: sha(build / "release" / name) for name in ZIP_NAMES}}
    receipt(receipt_path, tested)
    libs = summary(inventory(build / "link/link-map.txt")).encode("ascii")
    require(libs == (build / "link" / LIBS).read_bytes(), "静态库记录与构建不符")
    notes = (ROOT / NOTES).read_bytes()
    info = (f"version={VERSION}\ntitle={TITLE}\ncommit={commit}\ntree={tree}\n"
            f"eboot_sha256={eboot}\nsources={SOURCE}\n"
            f"dependencies={LIBS}\nrecipe=BUILDING.md\n").encode("ascii")
    for name, data in ((INFO, info), (LIBS, libs), (NOTES, notes)):
        scan(name, data)
    return {INFO: info, LIBS: libs, NOTES: notes}


def checksum(directory):
    require({p.name for p in directory.iterdir()} == FILES | {SUMS}, "交付物数量或名称不符")
    for p in directory.iterdir():
        clean(p)
    expected = "".join(f"{sha(directory / name)}  {name}\n" for name in sorted(FILES))
    require((directory / SUMS).read_bytes() == expected.encode("ascii"), "候选校验值不符")


def prepare(build, destination, tested, check):
    require(not destination.is_symlink(), "交付目录不能是链接")
    out = destination.resolve()
    require(not out.is_relative_to(ROOT) and not out.is_relative_to(build.resolve()), "请使用独立交付目录")
    require(out.name == VERSION and (out.is_dir() if check else not out.exists()), "请核对版本目录和操作模式")
    files = metadata(build, tested)
    if not check:
        out.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=out.parent) as tmp:
            ready = Path(tmp) / VERSION
            ready.mkdir()
            for name in ZIP_NAMES:
                shutil.copyfile(build / "release" / name, ready / name)
            for name, data in files.items():
                (ready / name).write_bytes(data)
            sources(ready / SOURCE, False)
            sums = "".join(f"{sha(ready / name)}  {name}\n" for name in sorted(FILES))
            (ready / SUMS).write_bytes(sums.encode("ascii"))
            checksum(ready)
            require(not out.exists() and not out.is_symlink(), "目标目录发生变化")
            ready.rename(out)
    checksum(out)
    for name in ZIP_NAMES:
        require(sha(out / name) == sha(build / "release" / name), "交付包与验证包不符")
    for name, data in files.items():
        require((out / name).read_bytes() == data, "交付元数据不符")
    count = sources(out / SOURCE, True)
    print(VERSION, "源码文件", count, "本机交付项", len(FILES)+1, "已逐项复核")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("build", type=Path)
    cli.add_argument("out", type=Path)
    cli.add_argument("--tested", required=True, type=Path, help="实测程序及安装、更新包摘要")
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    prepare(args.build, args.out, args.tested, args.check)
