#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""检查误提交、历史文件过滤与本地更新目录。不接触用户的程序或游戏数据。"""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "tools"))
import check_release as check


def reject(call):
    try:
        call()
    except ValueError:
        return
    raise AssertionError("应当拒绝异常输入")


risk = ("save/slot.txt", "save-nup-test/account/x.meta", "save-any/a.cpp", "a.sav",
        "log.log.prev", "logs/a.txt", "cmd_input.txt", "snap.flag", "exit.flag", "input.nup",
        "input.nup.home/icon0.png", "nup-runtime-v1.tested-286/part-99", "pipeline_cache.bin.xc2-v1",
        "native-run-1/hello.py", "shader_cache/programs.bin", "radv-shader-cache/mesa_cache.idx",
        "shader-nup-0/spirv/results.tsv", "old.profdata", "field.profraw", "a.elf", "a.nxobj",
        "a.nxobj.part.aB4g65", "hello.trial", "xc2ns2.ini", "xc2ns2.ini.pre", "network.fgw",
        "art-v1.bin", "lsfg_spirv.cache", "sce_sys/param.json", "logs/boot.md", "keys/key.c",
        "PPSA89202/README.md", "user/layout-v1", "user/options.md", "cache/example.cpp",
        ".user-import-123-0/file.md", "save.xc2-history/first/index.md", "manual.xc2save")
for path in risk:
    assert not check.valid_name(path), path
if (root / ".git").exists():
    result = subprocess.run(["git", "check-ignore", "--no-index", "--stdin", "-z"], cwd=root,
                            input=("\0".join((*risk, check.TEMPLATE)) + "\0").encode(), check=True,
                            stdout=subprocess.PIPE)
    assert set(result.stdout.decode().split("\0")[:-1]) == set(risk)
reject(lambda: check.check_data("tools/source.py", b"\x7fELF", False))
reject(lambda: check.check_data("readme.md", b"\0", False))
reject(lambda: check.check_data(check.FONT, b"title", False))
with tempfile.TemporaryDirectory() as tmp:
    work = Path(tmp)
    folder = work / "files"
    (folder / "licenses").mkdir(parents=True)
    for name in (*check.LINK_NOTICES, "ZSTD-LICENSE.txt"):
        (work / name).write_bytes(b"fixture")
    for name, src in check.expected_files(work, work).items():
        (folder / name).write_bytes(src.read_bytes())
    program = folder / "eboot.bin"
    program.write_bytes(b"fixture")
    digest = check.sha(program)
    verify = lambda: check.update_check(folder, digest, work, work)
    verify()
    for filename in check.NOTICE_HASHES:
        f = folder / filename
        saved = f.read_bytes()
        f.unlink()
        reject(verify)
        f.write_bytes(saved[:12])
        reject(verify)
        reject(lambda: check.check_data(filename, b"wrong notice", False))
        f.write_bytes(saved)
    for name in ("bad.log", "input.nup", "licenses/user.sav", "sce_sys", "cmd_input.txt"):
        extra = folder / name
        extra.write_bytes(b"unexpected")
        reject(verify)
        extra.unlink()
    ini = folder / "xc2ns2.ini"
    ini.write_bytes(b"[fs]\nsave_dir=test\n")
    reject(lambda: check.template_check(ini))
    ini.write_text((root / check.TEMPLATE).read_text(encoding="utf-8") + "bench_enabled = true\n", encoding="utf-8")
    reject(lambda: check.template_check(ini))
    reject(verify)
    ini.unlink()
    reject(verify)
    ini.write_bytes((root / check.TEMPLATE).read_bytes())
    if os.name == "posix":
        program.unlink()
        program.symlink_to(work / check.LINK_NOTICES[0])
        reject(verify)
        program.unlink()
        os.link(work / check.LINK_NOTICES[0], program)
        reject(verify)
        program.unlink()
    program.write_bytes(b"different")
    reject(verify)
print(f"通过 {len(risk)} 类私有文件、安装模板替换、多余文件和程序摘要检查")
