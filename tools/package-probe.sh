#!/usr/bin/env bash
# 从固定源码构建 Linux 与 PS5 读包自测。脚本本身不连接主机。
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(realpath "$1")
input=$(realpath "$2")
run=$3
[[ $run =~ ^[0-9]{3,8}$ ]] || exit 2
out="$work/probe-$run"
mkdir "$out"
lib="$work/port/ps5base/third_party/zstd/lib"
(cd "$out"
    cc -O3 -DZSTD_DISABLE_ASM -c "$lib"/{common,decompress}/*.c
    ar rcs zstd.a ./*.o
)
c++ -std=c++20 -O3 -DZSTD_DISABLE_ASM -pthread -Iengine -I"$lib" tests/read_ahead.cpp \
    engine/seek.cpp "$out/zstd.a" -o "$out/read-ahead"
"$out/read-ahead"
c++ -std=c++20 -O2 -DZSTD_DISABLE_ASM -pthread -Iengine -I"$lib" tests/read_pressure.cpp \
    engine/seek.cpp "$out/zstd.a" -o "$out/read-pressure"
"$out/read-pressure"
c++ -std=c++20 -O2 -DZSTD_DISABLE_ASM -pthread -Iengine -I"$lib" tests/boot_cache.cpp \
    engine/pack.cpp engine/seek.cpp "$out/zstd.a" -o "$out/check-cache"
"$out/check-cache" "$out/synthetic.cache"
c++ -std=c++20 -O3 -DZSTD_DISABLE_ASM -pthread -Iengine -I"$lib" tests/chunks.cpp \
    engine/pack.cpp engine/seek.cpp "$out/zstd.a" -o "$out/check-chunks"
"$out/check-chunks"
c++ -std=c++20 -O3 -DZSTD_DISABLE_ASM -pthread -Iengine -I"$lib" tests/package_probe.cpp \
    engine/{pack,seek,package}.cpp "$out/zstd.a" -o "$out/probe"
"$out/probe" "$input"
case "$input" in
    *.xc2pack) name=input.xc2pack ;;
    *) name=input.nup ;;
esac
"${PS5_PAYLOAD_SDK:?}/bin/prospero-clang++" -std=c++20 -O2 -Wl,--no-dependent-libraries -Iengine \
    "-DXC_PROBE_INPUT=\"/data/xc2-ns2-ps5/$name\"" \
    "-DXC_PROBE_FILE=\"/data/xc2-ns2-ps5/check-$run.txt\"" tests/package_probe.cpp \
    "$work/bin/engine/libxc_engine.a" -o "$out/probe.elf"
sha256sum "$out/probe.elf"
