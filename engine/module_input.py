# SPDX-License-Identifier: GPL-3.0-or-later
"""在 Linux 构建进程内按需提供程序模块。匿名描述符随上下文关闭。"""
from contextlib import contextmanager, ExitStack
from pathlib import Path
import os
import subprocess
import tempfile


def memory_file(name):
    if hasattr(os, "memfd_create"):
        return os.memfd_create(name)
    # 便携 Python 可能未导出 os.memfd_create，仍可使用宿主 glibc。
    import ctypes
    create = ctypes.CDLL(None, use_errno=True).memfd_create
    create.argtypes = [ctypes.c_char_p, ctypes.c_uint]
    create.restype = ctypes.c_int
    fd = create(name.encode("ascii"), 1)
    if fd < 0:
        raise OSError(ctypes.get_errno(), "memfd_create")
    return fd


class Modules:
    def __init__(self, path, stack):
        self.stack = stack
        self.files = {}
        self.source = stack.enter_context(path.open("rb"))
        root = Path(__file__).resolve().parent
        with tempfile.TemporaryDirectory() as work:
            helper = Path(work) / "module-index"
            subprocess.run(["c++", "-std=c++20", "-O2", root / "module_index.cpp",
                            root / "pack.cpp", "-o", helper], check=True)
            data = subprocess.check_output([helper, f"/proc/{os.getpid()}/fd/{self.source.fileno()}"],
                                           encoding="utf-8")
        self.table = {name: tuple(map(int, row)) for name, *row in
                      (line.split() for line in data.splitlines())}

    def __truediv__(self, name):
        if name in self.files:
            return self.files[name]
        off, packed, size, codec = self.table[name]
        self.source.seek(off)
        content = self.source.read(packed)
        if len(content) != packed:
            raise ValueError(f"{name} 数据不完整")
        if codec == 1:
            import zstandard as zstd
            declared = zstd.frame_content_size(content)
            if declared not in (-1, size):
                raise ValueError(f"{name} 帧长度不符")
            content = zstd.ZstdDecompressor(max_window_size=8192).decompress(
                content, max_output_size=size, allow_extra_data=False)
        if len(content) != size:
            raise ValueError(f"{name} 解压长度不符")
        handle = self.stack.enter_context(os.fdopen(memory_file(name), "w+b"))
        handle.write(content)
        handle.flush()
        self.files[name] = Path(f"/proc/{os.getpid()}/fd/{handle.fileno()}")
        return self.files[name]


@contextmanager
def module_input(source):
    if source.is_dir():
        yield source
        return
    with ExitStack() as stack:
        yield Modules(source, stack)
