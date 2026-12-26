#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""仅供私有目录内生成对照。使用汇编器核对的独立期望值补充旧版缺少的语义。"""
from pathlib import Path
import sys

auth = {
    0xd503237f: "c->x[30] = xc_pacibsp(c->x[30], c->x[31]);",
    0xd50323ff: "c->x[30] = xc_autibsp(c->x[30], c->x[31]);",
    0xd65f0fff: "return xc_retab(c->x[30], c->x[31]);",
}


events = {
    0xd50320bf: "xc_local_event(true);",
    0xd503205f: "if (!xc_local_event(false)) nx_spin_hint(1);",
    0xd50b7e2a: "__builtin_ia32_clflush((const void*)c->x[10]);",
    0xd50b752a: "__builtin_ia32_clflush((const void*)c->x[10]);",
}
extended = auth | events


def build():
    nx, source, sites, output = map(Path, sys.argv[1:])
    root = Path(__file__).resolve().parents[1]
    if output.resolve().is_relative_to(root):
        raise ValueError("参考输出必须位于仓库外")
    output.mkdir(mode=0o700)
    sys.path[:0] = [str(nx), str(root / "engine")]
    from check_title import profile
    import native_sites
    from nxrecomp import program
    original = program.Lifter.lift

    def checked(self, word, pc):
        if word in extended:
            return extended[word]
        return original(self, word, pc)

    program.Lifter.lift = checked
    program.TAILS += ("return xc_retab(",)
    ids, modules = profile(nx / "games/xc2ns2/config.py")
    for index, (name, base) in enumerate(modules):
        path = source / name
        if path.read_bytes()[64:84].hex() != ids[name].lower():
            raise ValueError("不匹配的模块")
        site = sites / f"sites-{name}.txt"
        spec = dict(kind="nso", path=str(path), name=name, base=base, game="xc2ns2",
                    patches=None, sites=str(site) if site.is_file() else None, index=index)
        program.lift_module(spec, str(output / name), jobs=3)
        if name == "main":
            native_sites.adapt(output / name)


if __name__ == "__main__":
    build()
