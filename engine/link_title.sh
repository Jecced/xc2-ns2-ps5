#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# --native 用主机端编译器和公开引擎。旧版仍支持个人静态库。检查入口只输出独立的试验 ELF。
set -euo pipefail
umask 077
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
engine=$(realpath "${1:?引擎工作目录}")
probe=0
standalone=0
if [[ ${2:-} == --native ]]; then
    standalone=1
    entry=$(realpath "${XC_NATIVE_DIR:?指定 title.sh 生成的主机编译器目录}")
    (cd "$entry"; sha256sum -c --status native.sha256)
elif [[ ${2:-} == --check-inputs || ${2:-} == --check-compiler ]]; then
    probe=1
    [[ -z ${XC_BENCH_DIR:-} && -z ${XC_BENCH_KEYS:-} ]] || exit 2
else
    private=$(realpath "${2:?包含七份静态库的个人目录}")
fi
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
if (( !probe && !standalone )); then
    for mod in main rtld sdk subsdk0 subsdk1 subsdk2 subsdk3; do
        test -s "$private/libxc2_$mod.a"
        libs+=("$private/libxc2_$mod.a")
    done
    "$sdk/bin/llvm-nm" --defined-only "$private/libxc2_main.a" | grep -E ' T xc2_assist_sites_301_v2$' >/dev/null || {
        echo '主模块缺少 3.0.1 内置辅助回调，请先重新运行 engine/lift_modules.py' >&2
        exit 1
    }
    "$sdk/bin/llvm-nm" --undefined-only "$private/libxc2_main.a" | grep -E ' U xc_native_caption$' >/dev/null || {
        echo '主模块缺少原生字幕适配，请重新转换增强版 3.0.1' >&2
        exit 1
    }
    "$sdk/bin/llvm-nm" --undefined-only "$private/libxc2_main.a" | grep -E ' U xc_voice_edge$' >/dev/null || {
        echo '主模块缺少原生语音同步适配' >&2
        exit 1
    }
fi
mkdir -p "$(dirname "$dest")"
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
if (( standalone )); then
    "$sdk/bin/ld.lld" -r "$engine/bin/joined.o" "$entry/native-entry.o" -o host-check.o
    # 留在构建目录供分发前核对实际静态库成员，链接图含本机路径，不进安装包。
    flags+=(--wrap=create_mspace --why-extract=archive-members.tsv --Map=link-map.txt)
    libs+=("$sw/.deps/ps5/shaderc/lib/libshaderc_combined.a" "$sw/build/ps5/capstone/libcapstone.a"
           --start-group "$sw"/build/ps5/llvm/target/lib/lib{clang,LLVM}*.a --end-group)
elif (( probe )); then
    xc="$engine/port/xc2"
    probe_flags=()
    if [[ $2 == --check-compiler ]]; then
        trial=$(realpath "${XC_COMPILER_DIR:?指定独立编译器测试目录}")
        probe_flags+=(-DXC_COMPILER_TEST)
        if [[ ${XC_SHADER_TRIAL:-0} == 1 ]]; then
            probe_flags+=(-DXC_SHADER_TRIAL -I"$sw/build/ps5/llvm/llvm-project-18.1.8.src/llvm/include"
                          -I"$sw/build/ps5/llvm/target/include")
            libs+=("$trial/ampere-target.o" "$trial/spirv-target.o" "$trial/maxwell-target.o"
                   "$sw/.deps/ps5/shaderc/lib/libshaderc_combined.a")
            if [[ ${XC_PACK_TARGET:-0} == 1 ]]; then
                probe_flags+=(-DXC_PACK_TARGET -I"$xc/third_party/fefw-recomp/runtime/src/gfx/nvn")
                libs+=("$trial/zstd-encode.o")
            fi
        fi
        "$sdk/bin/prospero-clang" -c "$trial/reference/ps5/probe/s8_compat.c" -o compatibility.o
        libs+=(compatibility.o "$trial/include.o" "$trial/clang-target.o" "$trial/lift-target.o"
              "$sw/build/ps5/capstone/libcapstone.a" --start-group "$sw"/build/ps5/llvm/target/lib/lib{clang,LLVM}*.a --end-group)
    fi
    "$sdk/bin/prospero-clang++" "${probe_flags[@]}" -std=c++20 -Os -fvisibility=hidden -D__PROSPERO__ \
        -I"$engine/port/ps5base/third_party/zstd/lib" -I"$here" -I"$xc/third_party/fefw-recomp/recomp/include" -I"$xc/xc2/src" \
        -c "$root/tests/input_probe.cpp" -o probe.o
    "$sdk/bin/ld.lld" -r "$engine/bin/joined.o" probe.o -o host-check.o
