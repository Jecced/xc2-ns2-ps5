#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""对比合成样本及用户模块内指定分组的编码。只输出统计，不保存游戏代码。"""
import random
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

tool, nx, unit = map(Path, sys.argv[1:4])
sys.path.insert(0, str(nx))
from nxrecomp.lift.a64 import Fn, Unimpl


def samples():
    # 先覆盖栈、零寄存器、跨页偏移、条件码和有符号扩展。
    for word in (0x910043ff, 0x3100041f, 0x51000400, 0xf100043f,
                 0x90ffffe0, 0x10ffffe0, 0x9280001f, 0xf2ffffe1, 0x531f7820,
                 0x9341fc02, 0xb3400c03, 0x93c10040, 0x8b22c420, 0x8b3f63ff,
                 0x8b020020, 0x8a810422, 0xea01001f, 0x92401c20):
        yield 0x1234, word
    for sf in (0, 1):
        for n in range(2):
            for r in range(64):
                for s in range(64):
                    for op in (0x12000000, 0x13000000):
                        yield 0, op | sf << 31 | n << 22 | r << 16 | s << 10 | 32
    rng = random.Random(193)
    for _ in range(50000):
        yield rng.getrandbits(64), (rng.getrandbits(32) & ~0x1e000000) | (rng.choice((5, 8, 9)) << 25)


def compare(name, pairs, output=None):
    oracle = Fn(0, 0, None)
    matched = rejected = errors = 0
    # 分批送入子进程，用匿名临时文件避免对管道同时读写造成死锁。
    with tempfile.TemporaryFile() as batch:
        for pc, word in pairs:
            batch.write(f"{pc:x} {word:x}\n".encode())
        batch.seek(0)
        with subprocess.Popen([tool], stdin=batch, stdout=subprocess.PIPE) as proc:
            for line, (pc, word) in zip(proc.stdout, pairs, strict=True):
                actual = line.decode().rstrip("\n")
                if not actual:
                    rejected += 1
                    if output is not None and matched < 18:
                        raise ValueError("固定测试向量未覆盖")
                    continue
                try:
                    expected = oracle.lift(word, pc)
                except Unimpl:
                    expected = None
                if actual != expected:
                    errors += 1
                    if name == "synthetic" and errors <= 3:
                        print(hex(word), repr(expected), repr(actual))
                if output is not None and matched < 128:
                    output.write(f'extern "C" void integer_{matched}(Ctx* c) {{ {actual} }}\n')
                matched += 1
            if proc.wait():
                raise RuntimeError("C++ 转换进程失败")
    print(name, "emitted", matched, "rejected", rejected, "different", errors, flush=True)
    if errors or not matched:
        raise ValueError("对照失败")
    return matched, rejected


with unit.open("x", encoding="utf-8", newline="\n") as out:
    compare("synthetic", list(samples()), out)

if len(sys.argv) == 5:
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "engine"))
    from check_title import profile
    from module_input import module_input
    from nxrecomp.image import Image
    ids, modules = profile(nx / "games/xc2ns2/config.py")
    total = excluded = 0
    with module_input(Path(sys.argv[4])) as source:
        for name, base in modules:
            raw = (source / name).read_bytes()
            if raw[:4] != b"NSO0" or raw[64:84].hex().lower() != ids[name].lower():
                raise ValueError("模块版本错误")
            image = Image.from_nso(raw, base)
            start, size = image.text
            text = memoryview(image.mem)[start:start + size]
            pairs = [(base + start + i * 4, w) for i, (w,) in enumerate(struct.iter_unpack("<I", text))
                     if (w >> 25) & 15 in (5, 8, 9)]
            good, bad = compare(name, pairs)
            total += good
            excluded += bad
            del text, pairs, image, raw
    print("total", total, "rejected", excluded)
