#!/usr/bin/env bash
# 从本机原包生成独立音频页，无需改写包或覆盖启动缓存。
set -euo pipefail
umask 077
work=$(realpath "${1:?请指定引擎工作目录}")
input=$(realpath "${2:?请指定当前游戏包}")
dest=$(realpath -m "${3:?请指定新的输出目录}")
cd "$(dirname "$0")/.."
lib="$work/port/ps5base/third_party/zstd/lib"
test -d "$lib/decompress"
out=$(mktemp -d "$work/check-audio-XXXXXXXX")
(
    cd "$out"
    cc -O3 -DZSTD_DISABLE_ASM -c "$lib"/{common,decompress}/*.c
    ar rcs zstd.a ./*.o
)
c++ -std=c++20 -O3 -pthread -DZSTD_DISABLE_ASM -Iengine -I"$lib" \
    tools/audio_pages.cpp engine/pack.cpp engine/seek.cpp "$out/zstd.a" -o "$out/audio-pages"
"$out/audio-pages" "$input" "$dest"
sha256sum "$dest/$(basename "$input").audio-v2.cache"
