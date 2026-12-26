#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
here=$(realpath "$(dirname "$0")/..")
nx=$(realpath "${1:?指定 nxrecomp 根目录}")
runtime=$(realpath "${2:?指定 nxrt 根目录}")
sdk=$(realpath "${PS5_PAYLOAD_SDK:?}")
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
cd "$out"
cc=$here/engine/compiler
flags=(-std=c++20 -O2 -I"$nx/include" -I"$runtime/include" -I"$cc")
clang++-18 "${flags[@]}" -fsanitize=address,undefined -fno-sanitize-recover=all \
    "$here/tests/nx_tag.cpp" "$cc/nx_tag.cpp" -o test
./test
"$sdk/bin/prospero-clang++" "${flags[@]}" -c "$cc/nx_tag.cpp" -o tag.o
clang++-18 "${flags[@]}" "$here/tests/nx_ops.cpp" -o ops
printf '.text\nstg x8,[x8]\nstg x14,[x14]\nstg sp,[sp]\nstg x2,[x4]\nstg x3,[x3,#16]\nstzg x1,[x1]\n' |
    llvm-mc-18 -triple=aarch64 -mattr=+mte -filetype=obj > arm.o
"$sdk/bin/llvm-objcopy" -O binary --only-section=.text arm.o arm.bin
python3 -B - <<'PY'
import struct
import subprocess
from pathlib import Path
words = struct.unpack("<6I", Path("arm.bin").read_bytes())
raw = "".join(f"1000 {word:x}\n" for word in words)
text = subprocess.check_output(["./ops"], input=raw, text=True).splitlines()
assert text == [f"xc_stg(c->x[{i}]);" for i in [8,14,31]]+["","",""], text
print("STG 汇编、自制映射和异常测试通过")
PY
