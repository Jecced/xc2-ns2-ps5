#!/usr/bin/env bash
# 在 Linux/WSL 构建五张按键图集的读取对照。原包为唯一必需的游戏输入。
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(realpath "$1")
input=$(realpath "$2")
run=$3
[[ $run =~ ^[0-9]{3,8}$ ]] || exit 2
out="$work/probe-$run"
mkdir "$out"
lib="$work/port/ps5base/third_party/zstd/lib"
rt="$work/port/xc2/third_party/fefw-recomp/runtime"
src="$work/port/xc2/xc2/src"
(cd "$out"
    cc -O3 -DZSTD_DISABLE_ASM -c "$lib"/{common,decompress}/*.c
    ar rcs zstd.a ./*.o
)
flags=(-std=c++20 -O2 -Iengine -I"$src" -I"$rt/include")
"$PS5_PAYLOAD_SDK/bin/prospero-clang++" "${flags[@]}" -Wl,--no-dependent-libraries \
    "-DXC_PROBE_FILE=\"/data/xc2-ns2-ps5/check-$run.txt\"" tests/archive_probe.cpp \
    "$work/bin/engine/libxc_engine.a" -o "$out/probe.elf"
sha256sum "$out/probe.elf"
c++ "${flags[@]}" -DZSTD_DISABLE_ASM -pthread -I"$lib" tests/archive_probe.cpp \
    "$src/xc2_nav_mesh.cpp" engine/{pack,seek,package}.cpp "$out/zstd.a" -o "$out/probe"
"$out/probe" "$input" | tee "$out/package.txt"
if [[ $# == 4 ]]; then
    "$out/probe" "$4" > "$out/directory.txt"
    cmp "$out/package.txt" "$out/directory.txt"
fi
