#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""在私有临时目录模拟着色器目录耗尽、损坏、中断以及混入用户文件。"""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile
import time


def exercise(driver: Path, nup: Path, source: Path):
    with tempfile.TemporaryDirectory(prefix="recovery-", dir=driver.parent) as tmp:
        root = Path(tmp)
        old = int(time.time()) - 2 * 86400
        for n in range(16):
            path = root / f"shader-nup-{n}"
            path.mkdir()
            (path / "keep").write_text("用户数据", encoding="utf-8")
        for i in range(64):
            (root / f"shader-nup-16.part.{i}").mkdir()
        for i in (0, 1, 2):
            path = root / f"shader-nup-{i}"
            if i != 1:
                (path / "keep").unlink()
            shutil.copytree(source, path, dirs_exist_ok=True)
            data = bytearray((path / "source.bin").read_bytes())
            data[8 if i == 2 else -1] ^= 1
            (path / "source.bin").write_bytes(data)
            for item in path.rglob("*"):
                if item.is_file():
                    os.utime(item, (old, old))
        for mode in ("cold", "warm"):
            subprocess.run([driver, nup, root, mode], check=True)
            assert not (root / "shader-nup-0").exists()
            assert (root / "shader-nup-1/keep").read_text(encoding="utf-8") == "用户数据"
            assert (root / "shader-nup-1/spirv.preload.pack").is_file()
            assert (root / "shader-nup-2/source.bin").is_file()
            assert (root / "shader-nup-2/spirv.preload.pack").is_file()
            for item in ("source.bin", "programs.bin", "spirv/results.tsv", "spirv.preload.pack"):
                with (source / item).open("rb") as left, (root / "shader-nup-16" / item).open("rb") as right:
                    while True:
                        block = left.read(1 << 20)
                        assert block == right.read(1 << 20)
                        if not block:
                            break
        print("通过 16 个旧目录及 64 个临时目录占位测试。仅回收已证实损坏且无杂项的同源旧目录。")


if __name__ == "__main__":
    exercise(*(Path(a).resolve(strict=True) for a in sys.argv[1:]))
