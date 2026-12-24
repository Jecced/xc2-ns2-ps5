# SPDX-License-Identifier: GPL-3.0-or-later
"""生成不携带游戏动态符号表的过渡模块，保留 ABI 所需的记录数。"""
import re


def omit_symbols(source):
    begin = source.index("static const DynSym syms[] = {")
    end = source.index("static const NxResume resume[]", begin)
    count = source[begin:end].count('\n  { "')
    key = f", syms, {count}, resume,"
    if not count or source.count(key) != 1 or not re.search(r"\n};\n$", source[begin:end]):
        raise ValueError("动态符号表与模块记录数不符")
    return (source[:begin] + source[end:]).replace(key, f", nullptr, {count}, resume,")


def strip_table(path):
    path.write_text(omit_symbols(path.read_text(encoding="utf-8")), encoding="utf-8", newline="\n")
