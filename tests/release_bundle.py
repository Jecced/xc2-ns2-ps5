#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""校验交付白名单、实测身份、摘要和源码归档。"""
import sys
import tempfile
from pathlib import Path
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import release_bundle as bundle


def reject(call):
    try:
        call()
    except ValueError:
        return
    raise AssertionError("错误接受未实测或被修改的文件")


with tempfile.TemporaryDirectory() as work:
    root = Path(work)
    expected = {name: "a"*64 for name in (*bundle.ZIP_NAMES, "eboot.bin")}
    src = root / "tested.sha256"
    rows = [f"{v}  {n}\n" for n, v in expected.items()]
    src.write_bytes("".join(rows).encode("ascii"))
    bundle.receipt(src, expected)
    for wrong in (rows[:-1], [rows[0], rows[0], rows[2]], [rows[0],rows[1],rows[2].replace("a","b")]):
        src.write_bytes("".join(wrong).encode("ascii"))
        reject(lambda: bundle.receipt(src, expected))
    out = root / bundle.VERSION
    out.mkdir()
    for name in bundle.FILES:
        (out / name).write_bytes(b"fixture")
    sums = "".join(f"{bundle.sha(out / name)}  {name}\n" for name in sorted(bundle.FILES))
    (out / bundle.SUMS).write_bytes(sums.encode("ascii"))
    bundle.checksum(out)
    extra = out / "surprise"
    extra.write_bytes(b"unexpected")
    reject(lambda: bundle.checksum(out))
    extra.unlink()
    (out / bundle.NOTES).write_bytes(b"wrong")
    reject(lambda: bundle.checksum(out))
    if (bundle.ROOT / ".git").exists():
        path = root / "source.zip"
        count = bundle.sources(path, False)
        assert count == len(list(bundle.records(bundle.ROOT,"HEAD")))
        with zipfile.ZipFile(path, "a") as z:
            z.writestr("additional", b"test")
        reject(lambda: bundle.sources(path, True))
print("已拒绝实测清单缺失、重复、版本不符、交付目录夹带和源码被修改")
