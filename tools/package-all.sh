#!/usr/bin/env bash
# 在 Linux 上用引擎固定的解码器逐项比对，OpenSSL 仅用于本地测试。
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(realpath "$1")
input=$(realpath "$2")
lib="$work/port/ps5base/third_party/zstd/lib"
out=$(mktemp -d "$work/check-all-XXXXXXXX")
(cd "$out"
    cc -O3 -DZSTD_DISABLE_ASM -c "$lib"/{common,decompress}/*.c
    ar rcs zstd.a ./*.o
)
c++ -std=c++20 -O3 -DZSTD_DISABLE_ASM -pthread -Iengine -I"$lib" tests/package_all.cpp \
    engine/{pack,seek}.cpp "$out/zstd.a" -lcrypto -o "$out/check-all"
"$out/check-all" "$input"
