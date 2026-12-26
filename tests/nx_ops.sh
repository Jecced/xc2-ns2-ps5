#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 私有目录内交叉编译，主机只执行自制合成向量。参考 Python 只参与事后比较。
set -euo pipefail
umask 077
here=$(cd "$(dirname "$0")/.." && pwd)
out=$(realpath "${1:?指定编译目录}")
nx=$(realpath "${2:?指定已打补丁的 nxrecomp 根目录}")
previous=$(realpath "${3:?指定 nx_integer.sh 输出的测试目录}")
sdk=$(realpath "${PS5_PAYLOAD_SDK:?}")
shift 3
[[ "$out" != "$here" && "$out" != "$here/"* ]] || exit 2
if [[ -n ${XC_EXEFS:-} ]]; then XC_EXEFS=$(realpath "$XC_EXEFS"); fi
run=$(mktemp -d "$out/ops-XXXXXXXX")
cd "$run"
echo "private test directory $run"
flags=(-std=c++20 -O2 -I"$here/engine/compiler")
clang++-18 "${flags[@]}" -Wall -Wextra -Werror "$here/tests/nx_ops.cpp" -o ops
"$sdk/bin/prospero-clang++" "${flags[@]}" -c "$here/tests/nx_ops.cpp" -o ops-target.o
clang-18 --target=aarch64-linux-gnu -march=armv8.2-a -c "$here/tests/nx_vectors.S" -o vectors.o
"$sdk/bin/llvm-objcopy" -O binary --only-section=.text vectors.o vectors.bin
python3 -B - <<'PY'
import struct
import subprocess
from pathlib import Path
words = list(struct.iter_unpack("<I", Path("vectors.bin").read_bytes()))
rows = "".join(f"{i*4+4096:x} {w:x}\n" for i, (w,) in enumerate(words))
stmts = subprocess.check_output(["./ops"], input=rows, text=True).splitlines()
assert len(words) == len(stmts) and all(stmts)
assert subprocess.check_output(["./ops"], input="1000 10000\n1004 2000000\n", text=True) == "\n\n"
with open("vectors.cpp", "x", encoding="utf-8", newline="\n") as f:
    f.write('extern "C" bool xc_local_event(bool);\n')
    for i, stmt in enumerate(stmts):
        f.write(f'extern "C" void op_{i}(Ctx* c) {{ {stmt} }}\n')
PY
clang++-18 -std=c++20 -mcx16 -O1 -fwrapv -fsanitize=undefined -fno-sanitize-recover=all -I"$nx/include" \
    -I. "$here/tests/nx_vectors.cpp" "$here/engine/compiler/nx_event.cpp" -pthread -o vectors
"$sdk/bin/prospero-clang++" -std=c++20 -O2 -c "$here/engine/compiler/nx_event.cpp" -o event.o
./vectors
"$previous/check" "$previous/headers.cpp" vectors.cpp vectors-ps5.o
ld.lld-18 -r vectors-ps5.o event.o -o joined.o
llvm-nm-18 --undefined-only joined.o > external.txt
if grep -w xc_local_event external.txt; then exit 6; fi
if [[ -n ${XC_EXEFS:-} ]]; then
    python3 -B "$here/tests/nx_ops.py" "$run/ops" "$nx" "$XC_EXEFS" "$@"
fi
