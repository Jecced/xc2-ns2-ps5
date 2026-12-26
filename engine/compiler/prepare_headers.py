#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""在构建程序时准备 nxrecomp 的头文件。运行时无需 Python 或 SDK。"""
import sys
from pathlib import Path


def prepare(source):
    # 自旋等待必须读取引擎注册的同一指针。三个私有表的持有函数只改变链接属性，
    # 保留原实现与 C++ 局部静态初始化，避免每个分片生成可合并的弱定义。
    linkages = {
        "inline void (*nx_spin_hook)(int kind) = nullptr;": "extern void (*nx_spin_hook)(int kind);",
        "inline const uint8_t* aes_sbox() {": "static inline const uint8_t* aes_sbox() {",
        "inline const uint8_t* aes_inv_sbox() {": "static inline const uint8_t* aes_inv_sbox() {",
        "inline V128 mix_columns(V128 s, bool inverse) {": "static inline V128 mix_columns(V128 s, bool inverse) {",
    }
    for before, after in linkages.items():
        pattern = "\n" + before + "\n"
        if source.count(pattern) != 1:
            raise ValueError(f"nxrecomp 头文件已变化，需重新核对链接属性 {before}")
        source = source.replace(pattern, "\n" + after + "\n")
    return source


if __name__ == "__main__":
    raw, output = map(Path, sys.argv[1:])
    output.write_text(prepare(raw.read_text(encoding="utf-8")), encoding="utf-8", newline="\n")
