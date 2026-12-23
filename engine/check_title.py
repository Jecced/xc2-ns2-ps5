#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""在部署前校验链接后的 XC2 标题、游戏模块和着色器包。仅打开用户指定的本地输入。"""
import argparse
import ast
from pathlib import Path
import struct
from module_input import module_input
from elftools.elf.elffile import ELFFile


def require(ok, message):
    if not ok:
        raise ValueError(message)


def profile(path):
    tree = ast.parse(path.read_text(encoding="utf-8"))
    cls, = (c for c in tree.body if isinstance(c, ast.ClassDef) and c.name == "Config")
    values = {n.targets[0].id: n.value for n in cls.body
              if isinstance(n, ast.Assign) and isinstance(n.targets[0], ast.Name)}
    ids = ast.literal_eval(values["build_ids"])
    modules = [(ast.literal_eval(c.args[0]), ast.literal_eval(c.args[1]))
               for c in values["modules"].elts]
    require(len(ids) == len(modules) == 7 and set(ids) == {x for x, _ in modules}, "需要完整七模块配置")
    return ids, modules


def check_game(elf, exefs, config):
    ids, modules = profile(config)
    meta = (exefs / "main.npdm").read_bytes()
    require(meta[:4] == b"META", "缺少 NPDM 标头")
    aci, = struct.unpack_from("<I", meta, 0x70)
    require(meta[aci:aci + 4] == b"ACI0" and
            struct.unpack_from("<Q", meta, aci + 16)[0] == 0x0400E95004038001, "需要增强版 Program 1")
    with elf.open("rb") as f:
        image = ELFFile(f)
        require(image["e_machine"] == "EM_X86_64" and image["e_type"] == "ET_DYN", "标题架构或链接模式不符")
        symbols = image.get_section_by_name(".symtab")
        require(symbols is not None, "请提供保留符号表的链接产物")
        exports = [s.name for s in image.get_section_by_name(".dynsym").iter_symbols()
                   if s.name and s["st_shndx"] != "SHN_UNDEF"]
        require(not exports, f"发现未隐藏的导出 {exports[:5]}")

        def read_symbol(name, size):
            found = symbols.get_symbol_by_name(name) or []
            require(len(found) == 1 and found[0]["st_size"] == size, f"符号缺失或布局变化 {name}")
            s = found[0]
            section = image.get_section(s["st_shndx"])
            f.seek(section["sh_offset"] + s["st_value"] - section["sh_addr"])
            return f.read(size)

        for index, (name, addr) in enumerate(modules):
            with (exefs / name).open("rb") as src:
                header = src.read(0x100)
            require(header[:4] == b"NSO0" and header[64:84].hex().upper() == ids[name].upper(),
                    f"{name} 构建标识不符")
            label = "nxmod_" + name
            abi, = struct.unpack("<I", read_symbol(label + "_abi", 4))
            _, idx, base, end, _, count = struct.unpack_from("<QI4xQQQi", read_symbol(label, 88))
            text, = struct.unpack_from("<I", header, 0x18)
            require(abi == 3 and idx == index and addr == base and end - base == text and count > 0,
                    f"{name} ABI、索引、地址或代码长度不符")
            print(name, "ABI", abi, "functions", count)


def check_pack(path):
    import zstandard
    rows = {}
    with (path / "spirv/results.tsv").open(encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\n")
            if line and not line.startswith("hash\t"):
                key = line.split("\t", 1)[0].encode()
                require(key not in rows or rows[key] == line, "着色器记录冲突")
                rows[key] = line
    blob = (path / "spirv.preload.pack").read_bytes()
    magic, version, count, offset = struct.unpack_from("<8sIIQ", blob)
    require(magic == b"NXSPACK1" and version == 1 and count >= 12137 and
            offset >= 32 and offset + 40 * count <= len(blob), "预加载包缺失或截断")
    decoder = zstandard.ZstdDecompressor()
    visited = set()
    for i in range(count):
        key, checksum, start, size, length = struct.unpack_from("<16sQQII", blob, offset + 40 * i)
        require(key in rows and key not in visited and 32 <= start < start + size <= offset, "索引异常")
        visited.add(key)
        actual = 0xcbf29ce484222325
        for c in rows[key].encode():
            actual = ((actual ^ c) * 0x100000001b3) & 0xffffffffffffffff
        require(actual == checksum, "资源表和着色器包不匹配")
        mod = decoder.decompress(blob[start:start + size], max_output_size=length)
        require(len(mod) == length and mod[:4] == bytes.fromhex("03022307"), "SPIR-V 内容异常")
    print("verified shader entries", count)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("elf", type=Path)
    ap.add_argument("exefs", type=Path)
    ap.add_argument("config", type=Path)
    ap.add_argument("--cache", type=Path)
    args = ap.parse_args()
    with module_input(args.exefs) as source:
        check_game(args.elf, source, args.config)
    if args.cache:
        check_pack(args.cache)
