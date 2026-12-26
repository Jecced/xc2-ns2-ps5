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
               b"F" + b":/personal", b"AA:"*5 + b"12", b"12345678-" + b"1234-"*3 + b"1234567890ab",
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
# 仅用临时本地仓库校验远端地址的读写边界，不访问网络。
with tempfile.TemporaryDirectory() as d:
    p = Path(d)
    pub.git(p, "init", "--quiet", "--initial-branch=main", "--template=")
    pub.git(p, "config", "--local", "core.autocrlf", "false")
    (p / "about.md").write_text("ok\n", encoding="utf-8", newline="\n")
    pub.git(p, "add", "--", "about.md")
    identity = {f"GIT_{role}_{key}": val for role in ("AUTHOR", "COMMITTER")
                for key, val in (("NAME", pub.NAME), ("EMAIL", pub.CONTACT))}
    pub.sp.run(["git", "-C", str(p), "commit", "-q", "-m", "临时样本"], check=True,
               env={**pub.os.environ, **identity})
    expected = pub.audit(p)
    origin = "git@" + "github.com:example/fixture.git"
    pub.git(p, "remote", "add", "origin", origin)
    reject(lambda: pub.audit(p))
    assert pub.audit(p, origin) == expected
    reject(lambda: pub.audit(p, origin.replace("fixture","unrelated")))
    pub.git(p, "remote", "set-url", "--push", "origin", origin.replace("fixture","other"))
    reject(lambda: pub.audit(p, origin))
print("已核验空远端、指定远端和推送地址不一致三类情况")
