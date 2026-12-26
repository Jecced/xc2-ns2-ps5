#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""按文件清单分别制作全新安装与合并更新包，解包核验后才交付。"""
import argparse
import hashlib
import json
from pathlib import Path
import tempfile
import zipfile

from check_release import ROOT, expected_files, require, sha, update_check
from managed_home import prepare
from title_art import render

TITLE = "PPSA89202"
VERSION = "v0.1.0-beta.1"
PREFIX = f"xc2-ns2-ps5-{VERSION}"
RUNTIME = "e6ff45d16adf687855cc3b33b0c8a4132b6504360b221e0a34c7e99fb3ba0036"
EXTRA = ("sce_module/libc.prx", "sce_sys/icon0.png", "sce_sys/param.json", "sce_sys/xc2-art.pending")


def metadata():
    obj = {
        "ageLevel": {"default": 0}, "applicationCategoryType": 0, "applicationDrmType": "free",
        "attribute": 536870912, "attribute2": 0, "attribute3": 0x440040, "conceptId": "89202",
        "contentBadgeType": 1, "contentId": "UP9000-PPSA89202_00-XC2NS2PS50000001",
        "contentVersion": "00.001.309", "downloadDataSize": 256,
        "gameIntent": {"permittedIntents": [{"intentType": "launchActivity"}]},
        "localizedParameters": {
            "defaultLanguage": "en-US",
            "zh-Hans": {"titleName": "异度之刃 2 增强版"},
            "zh-Hant": {"titleName": "異度神劍 2 增強版"},
            "en-US": {"titleName": "Xenoblade Chronicles 2 · NS2"},
        },
        "masterVersion": "01.00", "requiredSystemSoftwareVersion": "0x0000000000000000",
        "sdkVersion": "0x0000000000000000", "titleId": TITLE, "versionFileUri": "",
    }
    return (json.dumps(obj, indent=2, ensure_ascii=False) + "\n").encode("utf-8")


def make_home(tmp, runtime):
    require(sha(runtime) == RUNTIME, "运行库与固定平台版本不一致")
    home = tmp / TITLE
    sysdir = home / "sce_sys"
    sysdir.mkdir(parents=True)
    (sysdir / "icon0.png").write_bytes(render())
    (sysdir / "param.json").write_bytes(metadata())
    prepare(home)
    return {EXTRA[0]: runtime, **{rel: home / rel for rel in EXTRA[1:]}}


def program_check(path):
    # 中间文件的符号表不会分发，最终程序仍需单独检查。
    contents = path.read_bytes()
    require(all(tag in contents for tag in (b"PS5 Port Attribution:", b"PS5 Port  |",
                                           b"Official Repo:", b"GPL-3.0-or-later", b".nup")),
            "正式程序缺少界面、日志署名或原包入口标识")
    lower = contents.lower()
    forbidden = (b"/h" + b"ome/", b"/u" + b"sers/", b"\\us" + b"ers\\", b"xc2-private-",
                 b"show_boot_credit", b"##xc3n2_ps5_boot_toast", b"cmd_input.txt", b"bench_switch_fg", b"lossless.dll")
    require(not any(term in lower for term in forbidden) and
            not any(b"/mnt/" + bytes([letter]) + b"/" in lower for letter in range(97, 123)),
            "程序包含开发参数、个人路径或非发布组件")


def inputs(build):
    folder = build / "update" / "files"
    link, compiler = build / "link", build / "native"
    marker = build / "update" / "eboot.sha256"
    require(marker.is_file() and not marker.is_symlink(), "缺少本次封装凭据")
    fields = marker.read_text(encoding="ascii").split()
    require(len(fields) == 2 and fields[1] == "eboot.bin", "程序凭据格式错误")
    update_check(folder, fields[0], link, compiler)
    program_check(folder / "eboot.bin")
    return {name: folder / name for name in [*expected_files(link, compiler), "eboot.bin"]}


def verify(path, files):
    names = {f"{TITLE}/{key}": value for key, value in files.items()}
    with zipfile.ZipFile(path, "r") as z:
        require(not z.comment and z.namelist() == sorted(names), "ZIP 目录顺序、数量或文件名不符")
        for info in z.infolist():
            ref = names[info.filename]
            require(info.file_size == ref.stat().st_size and not info.comment and not info.extra and
                    (info.external_attr >> 16) == 0o100644 and info.compress_type == zipfile.ZIP_DEFLATED,
                    f"ZIP 文件类型或长度不符 {info.filename}")
            digest = hashlib.sha256()
            with z.open(info) as f:
                for data in iter(lambda: f.read(1 << 20), b""):
                    digest.update(data)
            require(digest.hexdigest() == sha(ref), f"ZIP 内容不符 {info.filename}")


def archive(path, files):
    with zipfile.ZipFile(path, "x", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for name, src in sorted(files.items()):
            info = zipfile.ZipInfo(f"{TITLE}/{name}", date_time=(2026, 12, 26, 0, 0, 0))
            info.create_system = 3
            info.external_attr = 0o100644 << 16
            z.writestr(info, src.read_bytes(), compress_type=zipfile.ZIP_DEFLATED, compresslevel=6)
    verify(path, files)


def package(build, out, check_only=False):
    require(not out.is_symlink() and not out.resolve().is_relative_to(ROOT),
            "请使用仓库外的独立输出目录")
    if check_only:
        require(out.is_dir(), "未找到待检查的安装包")
    else:
        require(not out.exists(), "输出目录已存在")
    update = inputs(build)
    require(not any(p.startswith(("sce_sys/", "sce_module/")) for p in update), "更新包内出现初装文件")
    with tempfile.TemporaryDirectory() as work:
        install = {**update, **make_home(Path(work), build / "platform" / "libc.prx")}
        if not check_only:
            out.mkdir(parents=True)
        for label, files in (("update", update), ("install", install)):
            path = out / f"{PREFIX}-{label}.zip"
            if check_only:
                require(path.is_file() and not path.is_symlink(), "缺少压缩包或包含链接")
                verify(path, files)
            else:
                archive(path, files)
            print(f"{label} 已逐项核对 {len(files)} 个文件，压缩后 {path.stat().st_size} 字节")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("build", type=Path)
    cli.add_argument("out", type=Path)
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    package(args.build, args.out, args.check)
