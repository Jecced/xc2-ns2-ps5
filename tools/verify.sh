#!/usr/bin/env bash
# 从工作树根目录运行，可选第二个参数指定仓库外或 build 下的独立输出目录。
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-core}
out=${2:-build/$mode}
opts=(-G Ninja -DCMAKE_BUILD_TYPE=Release)
case "$mode" in
  core) opts+=(-DXC_VULKAN=OFF -DBUILD_TESTING=ON) ;;
  host|ps5)
    : "${MIHAWK_ROOT:?需要指定包含 framegen 的外部路径}"
    : "${VK_INCLUDE:?需要指定包含 vulkan 的外部头文件目录}"
    mh=$(realpath "$MIHAWK_ROOT")
    vk=$(realpath "$VK_INCLUDE")
    opts+=(-DXC_VULKAN=ON "-DMIHAWK_ROOT=$mh" "-DVK_INCLUDE=$vk")
    sum=$(cd "$mh/framegen" && find include src -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum | sha256sum)
    [[ ${sum%% *} == 60e1814cb35b657bdefe50cb97ef778417f575ed343d2978e2e46243ddaed7d0 ]] ||
        { echo 'MihawkGen 源码与已验证版本不一致' >&2; exit 1; }
    if [[ $mode == host ]]; then
        model="$mh/framegen/models/network.fgw"
        echo "31ecc7d69af1e9defd62b9abad71bc3430cd8a0a4d2f4eafcabaafa48c34bf6b  $model" | sha256sum -c --status
        opts+=(-DBUILD_TESTING=ON "-Dmihawk_FILE=$model" "-Dlsfg_FILE=${LSFG_CACHE:-}")
        if [[ -z ${LSFG_CACHE:-} ]]; then
            echo '未提供 LSFG_CACHE，仅检查 LSFG 回退，不验证其生成画面。'
        else
            [[ -f $LSFG_CACHE ]] || { echo '指定的 LSFG 缓存不存在' >&2; exit 1; }
        fi
    else
        : "${PS5_PAYLOAD_SDK:?需要外部 PS5 SDK}"
        sum=$(cd "$vk" && find . -type f -printf '%P\0' | LC_ALL=C sort -z | xargs -0 sha256sum | sha256sum)
        [[ ${sum%% *} == 8c682b9101d6c1b229db184822411dfeaf54079d694d993f1fbd3a5896e299a7 ]] ||
            { echo 'RADV 头文件与已验证版本不一致' >&2; exit 1; }
        opts+=(-DBUILD_TESTING=OFF "-DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/ps5.cmake")
    fi ;;
  *) echo '可用模式为 core、host 或 ps5' >&2; exit 2 ;;
esac
mkdir -p "$out"
if [[ -f "$out/CMakeCache.txt" && (! -f "$out/xc-mode" || $(cat "$out/xc-mode") != "$mode") ]]; then
    echo '该目录已用于其他构建，请选择新的输出目录' >&2
    exit 1
fi
printf '%s\n' "$mode" > "$out/xc-mode"
cmake -S . -B "$out" "${opts[@]}"
cmake --build "$out" --parallel "${JOBS:-6}"
if [[ $mode != ps5 ]]; then
    ctest --test-dir "$out" --no-tests=error --output-on-failure
    exit 0
fi
sdk=$(realpath "$PS5_PAYLOAD_SDK")
cd "$out"
"$sdk/bin/ld.lld" -r --whole-archive libxc_runtime.a libxc_framegen.a --no-whole-archive -o runtime-check.o
"$sdk/bin/llvm-nm" -C -u runtime-check.o > external-symbols.txt
if grep -E ' (xc::|xc_|fg_|swls::)' external-symbols.txt; then
    echo '组件内部仍存在未解析符号' >&2
    exit 1
fi
"$sdk/bin/llvm-nm" -C --defined-only runtime-check.o > defined-symbols.txt
for entry in configure record finish load_cache replace_file Haptics::render; do
    grep -Fq " T xc::$entry(" defined-symbols.txt
done
sha256sum libxc_framegen.a libxc_runtime.a > SHA256SUMS.txt
sha256sum -c SHA256SUMS.txt
