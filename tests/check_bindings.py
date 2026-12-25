#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""报告所有不一致，不使用参考表修补新程序。"""
import csv
import sys


def load(path):
    with open(path, encoding="utf-8", newline="") as stream:
        rows = {}
        for r in csv.DictReader(stream, delimiter="\t"):
            if r.get("status", "ok") != "ok":
                continue
            key = r["hash"]
            if key in rows and r["resources"] != rows[key]:
                raise ValueError("同一程序的资源不一致")
            rows[key] = r["resources"]
        if len(rows) != 12137:
            raise ValueError("有效程序数量错误")
        return rows


def compare(new, old):
    if new.keys() != old.keys():
        raise ValueError("程序集合不一致")
    exact = reordered = different = 0
    for key, result in new.items():
        if result == old[key]:
            exact += 1
            continue
        def split(row):
            items = row.split()
            return (sorted(t for t in items if not t.startswith("sb[")),
                    sorted(t.split("=")[0] for t in items if t.startswith("sb[")),
                    sorted(t.split("=")[1] for t in items if t.startswith("sb[")))
        if split(result) == split(old[key]):
            reordered += 1
        else:
            different += 1
    print(f"资源记录相同 {exact}，顺序或存储槽对应关系变化 {reordered}，其他差异 {different}")
    return exact == len(old)


if __name__ == "__main__":
    sys.exit(0 if compare(load(sys.argv[1]), load(sys.argv[2])) else 1)