else
    "$sdk/bin/ld.lld" -r "$engine/bin/joined.o" --whole-archive "$engine/bin/engine/libxc_launcher.a" \
        --no-whole-archive -o host-check.o
fi
# 文件系统包装函数只在进程内调用。动态符号表中仅允许导入。
printf '{ local: __wrap_lstat; __wrap_pathconf; __wrap_fopen; };\n' > xc2.map
stubs=("$toolchain/stubs/libSceAgc.so" "$toolchain/stubs/libSceAgcDriver.so")
extra=()
checks=()
devtools=$(cat "$engine/port/.xc-mode")
[[ "$devtools" == 0 || "$devtools" == 1 ]] || exit 2
if (( standalone && devtools )); then checks+=(--developer); fi
mode=baseline
if (( !probe && !standalone )) && [[ -f $private/optimization.txt ]]; then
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
    [[ "$devtools" == 1 ]] || { echo "自动按键与训练仅限 XC_DEVTOOLS=1 构建的开发引擎" >&2; exit 2; }
    [[ ${XC_BENCH_DIR:-} =~ ^pre-[0-9]+-[0-9]+$ && ${XC_BENCH_KEYS:-} =~ ^[A-Z0-9@+.,\ ]+$ ]] || {
        echo '训练或对照测试需要指定隔离目录名和按键序列' >&2
        exit 2
    }
    bench=(-DXC_BENCH_DIR="\"$XC_BENCH_DIR\"" -DXC_BENCH_KEYS="\"$XC_BENCH_KEYS\"")
    if [[ ${XC_TURN_CAPTURE:-0} == 1 ]]; then
        [[ "$mode" != generate ]] || exit 2
        bench+=(-DXC_TURN_CAPTURE)
        extra+=(--wrap=sceVideoOutOpen)
    fi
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
if (( probe )); then
    "$sdk/bin/llvm-nm" xc2.elf > symbols.txt
    if grep -Eq ' (nxmod_|f_7[0-9a-f]{9,}$)' symbols.txt; then exit 1; fi
    grep -q ' T main$' symbols.txt
    grep -q ' T _ZN2xc7shaders4scan' symbols.txt
    grep -q ' T _ZN2xc3art5build' symbols.txt
    name=inputs-only.elf
    if [[ $2 == --check-compiler ]]; then
        grep -q 'LLVMInitializeX86Target' symbols.txt
        name=compiler-only.elf
        if [[ ${XC_SHADER_TRIAL:-0} == 1 ]]; then
            grep -q ' shaderc_compile_into_spv$' symbols.txt
            grep -q ' maxwell_translate$' symbols.txt
            if [[ ${XC_PACK_TARGET:-0} == 1 ]]; then
                grep -q ' xc_encoder_ZSTD_compress$' symbols.txt
                grep -q 'describe_like_harness' symbols.txt
            fi
            name=compiler-shaders-only.elf
        fi
    fi
    mv xc2.elf "$name"
    sha256sum "$name"
    echo "仅供首启输入验证，不能启动游戏"
    exit 0
fi
if (( standalone )); then
    python3 -B "$here/check_native_title.py" xc2.elf "${checks[@]}" \
        --build-root "$root" --build-root "$engine" --build-root "$entry" --build-root "$sw" --build-root "$sdk"
    sha256sum xc2.elf
    exit 0
fi
python3 -B "$here/check_title.py" xc2.elf "${XC_EXEFS:?指定增强版原包或 Program 1 的 exefs 目录}" \
    "${XC_CONFIG:?指定固定版本的 xc2ns2/config.py}" --cache "${XC_CACHE:?指定 shader_cache 目录}" "${checks[@]}"
sha256sum xc2.elf
