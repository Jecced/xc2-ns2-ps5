#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""测试公开快照与敏感信息拦截。负例用合成数据，绝不显示实际身份。"""
import sys
import tempfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import public_tree as pub
from check_release import valid_name


def reject(fn):
    try:
        fn()
    except ValueError:
        return
    raise AssertionError("异常输入未被拒绝")


for sample in (b"/h" + b"ome/person/a", b"c:" + b"\\us" + b"ers\\local\\a",
               b"192." + b"168.1.1", b"user@" + b"example.net",
               b"ghp_" + b"A" * 36, b"secret =" + b' "synthetic-only"',
               b"0100000" + b"7" * 25, b"git-lfs." + b"github.com/spec/v1"):
    reject(lambda: pub.scan("test", sample))
for name in ("local/results.md", "d.Lossless.dll.cpp", "key.pem.md", "path.nup.notes.md", "../test.h"):
    assert not valid_name(name)
pub.scan("test", pub.CONTACT.encode())
pub.scan("test", Path(pub.__file__).read_bytes())
pub.scan("test", Path(__file__).read_bytes())
with tempfile.TemporaryDirectory() as d:
    p = Path(d)
    reject(lambda: pub.snapshot(p, "v0.1.0-beta.1"))
    reject(lambda: pub.snapshot(p / "test", "bad"))
    reject(lambda: pub.snapshot(pub.ROOT / "nested-export", "v0.1.0-beta.1"))
print("敏感信息、伪装后缀、输出目录和版本号拒绝测试通过")
