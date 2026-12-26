#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""在合成数据中测试清单、首次登记和更新隔离。"""
from pathlib import Path
import json
import os
import struct
import sys
import tempfile
import zipfile
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import package_beta as beta


def reject(call):
    try:
        call()
    except ValueError:
        return
    raise AssertionError("不应接受异常归档或占位信息")


with tempfile.TemporaryDirectory() as work:
    root = Path(work)
    home = root / beta.TITLE
    sysdir = home / "sce_sys"
    sysdir.mkdir(parents=True)
    param = sysdir / "param.json"
    png = sysdir / "icon0.png"
    pending = sysdir / "xc2-art.pending"
    icon = beta.render()
    assert icon == beta.render() and icon[16:24] == struct.pack(">II", 512, 512)
    data = beta.metadata()
    assert json.loads(data)["localizedParameters"]["defaultLanguage"] == "en-US"
    param.write_bytes(data)
    png.write_bytes(icon)
    bg = sysdir / "pic1.dds"
    bg.write_bytes(b"custom")
    reject(lambda: beta.prepare(home))
    bg.unlink()
    if os.name == "posix":
        alt = root / "player.png"
        png.rename(alt)
        png.symlink_to(alt)
        reject(lambda: beta.prepare(home))
        png.unlink()
        alt.rename(png)
    beta.prepare(home)
    assert pending.read_bytes() == struct.pack("<8sIIII", b"XC2HOME1", len(data), zlib.crc32(data),
                                                len(icon), zlib.crc32(icon))
    reject(lambda: beta.prepare(home))
    reject(lambda: beta.make_home(root, png))
    reject(lambda: beta.program_check(png))
    sample = root / "synthetic"
    sample.write_bytes(b"PS5 Port Attribution: Official Repo: GPL-3.0-or-later .nup PS5 Port  |")
    beta.program_check(sample)
    base = sample.read_bytes()
    for unexpected in (b"/mnt/" + b"a/staging", b"##xc3n2_ps5_boot_toast"):
        sample.write_bytes(base + unexpected)
        reject(lambda: beta.program_check(sample))
    file_map = {n.relative_to(home).as_posix(): n for n in (param, png, pending)}
    assert set(file_map) == set(beta.EXTRA[1:])
    a, b = root / "a.zip", root / "b.zip"
    beta.archive(a, file_map)
    beta.archive(b, file_map)
    assert a.read_bytes() == b.read_bytes()
    with zipfile.ZipFile(a, "a") as z:
        z.writestr("../escaped.txt", "invalid")
    reject(lambda: beta.verify(a, file_map))
    param.write_bytes(b"changed")
    reject(lambda: beta.verify(b, file_map))
    reject(lambda: beta.package(root, root))
print("已验证自制图标、登记边界、内容篡改、异常路径和归档一致性")
