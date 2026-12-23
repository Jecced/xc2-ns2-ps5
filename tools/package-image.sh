#!/usr/bin/env bash
# 使用已交叉编译的引擎库验证 PS5 RomFS。只编译，不投送。
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(realpath "$1")
run=$2
[[ $run =~ ^[0-9]{3,8}$ ]] || exit 2
rt="$work/port/xc2/third_party/fefw-recomp/runtime"
out="$work/probe-$run"
mkdir "$out"
"$PS5_PAYLOAD_SDK/bin/prospero-clang++" -std=c++20 -O2 -Wl,--no-dependent-libraries \
    -Iengine -I"$rt/src" -I"$rt/include" "-DXC_PROBE_FILE=\"/data/xc2-ns2-ps5/check-$run.txt\"" \
    tests/package_image.cpp "$work/bin/engine/libxc_engine.a" -o "$out/probe.elf"
sha256sum "$out/probe.elf"
