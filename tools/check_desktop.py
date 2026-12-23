# SPDX-License-Identifier: GPL-3.0-or-later
"""检查 XC2 本地桌面素材和可选的系统登记快照。只读，不连接主机。"""
import argparse
import json
from pathlib import Path
import re
import sqlite3
import struct

TITLE = "PPSA89202"
PIC = f"/user/app/{TITLE}/sce_sys/pic0.dds"


def check_files(folder):
    meta = json.loads((folder / "param.json").read_text(encoding="utf-8"))
    if meta["titleId"] != TITLE or not meta["attribute3"] & 0x400000:
        raise ValueError("请核对 XC2 标题 ID 和背景标志位")
    with (folder / "icon0.png").open("rb") as f:
        if f.read(8) != bytes.fromhex("89504e470d0a1a0a"):
            raise ValueError("图标不是 PNG")
    for name in ("pic0.dds", "pic1.dds"):
        path = folder / name
        with path.open("rb") as f:
            header = f.read(148)
        if (header[:4] != b"DDS " or header[84:88] != b"DX10"
                or struct.unpack_from("<II", header, 12) != (2160, 3840)
                or int.from_bytes(header[128:132], "little") != 98
                or path.stat().st_size < 148 + 3840 * 2160):
            raise ValueError(f"{name} 与已验证的 4K BC7 格式不符")


def check_registration(snapshot):
    db = sqlite3.connect(snapshot.resolve().as_uri() + "?mode=ro&immutable=1", uri=True)
    try:
        db.execute("PRAGMA query_only=ON")
        row = db.execute("SELECT pprAttribute3,pic0Info,localConceptId FROM tbl_contentinfo "
                         "WHERE titleId=?", (TITLE,)).fetchone()
        if not row or not (row[0] or 0) & 0x400000:
            raise ValueError("系统未登记标题或仍是旧背景标志")
        paths = [(row[1] or "").split("?")[0]]
        for table, in db.execute("SELECT name FROM sqlite_master WHERE type='table'"):
            if re.fullmatch(r"tbl_concepticoninfo_[0-9]+", table):
                rows = db.execute(f"SELECT pic0Info FROM {table} WHERE localConceptId=?", (row[2],))
                paths.extend((value or "").split("?")[0] for value, in rows)
        if len(paths) < 2 or any(path != PIC for path in paths):
            raise ValueError("内容表或桌面概念表尚未指向 XC2 背景")
    finally:
        db.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sce_sys", type=Path)
    parser.add_argument("--snapshot", type=Path, help="已获授权的独立 app.db 快照")
    args = parser.parse_args()
    check_files(args.sce_sys)
    if args.snapshot:
        check_registration(args.snapshot)
    print("XC2 桌面文件检查通过" + ("，两处背景登记一致" if args.snapshot else ""))
