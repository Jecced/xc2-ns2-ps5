#!/usr/bin/env bash
# 仅在新临时目录测试，原包只读，运行结束后清理测试生成的私有缓存。
set -euo pipefail
umask 077
work=$(realpath "${1:?指定引擎工作目录}")
input=$(realpath "${2:?指定增强版原包}")
[[ -f $input && ${input,,} == *.nup ]]
out=$(mktemp -d "$work/setup-XXXXXXXX")
trap 'rm -rf -- "$out"' EXIT
cd "$(dirname "$0")/.."
if [[ ${XC_SHADER_TRIAL:-0} == 1 ]]; then
    : "${XC_COMPILER_DIR:?着色器试验需要编译器目录}"
fi
lib="$work/port/ps5base/third_party/zstd/lib"
rt="$work/port/xc2/third_party/fefw-recomp/runtime"
src="$work/port/xc2/xc2/src"
if grep -q '^#define MINIZ_NO_DEFLATE_APIS' "$src/xc2_nav_mesh.cpp"; then
    echo '该引擎目录未应用 package_port.py 的 PNG 支持，需使用已准备的移植目录' >&2
    exit 2
fi
(cd "$out"; cc -O3 -DZSTD_DISABLE_ASM -c "$lib"/{common,decompress}/*.c; ar rcs zstd.a ./*.o)
flags=(-std=c++20 -O3 -ffunction-sections -Wl,--gc-sections -DZSTD_DISABLE_ASM -pthread -Iengine -I"$src" -I"$rt/include" -I"$rt/../recomp/include" -I"$lib")
bc="$work/bin/engine/bc7enc_rdo-b9438627eef73a1157e84201b6fa6eb2ffd6d9f0"
bc=${BC7ENC_ROOT:-$bc}
t="$work/port/ps5base/third_party"
extra=()
if [[ -n ${XC_COMPILER_DIR:-} ]]; then
    c=$(realpath "$XC_COMPILER_DIR")
    sw=$(realpath "${SW_SOURCE:?}")
    host=$sw/build/ps5/llvm/host
    read -ra system <<<"$("$host/bin/llvm-config" --link-static --system-libs support)"
    if [[ ${XC_SHADER_TRIAL:-0} == 1 ]]; then
        flags+=(-DXC_SHADER_TRIAL -I"$sw/build/ps5/llvm/llvm-project-18.1.8.src/llvm/include"
               -I"$host/include" -I"$c/adapted" -I"$c/ampere" -I"$c/reference/runtime/nvn/maxwell"
               -I"$sw/.deps/ps5/shaderc/include")
        m="$c/reference/runtime/nvn/maxwell"
        python3 -B engine/compiler/adapt_maxwell.py "$m/translate.c" "$out/translate.c"
        cc -std=gnu11 -O2 -I"$m" -c "$out/translate.c" -o "$out/maxwell.o"
        extra+=(engine/compiler/ampere.cpp engine/compiler/spirv.cpp "$out/maxwell.o" -l:libshaderc.so.1)
        c++ "${flags[@]}" tests/cache_integrity.cpp -Wl,--start-group "$host"/lib/libLLVM*.a \
            -Wl,--end-group "${system[@]}" -o "$out/check-integrity"
        "$out/check-integrity" "$out"
    fi
    flags+=(-DXC_COMPILER_TEST)
    extra+=("$c/clang-host.o" "$c/lift-host.o" "$c/include.o" "$sw/build/s9-cpp/deps/capstone-build/libcapstone.a"
        -Wl,--start-group "$host"/lib/libclang*.a "$host"/lib/libLLVM*.a -Wl,--end-group "${system[@]}")
fi
c++ "${flags[@]}" -I"$work/port/stb" -I"$work/port/xc2/third_party/miniz" -I"$bc" -I"$t/tiling/include" -I"$t/textures/include" \
    "$t/tiling/src/tegra_tiling.cpp" "$bc/bc7enc.cpp" engine/{home_art,buttons,shader_sources}.cpp tests/input_probe.cpp tests/shader_host.cpp "$src/xc2_nav_mesh.cpp" engine/{pack,seek,package}.cpp \
    "$out/zstd.a" "${extra[@]}" -lcrypto -l:liblz4.so.1 -o "$out/check"
f="$out/测试.NUP"
ln -s "$input" "$f"
time "$out/check" "$out" "$f" 2>"$out/first.log" || { cat "$out/first.log"; exit 1; }
cat "$out/first.log"
grep -q 'pending=6$' "$out/first.log"
test "$(find "$out" -maxdepth 1 -name 'input.nup.blocks-v1-*' | wc -l)" -eq 10
test "$(find "$out" -maxdepth 1 -name '测试.NUP.*' | wc -l)" -eq 0
test "$(grep -c 'input-check NSO' "$out/first.log")" -eq 7
time "$out/check" "$out" "$f" 2>"$out/second.log" || { cat "$out/second.log"; exit 1; }
cat "$out/second.log"
grep -q 'pending=0$' "$out/second.log"
test ! -e "$out/shader_cache/spirv.preload.pack"
if [[ -n ${XC_COMPILER_DIR:-} ]]; then
    grep -q '^rtld units=1 .*hits=0$' "$out/first.log"
    grep -q '^rtld units=1 .*hits=1$' "$out/second.log"
    if [[ ${XC_SHADER_TRIAL:-0} == 1 ]]; then
        grep -q 'shader-trial compiled=12137 excluded=22 reused=0' "$out/first.log"
        grep -q 'shader-trial compiled=0 excluded=0 reused=1' "$out/second.log"
        stat -c 'shader-trial bytes=%s' "$out/vk191.trial"
        if [[ -n ${XC_TRIAL_REFERENCE:-} ]]; then
            python3 -B tests/check_trial_cache.py "$out/vk191.trial" "$XC_TRIAL_REFERENCE"
        fi
    fi
fi
