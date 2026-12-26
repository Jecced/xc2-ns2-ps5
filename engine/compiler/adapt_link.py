#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""在构建目录适配 Savage Wind ps5-v0.2.1 的链接器，保留原解析、重定位和失败回收路径。"""
import hashlib
import sys
from pathlib import Path


FILES = {
    "gamecode_link.c": "2e374324b3f5adabb9251fcc3896cee8cb07a94b3a29a8b882eea721ff55abae",
    "gamecode_link.h": "d2e7231a15ee178159095e92a195baa253dad6b79a0b7c1efbd85435b354285a",
    "gamecode_exports.h": "1b3f8e9a0de37e8d2cb1976957269a0addb78b460a28f7f6969c81cd5cde8ea9",
}

# 所有定义必须有界且属于已分配的节。只公开最终胜出的强符号，回调失败即放弃整个映像。
VISIT = """
    for (size_t i = 0; i < l.def_capacity; ++i) {
        Definition *d = &l.defs[i];
        if (!d->name) continue;
        const LinkObject *o = &l.objects[d->object];
        const Elf64_Sym *s = &o->symbols[d->symbol];
        if (d->weak || s->st_shndx >= o->section_count || !s->st_size) {
            fail(&l, "invalid native definition %s", d->name);
            goto done;
        }
        const Elf64_Shdr *sec = &o->sections[s->st_shndx];
        const int code = !!(sec->sh_flags & SHF_EXECINSTR);
        GameLinkTarget target;
        uintptr_t address;
        if (!(sec->sh_flags & SHF_ALLOC) || (code && (sec->sh_flags & SHF_WRITE)) ||
            ELF64_ST_TYPE(s->st_info) != (code ? STT_FUNC : STT_OBJECT) ||
            s->st_value > sec->sh_size || s->st_size > sec->sh_size - s->st_value ||
            !symbol_target(&l, d->object, d->symbol, &target) ||
            !resolve_target(&l, image, target, &address) ||
            !address || s->st_size > UINTPTR_MAX - address ||
            !visitor(context, d->name, address, s->st_size, code)) {
            fail(&l, "invalid native symbol %s", d->name);
            goto done;
        }
    }
"""


def once(text, key, new):
    if text.count(key) != 1:
        raise ValueError(f"链接器结构变化 {key}")
    return text.replace(key, new)


def prepare(source, output):
    if output.resolve() == source.resolve() or output.resolve().is_relative_to(Path(__file__).resolve().parents[2]):
        raise ValueError("请使用仓库外的独立构建目录")
    files = {}
    for name, digest in FILES.items():
        raw = (source / name).read_bytes()
        if hashlib.sha256(raw).hexdigest() != digest:
            raise ValueError(f"链接器文件版本不一致 {name}")
        text = raw.decode("utf-8")
        if name != "gamecode_exports.h":
            prefix = "int xc_gamecode_link(XCLinkVisitor visitor, void *context, "
            if name.endswith(".h"):
                prefix = "typedef int (*XCLinkVisitor)(void *, const char *, uintptr_t, size_t, int);\n" + prefix
            text = once(text, "int gamecode_link(", prefix)
        if name.endswith(".c"):
            text = once(text, "if (!image || !allocator ||", "if (!visitor || !image || !allocator ||")
            # 前段代码和只读常量、中段可写数据、尾段 GOT 及跳板分居不同的 16 KiB 页。
            # 用一个地址范围完成全部重定位，避免 PC32 横跨相距超过 2 GiB 的双视图。
            anchor = "        size_t extent = l.size - category_start;"
            text = once(text, anchor, """        if (category == 1 && !align_size(&l.size, 16384)) {
            fail(&l, "read-only extent overflow");
            goto done;
        }
""" + anchor)
            text = once(text, "if (!align_size(&l.size, 8) || l.got_reserved",
                        "if (!align_size(&l.size, 16384) || l.got_reserved")
            anchor = "                if (classify(s) != category)"
            text = once(text, anchor, """                if ((s->sh_flags & (SHF_EXECINSTR | SHF_WRITE)) ==
                    (SHF_EXECINSTR | SHF_WRITE) ||
                    (s->sh_type == SHT_NOBITS && (s->sh_flags & SHF_EXECINSTR))) {
                    fail(&l, "invalid executable section flags");
                    goto done;
                }
""" + anchor)
            mark = "    image->thunk_count = l.thunk_used;"
            text = once(text, mark, VISIT + mark)
        files[name] = text
    output.mkdir(parents=True, exist_ok=True)
    for name, data in files.items():
        (output / name).write_text(data, encoding="utf-8", newline="\n")


if __name__ == "__main__":
    prepare(*map(Path, sys.argv[1:]))
