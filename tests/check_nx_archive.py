#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""核对原包两轮生成的目标和登记表。缺入口时保留非零退出码。"""
import argparse
import hashlib
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

from check_nx_objects import audit

modules = "main sdk subsdk0 rtld subsdk1 subsdk2 subsdk3".split()


def report(path):
    results = re.findall(r"^functions=(\d+)/(\d+) instructions=(\d+) units=(\d+) hits=(\d+) bytes=(\d+) "
                         r"tables=(\d+) reused=(\d+) tableBytes=(\d+) total=[0-9.]+ complete=([01])$",
                         path.read_text(encoding="utf-8"), re.M)
    if len(results) != 1:
        raise ValueError("缺少唯一编译结果")
    return tuple(map(int, results[0]))


def check_linkage(work, units):
    for i in range(units):
        path = work / f"part-{i}.o"
        data = path.read_bytes()
        offset, = struct.unpack_from("<Q", data, 40)
        stride, count = struct.unpack_from("<HH", data, 58)
        if stride != 64 or not count or offset + stride * count > len(data):
            raise ValueError(f"{path.name} 节表越界")
        for n in range(count):
            kind, flags = struct.unpack_from("<IQ", data, offset + n * stride + 4)
            if kind in (9, 14, 17) or flags & (0x200 | 0x400):
                raise ValueError(f"{path.name} 包含运行时链接器不支持的节")
        output = subprocess.check_output(["llvm-nm-18", "--extern-only", "--defined-only", "-j", path], text=True)
        if any(not re.fullmatch(r"[fu]_[0-9a-f]+", s) for s in output.splitlines()):
            raise ValueError(f"{path.name} 意外导出了来宾入口以外的定义")
    print(f"运行时链接属性通过，共 {units} 个分片")


def check_engine(work, engine, runtime_link=False):
    subprocess.run(["sha256sum", "-c", "--status", "SHA256SUMS.txt"], cwd=engine, check=True)
    def external(path):
        return set(subprocess.check_output(["llvm-nm-18", "--undefined-only", "-j", path], text=True).splitlines())
    guest = work / "joined.o"
    output = work / "bound.o"
    before = external(guest)
    subprocess.run(["ld.lld-18", "-r", guest, engine / "joined.o", "-o", output], check=True)
    after = external(output)
    incoming = {s for s in before if not re.fullmatch(r"[fu]_[0-9a-f]+", s)}
    required = {"call_indirect", "guest_mrs", "guest_svc", "guest_trap", "host_import", "nx_catch_call",
                "nx_hook_entry", "nx_site_inline", "nx_site_midhook", "stx_diag", "xc_native_caption",
                "xc_voice_cursor", "xc_voice_edge"}
    if runtime_link:
        required.update(("nx_spin_hook", "xc_scene_probe"))
    platform = {"_Unwind_Resume", "__cxa_guard_abort", "__cxa_guard_acquire", "__cxa_guard_release",
                "__emutls_get_address", "__gxx_personality_v0", "abort", "memcpy", "memset",
                "sysctl"}
    if not required <= incoming or required & after or (incoming & after) - platform:
        raise ValueError("引擎宿主引用检查失败")
    if any(s.startswith("nxmod_") for s in after) or not (before-incoming) <= after:
        raise ValueError("引擎错误地引用或提供了个人模块")
    print(f"引擎绑定 {len(incoming-after)} 项，生成代码尚需系统或运行库 {len(incoming & after)} 项")


def check(directory, runtime, independent=None, engine=None, update=False, runtime_link=False):
    first, second = (report(directory / f"{n}.log") for n in (1, 2))
    if update:
        previous = report(directory / "0.log")
        if (previous[0] >= first[0] or previous[1] != first[1] or not 0 < first[4] < first[3] or
                first[4] > previous[3] or previous[6] != first[7] or first[7] != len(modules)):
            raise ValueError("增量验证要求新增入口、复用旧分片和全部登记表")
    elif first[4] or first[7]:
        raise ValueError("冷启动不允许复用已有产物")
    if (first[6] != len(modules) or second[4] != first[3] or
            second[7] != len(modules) or first[:4] != second[:4] or first[5:7] != second[5:7] or first[8:] != second[8:]):
        raise ValueError("两次转换结果不一致")
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        total = 0
        for i, name in enumerate(modules):
            data = (directory / f"{name}.trial").read_bytes()
            obj = data[64:]
            if hashlib.sha256(obj).digest() != data[32:64] or not obj.startswith(b"\x7fELF\x02\x01"):
                raise ValueError("登记缓存内容错误")
            if independent and obj != (independent / f"{name}.o").read_bytes():
                raise ValueError("原包登记表和独立参考不一致")
            path = work / f"{name}.o"
            path.write_bytes(obj)
            total += len(obj)
            names = subprocess.check_output(["llvm-nm-18", "--format=posix", path], text=True)
            defs = {line.split()[0] for line in names.splitlines() if line.split()[1] in ("R", "D")}
            expected = {f"xc_native_fns_{i}", f"xc_native_abi_{i}"}
            if re.search(r"^u_[0-9a-f]+ U", names, re.M):
                expected.add(f"xc_native_resume_{i}")
            if defs != expected:
                raise ValueError("模块 ABI 或表索引不符")
        if total != first[8]:
            raise ValueError("登记表总长度不符")
        print(f"七张原包登记表校验通过，共 {total} 字节")
        missing = audit(directory, link=(work, runtime), registry=work, incremental=update)
        if runtime_link:
            check_linkage(work, first[3])
        if engine:
            check_engine(work, engine, runtime_link)
        if bool(first[9]) == missing:
            raise ValueError("完整性标志与实际未解析引用冲突")
        return int(missing)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("runtime", type=Path)
    parser.add_argument("independent", type=Path, nargs="?")
    parser.add_argument("engine", type=Path, nargs="?")
    parser.add_argument("--update", action="store_true")
    parser.add_argument("--runtime-link", action="store_true", help="核对引擎自旋回调和运行时可链接节")
    sys.exit(check(**vars(parser.parse_args())))
