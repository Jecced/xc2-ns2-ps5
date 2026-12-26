#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
ulimit -c 0
here=$(realpath "$(dirname "$0")/..")
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
bash "$here/tools/prepare-pauth.sh" "${1:?指定 QEMU v9.2.0 源文件}" "$out"
echo invalid > "$out/invalid"
if bash "$here/tools/prepare-pauth.sh" "$out/invalid" "$out" 2>/dev/null; then exit 1; fi
flags=(-std=c++20 -I"$out" -Wall -Wextra -Werror)
for mode in -fsanitize=undefined -O3; do
    clang++-18 "${flags[@]}" "$mode" -fno-sanitize-recover=all -pthread \
        "$here/engine/compiler/nx_pauth.cpp" "$here/tests/nx_pauth.cpp" -o "$out/test"
    "$out/test"
done
nx=${XC_NX_HEADERS:-}
if [[ -n $nx ]]; then
    clang++-18 "${flags[@]}" -fsanitize=undefined -fno-sanitize-recover=all -isystem "$nx" -I"$here/engine/compiler" \
        "$here/engine/compiler/nx_pauth.cpp" "$here/tests/nx_restore.cpp" -o "$out/restore"
    "$out/restore"
fi
sdk=${PS5_PAYLOAD_SDK:?}
"$sdk/bin/prospero-clang++" "${flags[@]}" -O3 -c "$here/engine/compiler/nx_pauth.cpp" -o "$out/pauth.o"
llvm-nm-18 --undefined-only "$out/pauth.o" | grep -w sceRandomGetRandomNumber
llvm-nm-18 -D "$sdk/target/lib/libSceRandom.so" | grep -w sceRandomGetRandomNumber
clang++-18 "${flags[@]}" -I"$here/engine/compiler" "$here/tests/nx_ops.cpp" -o "$out/ops"
printf '.text\npacibsp\nautibsp\nretab\npacia x0,x1\npacib x2,x3\nautia x4,x5\nautib x6,x7\npacga x8,x9,x10\npacga x11,x12,sp\nautiasp\nautia1716\nautib1716\npaciasp\nxpaci x26\nxpaci x8\nxpaci x30\nxpaclri\n' |
    llvm-mc-18 -triple=aarch64 -mattr=+pauth -filetype=obj > "$out/arm.o"
"$sdk/bin/llvm-objcopy" -O binary --only-section=.text "$out/arm.o" "$out/arm.bin"
PYTHONDONTWRITEBYTECODE=1 PYTHONPATH="$here/tests" python3 - "$out" <<'PY'
from nx_reference import expected_extension
from pathlib import Path
import struct
import subprocess
import sys
root = Path(sys.argv[1])
words = struct.unpack("<17I", (root/"arm.bin").read_bytes())
raw = "".join(f"1000 {word:x}\n" for word in words)
text = subprocess.check_output([root/"ops"], input=raw, text=True).splitlines()
assert all(text) and text == [expected_extension(word) for word in words]
PY
