#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""仅在新制作的 XC2 安装目录标记允许替换的占位素材。不读取 NUP，不携带游戏图。"""
import argparse
import json
from pathlib import Path
import struct
import zlib


def prepare(folder):
    if folder.name != "PPSA89202" or folder.is_symlink() or (folder / "sce_sys").is_symlink():
        raise ValueError("需要 XC2 的独立安装目录")
    meta = folder / "sce_sys"
    for name in ("param.json", "icon0.png"):
        path = meta / name
        if not path.is_file() or path.is_symlink() or path.stat().st_nlink != 1:
            raise ValueError("安装素材必须是独立普通文件")
    data = (meta / "param.json").read_bytes()
    info = json.loads(data.decode("utf-8"))
    if info.get("titleId") != folder.name or not (info.get("attribute3", 0) & 0x400000):
        raise ValueError("标题编号或桌面背景标志不符")
    if len(data) > 65536 or not data:
        raise ValueError("参数文件尺寸异常")
    icon = (meta / "icon0.png").read_bytes()
    if (len(icon) > 2 << 20 or icon[:8] != b"\x89PNG\r\n\x1a\n" or
            icon[16:24] != struct.pack(">II", 512, 512)):
        raise ValueError("需要自制 512×512 PNG 占位图")
    if any((meta / f).exists() or (meta / f).is_symlink()
           for f in ("pic0.dds", "pic1.dds", "xc2-art.pending", "xc2-art.done")):
        raise ValueError("请勿在已有背景的安装目录启用自动替换")
    with (meta / "xc2-art.pending").open("xb") as f:
        f.write(struct.pack("<8sIIII", b"XC2HOME1", len(data), zlib.crc32(data), len(icon), zlib.crc32(icon)))


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folder", type=Path)
    prepare(cli.parse_args().folder)
