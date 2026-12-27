# SPDX-License-Identifier: GPL-3.0-or-later
"""构建时只读开源移植项目的回调位置定义。输出 C++ 头，不读游戏或转换结果。"""
import hashlib
import json
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / "engine"))
from assist_sites import EXPECTED
import native_sites

profiles = {
    "main": (0, "98a6d5280de7954d5f5f3e871c7c05459710a334e2759cbe27b1b1732ec0a142"),
    "sdk": (1, "ec7ae231c545e5b25b86332bf59a6b46eaf372f1e02f2bf1fd567f4c57def39b"),
    "rtld": (3, "0511504937c897b30a6099d38f9f990cef68985babac98f26a0c42c5488dc51d"),
}
fields = dict(entryhook="entry", inline="before", midhook="middle", noinline="noinline")


def caption_rules():
    # 只内置回调、位置和期望摘要。匹配用的指令文本由主机现场转换产生。
    table = (
        (native_sites.window, ((0x480010, off) for off in (0x480048, 0x480328, 0x4801e8, 0x480318))),
        (native_sites.layout, ((0x77b8a0, off) for off in (0x77b8f8, 0x77b918, 0x77b978))),
        (native_sites.post_window, [(0x480360, 0x480424)]),
        (native_sites.voice, [(0x10e1c0, 0x10e6e0)]),
        (native_sites.voice_sites_text, [(0x113520, 0x1136ec), (0x113520, 0x113758), (0x112880, 0x112ac4)]),
    )
    yield '        sites.cue=' + json.dumps(native_sites.ISSUE) + ';'
    for method, locations in table:
        changes = []
        method(None, lambda _, key, result: changes.append((key, result)))
        for (fn, pc), (key, result) in zip(locations, changes, strict=True):
            before, original, after = result.partition(key)
            if bool(original) == (pc == 0x77b8f8):
                raise ValueError("字幕回调与位置不符")
            length = key.count("\n") + 1
            values = ",".join(str(v) for v in hashlib.sha256(key.encode()).digest())
            yield (f"        sites.captions[0x{fn:x}].push_back({{0x{pc:x},{length},{{{values}}},"
                   f"{json.dumps(before)},{json.dumps(after)},{str(bool(original)).lower()}}});")


def build(source):
    rows = ['#pragma once', '#include "lift.hpp"', '#include <stdexcept>', 'namespace xc::compiler {',
            'inline NativeSites embedded_sites(unsigned index) {', '    NativeSites sites;', '    switch(index) {']
    for name, (index, digest) in profiles.items():
        text = (source / f"sites-{name}.txt").read_text(encoding="utf-8")
        lines = sorted(" ".join(row.split()) for line in text.splitlines() if (row := line.split("#")[0].strip()))
        # 只接受原始清单或本版 assist_sites.prepare 完整追加的清单。
        extra = {f"inline {0x7100000000 + off:x}" for off in EXPECTED} if name == "main" else set()
        if extra and extra.issubset(lines):
            for entry in extra:
                lines.remove(entry)
        if hashlib.sha256("\n".join(lines).encode()).hexdigest() != digest:
            raise ValueError(f"{name} 上游回调列表与固定版本不符")
        rows.append(f"    case {index}:")
        for line in sorted(set(lines) | extra):
            kind, value = line.split()
            addr = int(value, 16)
            if not 0 < addr < 2**64 or addr % 4:
                raise ValueError("回调地址无效")
            rows.append(f"        sites.{fields[kind]}.insert(0x{addr:x}ULL);")
        if name == "main":
            # 3.0.1 主循环取回步长后、提交给更新器之前。其他计时和音视频不经过该点。
            rows.append("        sites.before.insert(0x7100be517cULL);")
            rows.extend(caption_rules())
            for pos, expected in EXPECTED.items():
                values = ",".join(str(v) for v in bytes.fromhex(expected))
                rows.append(f"        sites.assist.emplace(0x{pos:x}ULL,NativeSites::Hash{{{values}}});")
        rows.append("        break;")
    rows.extend(['    case 2: case 4: case 5: case 6: break;',
                 '    default: throw std::invalid_argument("invalid module index");',
                 '    }', '    return sites;', '}', '}', ''])
    return "\n".join(rows)


if __name__ == "__main__":
    source, output = (Path(s).resolve() for s in sys.argv[1:])
    if output.is_relative_to(root) or output.is_relative_to(source):
        raise ValueError("输出必须位于仓库和输入目录以外")
    result = build(source)
    with output.open("x", encoding="utf-8", newline="\n") as f:
        f.write(result)
