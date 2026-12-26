#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 让 SPIRV-Tools 对合成片元程序做常量折叠，检查实际写入的深度值。
set -euo pipefail
umask 077
here=$(realpath "$(dirname "$0")/..")
build=$(realpath "${1:?指定 build-beta.sh 的输出}")
scratch=$(realpath "${2:?指定已存在的外部测试目录}")
[[ "$scratch" != "$here" && "$scratch" != "$here/"* && "$scratch" != "$build" && "$scratch" != "$build/"* ]] || exit 2
work=$(mktemp -d "$scratch/predicate-XXXXXXXX")
cd "$work"
m="$build/native/reference/runtime/nvn/maxwell"
src="$here/engine/compiler"
inc="$build/sources/.deps/ps5/shaderc/include"
python3 -B "$src/adapt_maxwell.py" "$m/translate.c" translate.c
cmp translate.c "$build/native/adapted/translate.c"
clang-18 -std=gnu11 -O2 -I"$m" -c translate.c -o translate.o
clang++-18 -std=c++20 -O2 -I"$m" -I"$src" -I"$build/native/adapted" -I"$here/third_party/ampere" -I"$inc" \
    "$here/tests/shader_predicate.cpp" "$src"/{ampere,spirv}.cpp translate.o -l:libshaderc.so.1 -o test
./test
python3 -B - <<'PY'
import struct
import subprocess

def check(name, expected):
    src = name + ".spv"
    subprocess.run(["spirv-val", "--target-env", "vulkan1.3", src], check=True)
    data = subprocess.check_output(["spirv-opt", "-O", src, "-o", "-"])
    words = struct.unpack(f"<{len(data) // 4}I", data)
    outputs, constants, stores = set(), {}, []
    pos = 5
    while pos < len(words):
        size, op = divmod(words[pos], 65536)
        if not size or pos + size > len(words):
            raise ValueError(f"{name} 指令越界")
        args = words[pos + 1:pos + size]
        if op == 71 and args[1:] == (11, 22):  # OpDecorate BuiltIn FragDepth
            outputs.add(args[0])
        elif op == 43 and len(args) == 3:  # OpConstant
            constants[args[1]] = args[2]
        elif op == 62 and args[0] in outputs:  # OpStore
            stores.append(constants.get(args[1]))
        pos += size
    if len(outputs) != 1 or stores != [expected]:
        raise ValueError(f"{name} 深度计算错误，得到 {stores}，期望 {expected:#x}")

for name in ("zero", "flag", "high", "both", "plain", "predicate"):
    check(name, 0x3e800000 if name == "zero" else 0x3f000000 if name in ("both", "plain") else 0x3f400000)
print("通过 6 组片元着色器条件输出和深度值检查。")
PY
