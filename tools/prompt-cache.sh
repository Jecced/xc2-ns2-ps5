#!/usr/bin/env bash
# 可选的本机预计算。未提供缓存时主机首次启动会自行生成。
set -euo pipefail
umask 077
cd "$(dirname "$0")/.."
work=$(realpath "${1:?指定已适配的引擎工作目录}")
input=$(realpath "${2:?指定增强版原包}")
out=$(mktemp -d "$work/prompt-XXXXXXXX")
lib="$work/port/ps5base/third_party/zstd/lib"
rt="$work/port/xc2/third_party/fefw-recomp/runtime"
src="$work/port/xc2/xc2/src"
(cd "$out"
    cc -O3 -DZSTD_DISABLE_ASM -c "$lib"/{common,decompress}/*.c
    ar rcs zstd.a ./*.o
)
flags=(-std=c++20 -O3 -DZSTD_DISABLE_ASM -pthread -Iengine -I"$src" -I"$rt/include" -I"$lib")
c++ "${flags[@]}" tests/prompt_cache.cpp engine/pack.cpp "$out/zstd.a" -o "$out/check"
"$out/check" "$out/synthetic.cache"
c++ "${flags[@]}" tools/prompt_cache.cpp "$src/xc2_nav_mesh.cpp" engine/{pack,seek,package}.cpp \
    "$out/zstd.a" -o "$out/precompute"
file="$out/input.nup.prompts-v1.cache"
"$out/precompute" "$input" "$file"
echo "$file"
