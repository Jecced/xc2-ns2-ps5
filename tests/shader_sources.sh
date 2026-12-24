#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 在临时目录模拟无缓存首启，用原工具的结果作为只读对照。
set -euo pipefail
umask 077
work=$(realpath "$1")
input=$(realpath "$2")
reference=$(realpath "$3")
blocks=$(realpath "$4")
out=$(mktemp -d "$work/check-shader-XXXXXXXX")
trap 'rm -rf -- "$out"' EXIT
cd "$(dirname "$0")/.."
lib="$work/port/ps5base/third_party/zstd/lib"
rt="$work/port/xc2/third_party/fefw-recomp"
mz="$work/port/xc2/third_party/miniz"
(cd "$out"; cc -O3 -DZSTD_DISABLE_ASM -c "$lib"/{common,decompress}/*.c; ar rcs zstd.a ./*.o)
cc -O3 -c "$mz/miniz.c" -o "$out/mz.o"
c++ -std=c++20 -O3 -pthread -Iengine -I"$rt/recomp/include" -I"$mz" -I"$lib" \
    tests/shader_sources.cpp tests/shader_host.cpp engine/{pack,seek,package,shader_sources}.cpp "$out/zstd.a" \
    "$out/mz.o" -lcrypto -l:liblz4.so.1 -o "$out/test"
ln -s "$input" "$out/title.NUP"
"$out/test" "$out/title.NUP" "$out/programs.bin" "$out/keys"
python3 - "$out" "$reference" "$blocks" <<'PY'
from pathlib import Path
import struct
import sys
out,ref,blocks=map(Path,sys.argv[1:])
def entries(d):
    data=(d/'programs.bin').read_bytes()
    assert data[:16]==struct.pack("<8sII",b"MPRPRG01",10877,0) and len(data)==261064
    return set(struct.iter_unpack("<QQQ",data[16:]))
generated=entries(out)
assert len(generated)==10877 and generated==entries(ref)
keys=set((out/'keys').read_text(encoding="utf-8").splitlines())
expected={row.split('\t')[10] for row in (blocks/'manifest.tsv').read_text(encoding="utf-8").splitlines()[1:]}
assert keys==expected and len(keys)==12159
print('着色器候选和管线组合逐项一致')
PY
