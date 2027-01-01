#!/usr/bin/env bash
# 在 Linux 或 WSL 中交叉编译，所有中间产物均在独立构建目录内。
set -euo pipefail
cd "$(dirname "$0")/.."
refs=$(realpath "${1:?请指定参考仓库父目录}")
w=$(realpath -m "${2:?请指定引擎工作目录}")
sdk=$(realpath "${PS5_PAYLOAD_SDK:?需要 PS5 SDK}")
vk=$(realpath "${VK_INCLUDE:?需要 RADV 头文件}")
mh=$(realpath "${MIHAWK_ROOT:?需要 MihawkGen 根目录}")
export PS5_PAYLOAD_SDK="$sdk"
bin="$sdk/bin"
sum=$(cd "$mh/framegen" && find include src -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum | sha256sum)
[[ ${sum%% *} == 60e1814cb35b657bdefe50cb97ef778417f575ed343d2978e2e46243ddaed7d0 ]] ||
    { echo "MihawkGen 版本不匹配" >&2; exit 1; }
python3 -B engine/stage.py "$refs" "$w/source"
bash engine/media.sh "$w/media"
python3 -B engine/embed.py engine/menu.ttf "$w/bin/engine/menu_font.inc" xc_font
python3 -B engine/adapt.py "$w/source" "$w/port"
# 只启用 JPEG 解码，单独抽取固定头文件，避免把其他上游头文件加入搜索路径。
stb="$SW_SOURCE/third_party/stb/stb_image.h"
echo "594c2fe35d49488b4382dbfaec8f98366defca819d916ac95becf3e75f4200b3  $stb" | sha256sum -c -
mkdir -p "$w/port/stb"
cp "$stb" "$w/port/stb/stb_image.h"
python3 -B engine/temporal_shader.py "$w/port/xc2/third_party/fefw-recomp/runtime"
python3 -B engine/prepare_fsr.py "$SW_SOURCE" "$w/port/ffx"
[[ ${XC_PS5_HOT_LTO:-0} =~ ^[01]$ ]] || { echo 'XC_PS5_HOT_LTO 仅接受 0 或 1' >&2; exit 2; }
cmake -S . -B "$w/bin" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/ps5.cmake" \
    -DVK_INCLUDE="$vk" -DMIHAWK_ROOT="$mh" -DXC_MEDIA_ROOT="$w/media" \
    -DXC_ENGINE_SOURCE="$w/port" -DXC_PS5_HOT_LTO="${XC_PS5_HOT_LTO:-0}" -DCMAKE_BUILD_TYPE=Release
cmake --build "$w/bin" --parallel "${JOBS:-8}"
cd "$w/bin"
archives=(engine/libxc_engine.a engine/libxc_dav1d.a engine/libxc_vorbis.a libxc_runtime.a libxc_framegen.a)
# PS5 使用模拟 TLS，ThinLTO 的代码生成阶段也必须沿用该模式。
backend=()
if [[ ${XC_PS5_HOT_LTO:-0} == 1 ]]; then backend+=(--mllvm=-emulated-tls); fi
"$bin/ld.lld" -r "${backend[@]}" --wrap=fopen --wrap=lstat --whole-archive "${archives[@]}" --no-whole-archive -o joined.o
if [[ ${XC_PS5_HOT_LTO:-0} == 1 ]]; then
    llvm-readelf-18 -sW joined.o | awk '$4=="TLS"{bad=1} END{exit bad}'
fi
"$bin/llvm-nm" -Cu joined.o > external.txt
"$bin/llvm-nm" -C --defined-only joined.o > defined.txt
if grep -E ' (nxrt::|xc::|xc2::|xc2_|nxmod_|swls::|vk[A-Z]|SDL_|__real_|dav1d_|vorbis_|ogg_)' external.txt; then
    echo "发现引擎内部未解析接口" >&2
    exit 1
fi
for name in xc2_rt_main xc2_rt_set_modules xc2_rt_build_stamp 'nxrt::gfx::Renderer::end_frame(' \
            'nxrt::games::xc2ns2::core_info(' 'xc::record(' 'xc::finish(' dav1d_open \
            dav1d_get_cpu_flags_x86 dav1d_ipred_dc_8bpc_avx2 vorbis_synthesis; do
    grep -Fq " T $name" defined.txt || { echo "缺少 $name" >&2; exit 1; }
done
# 核对调用来自实际渲染器目标文件，防止只把从未调用的后端链接进来。
mapfile -t units < <(find engine/CMakeFiles/xc_engine.dir -name vk_renderer.cpp.obj)
[[ ${#units[@]} == 1 ]]
"$bin/llvm-nm" -Cu "${units[0]}" > renderer.txt
for name in 'xc::record(' 'xc::finish(' vkAcquireNextImageKHR vkQueuePresentKHR; do
    grep -Fq " U $name" renderer.txt || { echo "渲染器缺少 $name" >&2; exit 1; }
done
"$bin/ld.lld" -r joined.o --whole-archive engine/libxc_launcher.a --no-whole-archive -o host-check.o
"$bin/llvm-nm" -u host-check.o > host-externals.txt
for module in rtld main subsdk0 subsdk1 subsdk2 subsdk3 sdk; do
    printf 'nxmod_%s\nnxmod_%s_abi\n' "$module" "$module"
done | LC_ALL=C sort > expected.txt
awk '$NF ~ /^nxmod_/ {print $NF}' host-externals.txt | LC_ALL=C sort > actual.txt
diff -u expected.txt actual.txt
if grep -E ' U (xc2_rt_|xc3n2_ps5_|_Z.*(nxrt|xc2))' host-externals.txt; then exit 1; fi
sha256sum "${archives[@]}" engine/libxc_launcher.a joined.o > SHA256SUMS.txt
if [[ -n ${AGC_IMPORTS:-} ]]; then
    agc=$(realpath "$AGC_IMPORTS")
    builtins=${CLANG_BUILTINS:-/usr/lib/llvm-18/lib/clang/18/lib/linux/libclang_rt.builtins-x86_64.a}
    driver=${RADV_ARCHIVE:-$vk/../libvulkan_radeon.ps5.a}
    echo "0513f789edf6702f5ae092e78d67c8baf526bc611bfb6edb5611992244180816  $driver" | sha256sum -c --status
    # 共享链接只验证依赖。保留系统库的动态导入，不作为 PS5 应用入口。
    "$bin/prospero-clang++" -shared -Wl,--no-dependent-libraries,-z,defs joined.o "$driver" \
        -Wl,--wrap=fclose,--wrap=fflush,--defsym=open_memstream=ps5_open_memstream \
        -lps5platform "$builtins" "$agc/libSceAgc.so" "$agc/libSceAgcDriver.so" \
        -lSceAudioOut -lSceUserService -lScePad -lSceVideoOut -lSceSystemService -o engine-test.so
    "$bin/llvm-strip" --strip-unneeded -o xc2-runtime.so engine-test.so
    "$bin/llvm-nm" -D --defined-only xc2-runtime.so > exports.txt
    for name in xc2_rt_main xc2_rt_set_modules xc2_rt_build_stamp; do
        grep -Fq " T $name" exports.txt
    done
    sha256sum xc2-runtime.so >> SHA256SUMS.txt
fi
sha256sum -c SHA256SUMS.txt
