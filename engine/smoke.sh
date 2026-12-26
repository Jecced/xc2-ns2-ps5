#!/usr/bin/env bash
# 单独编译无窗口自测，只链接所需的引擎单元，没有启动进程或网络操作。
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD
w=$(realpath "${1:?引擎工作目录}")
run=${2:?请指定未使用的测试序号}
[[ $run =~ ^[0-9]{3,8}$ ]] || exit 2
n="$w/port/xc2/third_party/fefw-recomp/runtime"
sdk=$(realpath "${PS5_PAYLOAD_SDK:?需要 PS5 SDK}")
out="$root/build"
mkdir -p "$out"
if [[ -n ${XC_FIXTURE:-} ]]; then
    # 用于在 Windows 生成测试样本、在 WSL 构建的情况。
    test -f "$XC_FIXTURE"
    fixture=$(dirname "$(realpath "$XC_FIXTURE")")
    [[ $(basename "$XC_FIXTURE") == fixture.inc ]]
else
    python3 -B engine/fixture.py "$out/fixture.inc"
    fixture=$out
fi
p="$w/port/ps5base/ps5"
python3 -B engine/smoke_profile.py "$w/port/xc2" "$w/bin/smoke-profile.cpp"
cd "$w/bin"
"$sdk/bin/prospero-clang++" -std=c++20 -O2 -D__PROSPERO__ -DNOMINMAX -DWIN32_LEAN_AND_MEAN \
    -I"$p" -I"$p/include" -I"$p/win32_compat" -I"$n/include" -I"$w/port/xc2/xc2/src" \
    -I"$w/port/xc2/third_party/fefw-recomp/recomp/include" -include "$p/xc3n2_ps5_compat.h" \
    -I"$root/engine" -fdeclspec -c smoke-profile.cpp -o smoke-profile.o
"$sdk/bin/prospero-clang++" -std=c++20 -O2 -Wl,--no-dependent-libraries \
    -I"$w/port/ps5base/third_party/imgui" -I"$n/games" -I"$n/include" -I"$n/third_party/dav1d/include" -I"$root/include" \
    -I"$fixture" -I"$w/media/ogg/include" -I"$w/media/vorbis/include" -Iengine \
    "-DXC_REPORT=\"/data/xc2-ns2-ps5/check-$run/result.txt\"" \
    "$root/engine/smoke.cpp" smoke-profile.o engine/libxc_engine.a engine/libxc_dav1d.a engine/libxc_vorbis.a \
    libxc_runtime.a -lSceSystemService -o "$out/xc-smoke-$run.elf"
sha256sum "$out/xc-smoke-$run.elf"
