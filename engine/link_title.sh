#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 将已编译的个人模块与通过 build.sh 自测的 PS5 运行时链接。所有产物必须留在仓库外。
set -euo pipefail
umask 077
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
engine=$(realpath "${1:?引擎工作目录}")
private=$(realpath "${2:?包含七份静态库的个人目录}")
dest=$(realpath -m "${3:?新的输出目录}")
sw=$(realpath "${SW_SOURCE:?本机 Savage Wind 只读参考路径}")
sdk=$(realpath "${PS5_PAYLOAD_SDK:?PS5 SDK 目录}")
driver=$(realpath "${RADV_ARCHIVE:?RADV 静态库}")
toolchain=$(realpath "${TITLE_BUILD:?提供 app_crt.o 和 AGC 导入库的构建目录}")
native="$sw/ps5/tooling/native"
[[ $dest != "$root" && $dest != "$root/"* && ! -e $dest ]] || {
    echo '请指定仓库外未使用的目录' >&2
    exit 2
}
(cd "$engine/bin"; sha256sum -c SHA256SUMS.txt)
echo "0513f789edf6702f5ae092e78d67c8baf526bc611bfb6edb5611992244180816  $driver" | sha256sum -c --status
libs=()
for mod in main rtld sdk subsdk0 subsdk1 subsdk2 subsdk3; do
    test -s "$private/libxc2_$mod.a"
    libs+=("$private/libxc2_$mod.a")
done
"$sdk/bin/llvm-nm" --defined-only "$private/libxc2_main.a" | grep -E ' T xc2_assist_sites_301$' >/dev/null || {
    echo '主模块缺少 3.0.1 内置辅助回调，请先重新运行 engine/lift_modules.py' >&2
    exit 1
}
"$sdk/bin/llvm-nm" --undefined-only "$private/libxc2_main.a" | grep -E ' U xc_native_caption$' >/dev/null || {
    echo '主模块缺少原生字幕适配，请重新转换增强版 3.0.1' >&2
    exit 1
}
mkdir -p "$(dirname "$dest")"
if [[ "${XC_DIAG165:-0}" == 1 ]]; then
    "$sdk/bin/llvm-nm" --undefined-only "$private/libxc2_main.a" | grep -E ' U xc_probe165$' >/dev/null || {
        echo '诊断版需要匹配的 3.0.1 图层观测点' >&2
        exit 1
    }
fi
"$sdk/bin/llvm-nm" --undefined-only "$private/libxc2_main.a" | grep -E ' U xc_voice_edge$' >/dev/null || {
    echo '主模块缺少原生语音同步适配' >&2
    exit 1
}
mkdir "$dest"
cp "$engine/bin/engine/BC7ENC-LICENSE.txt" "$dest/"
cp "$sw/third_party/FidelityFX/LICENSE.txt" "$dest/FidelityFX-LICENSE.txt"
cd "$dest"
source "$sw/ps5/tools/link-recipe.sh"
link_recipe "$sdk" "$dest" "$driver"
# 当前 SDK 的 LLD 不支持 GNU ld 的这个开关。导入列表仍由下方工具逐项检查。
flags=()
for ((i=0;i<${#link_flags[@]};i++)); do
    if [[ ${link_flags[i]} == -z && ${link_flags[i+1]:-} == nodynamic-undefined-weak ]]; then
        i=$((i+1))
        continue
    fi
    flags+=("${link_flags[i]}")
done
"$sdk/bin/ld.lld" -r "$engine/bin/joined.o" --whole-archive "$engine/bin/engine/libxc_launcher.a" \
    --no-whole-archive -o host-check.o
# 文件系统包装函数只在进程内调用。动态符号表中仅允许导入。
printf '{ local: __wrap_lstat; __wrap_pathconf; __wrap_fopen; };\n' > xc2.map
stubs=("$toolchain/stubs/libSceAgc.so" "$toolchain/stubs/libSceAgcDriver.so")
extra=()
checks=()
mode=baseline
if [[ -f $private/optimization.txt ]]; then
    read -r mode digest < "$private/optimization.txt"
    [[ $mode == generate || ( $mode =~ ^(use|thin)$ && $digest =~ ^[0-9a-f]{64}$ ) ]] || exit 2
fi
if [[ $mode == thin ]]; then
    jobs=${XC_LTO_JOBS:-8}
    [[ $jobs =~ ^[1-9][0-9]?$ && $jobs -le 64 ]] || {
        echo 'XC_LTO_JOBS 须为 1 至 64' >&2
        exit 2
    }
    # 同一构建的对照与正式链接可以复用后端产物，缓存不跨反馈库共享。
    extra+=(--lto-O2 "--thinlto-jobs=$jobs" "--thinlto-cache-dir=$private/thin-cache")
fi
if [[ $mode == generate || -n ${XC_BENCH_DIR:-} ]]; then
    [[ ${XC_BENCH_DIR:-} =~ ^pre-[0-9]+-[0-9]+$ && ${XC_BENCH_KEYS:-} =~ ^[A-Z0-9@+.,\ ]+$ ]] || {
        echo '训练或对照测试需要指定隔离目录名和按键序列' >&2
        exit 2
    }
    bench=(-DXC_BENCH_DIR="\"$XC_BENCH_DIR\"" -DXC_BENCH_KEYS="\"$XC_BENCH_KEYS\"")
    if [[ $mode == generate ]]; then
        bench+=(-DXC_TRAIN)
        checks+=(--train)
        extra+=(-T "$here/pgo.ld")
    fi
    "$sdk/bin/prospero-clang++" -std=c++20 -Os -fno-exceptions -fno-rtti -fvisibility=hidden \
        "${bench[@]}" -c "$here/bench.cpp" -o bench.o
    extra+=(--wrap=main bench.o)
    checks+=(--bench)
fi
"$sdk/bin/prospero-lld" -T "$engine/port/ps5base/ps5/ps5-port.ld" -L "$native" \
    --eh-frame-hdr --no-dependent-libraries --gc-sections --wrap=pathconf --wrap=lstat --version-script "$native/app-symbols.map" \
    --version-script "$dest/xc2.map" --exclude-libs=ALL "${flags[@]}" -e _start -o xc2.elf \
    "$toolchain/obj/app_crt.o" host-check.o "${extra[@]}" "${libs[@]}" "${link_inputs[@]}" \
    "${stubs[@]}" --as-needed "${link_stubs[@]}"
python3 -B "$sw/ps5/tools/check-title-imports.py" xc2.elf "$native/runtime/api-surface.txt" \
    "${stubs[@]}" "${link_stubs[@]}"
python3 -B "$here/check_title.py" xc2.elf "${XC_EXEFS:?指定增强版原包或 Program 1 的 exefs 目录}" \
    "${XC_CONFIG:?指定固定版本的 xc2ns2/config.py}" --cache "${XC_CACHE:?指定 shader_cache 目录}" "${checks[@]}"
sha256sum xc2.elf
