#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""检查主机独立编译版的代码入口和引擎。此项检查不读取游戏包或玩家缓存。"""
import argparse
import re
from pathlib import Path
from check_title import check_instrumentation, require
from elftools.elf.elffile import ELFFile


# 不能仅凭链接入口判断是否含运行时测试路径。这里检查最终 ELF 的已分配只读段。
DEV_MARKERS = (b"cmd_input.txt", b"/snap.flag", b"/exit.flag", b"XC2_PRESS", b"XC2_ROUTE",
               b"XC2_PAD_ALL", b"XC2_PAD_SWAP", b"XC2_TRACE_LAUNCHER", b"XC2_SETTINGS_SCAN",
               b"bench_switch_fg", b"pace_trace", b"bench_enabled", b"temporal_probe",
               b"XC2_TURN_RUN", b"turn_images", b"turn.bin", b"turn.flip", b"turn.cpu",
               b"shot_frames", b"text range read event=bf01220100", b"NAV map=%u", b"world time/weather debug hook armed")


def check(path, bench=False, build_root=(), developer=False):
    with path.open("rb") as f:
        elf = ELFFile(f)
        require(elf["e_machine"] == "EM_X86_64" and elf["e_type"] == "ET_DYN", "标题架构错误")
        symbols = elf.get_section_by_name(".symtab")
        require(symbols is not None, "缺少用于检查的静态符号表")
        require(not bench or developer, '自动操作要求开发构建')
        check_instrumentation(elf, symbols, bench, False)
        markers = set()
        # 只检查会一起打包的常量。未封装 ELF 的本地符号表不进入主机程序。
        roots = [str(p.resolve()).rstrip("/").encode("utf-8") + b"/" for p in build_root]
        for section in elf.iter_sections():
            if section.name.startswith(".rodata") and section["sh_flags"] & 2:
                contents = section.data()
                require(b"show_boot_credit" not in contents, "程序含已移除的署名覆盖选项")
                markers.update(key for key in DEV_MARKERS if key in contents)
                require(not any(root in contents for root in roots), "主机程序常量含本机构建路径")
        if developer:
            require(b"cmd_input.txt" in markers and b"bench_switch_fg" in markers, "缺少开发版标记")
        else:
            require(not markers, f"正式程序含测试控制 {sorted(markers)}")
        require(not any(s.name and s["st_shndx"] != "SHN_UNDEF"
                        for s in elf.get_section_by_name(".dynsym").iter_symbols()), "意外的动态导出")
        defs = {s.name for s in symbols.iter_symbols() if s.name and s["st_shndx"] != "SHN_UNDEF"}
        reject = re.compile(r"(?:[fu]_[0-9a-f]{8,}|nxmod_.*|xc_native_(?:abi|fns|resume)_\d+)$")
        require(not any(reject.fullmatch(n) for n in defs), "发现静态游戏代码或登记表")
        imports = {s.name for s in symbols.iter_symbols() if s["st_shndx"] == "SHN_UNDEF"}
        require("sysctl" in imports and "sceRandomGetRandomNumber" not in imports, "主机随机源依赖错误")
        require("destroy_mspace" not in defs | imports, "堆可能提前销毁，不能登记为进程常驻堆")
        required = {"main", "xc2_rt_main", "xc2_rt_build_stamp", "xc2_rt_set_modules", "xc2_native_nup_only",
                    "__wrap_create_mspace", "create_mspace", "mspace_trim", "mspace_mallopt",
                    "xc_gamecode_link", "ps5_exec_alloc", "ps5_exec_protect", "ps5_exec_free",
                    "LLVMInitializeX86Target",
                    "shaderc_compile_into_spv", "maxwell_translate", "xc_encoder_ZSTD_compress",
                    "xc_voice_edge", "xc_voice_cursor", "xc_native_caption", "xc_stg", "xc_scene_probe",
                    "xc_metadata_pc", "xc_pauth_init", "xc_pacibsp", "xc_autibsp", "xc_retab",
                    "_binary_headers_cpp_start", "_binary_headers_cpp_end"}
        require(any(s.name=="xc2_native_nup_only" and s["st_info"]["bind"]!="STB_WEAK"
                    for s in symbols.iter_symbols()), "缺少独立原包目录选择器")
        require(not required - defs, f"缺少启动或运行时接口 {sorted(required - defs)}")
        for label in ("compile_archive", "prepare_shaders", "make_shader_info", "xc3n2_ps5_writable_root"):
            require(any(label in name for name in defs), f"未找到 {label}")
        print(f"主机独立启动入口通过，静态来宾入口 0，开发工具 {int(developer)}，自动操作 {int(bench)}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("path",type=Path)
    parser.add_argument("--bench",action="store_true")
    parser.add_argument("--developer",action="store_true")
    parser.add_argument("--build-root", type=Path, action="append", default=[])
    check(**vars(parser.parse_args()))
