#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 复用 nx_archive 和 shader_archive 两个独立测试的构建依赖。测试使用新的私有目录。
set -euo pipefail
umask 077
here=$(realpath "$(dirname "$0")/..")
compiler=$(realpath "${1:?指定 build.sh 输出目录}")
nx=$(realpath "${2:?指定 nxrecomp 根目录}")
out=$(realpath "${3:?指定 lift.sh 输出目录}")
work=$(realpath "${4:?指定移植目录}")
input=$(realpath "${5:?指定私有增强版 NUP}")
cold=$(realpath "${6:?指定同版本 nx_archive.sh 的空缓存运行目录}")
shader=$(realpath "${7:?指定同版本 shader_archive.sh 的运行目录}")
sw=$(realpath "${SW_SOURCE:?}")
[[ "$compiler" != "$here" && "$compiler" != "$here/"* && -f "$input" && ${input,,} == *.nup ]] || exit 2
run=$(mktemp -d "$compiler/pair-XXXXXXXX")
echo "private test directory $run"
cd "$run"
llvm=$sw/build/ps5/llvm
host=$llvm/host
cap=$sw/build/s9-cpp/deps
xc=$work/port/xc2
rt=$xc/third_party/fefw-recomp/runtime
be=$rt/src/gfx/nvn
lib=$work/port/ps5base/third_party/zstd/lib
src=$xc/xc2/src
m=$out/reference/runtime/nvn/maxwell
flags=(-std=c++20 -O2 -ffunction-sections -fdata-sections -I"$cold" -I"$here/engine" -I"$here/engine/compiler"
       -I"$src" -I"$be" -I"$rt/include" -I"$nx/include" -I"$out/reference/tools/gen_cpp"
       -I"$cap/capstone-5.0.9/src/include" -I"$lib" -DZSTD_DISABLE_ASM -I"$llvm/llvm-project-18.1.8.src/llvm/include"
       -I"$xc/third_party/miniz" -I"$out/adapted" -I"$out/ampere" -I"$m" -I"$sw/.deps/ps5/shaderc/include")
read -ra system <<<"$("$host/bin/llvm-config" --link-static --system-libs support)"
clang++-18 "${flags[@]}" -I"$host/include" -fuse-ld=lld -Wl,--gc-sections \
    "$here/tests/native_pair_archive.cpp" "$cold/lift-host.o" "$cold/headers.o" "$compiler/clang-host.o" \
    "$here"/engine/compiler/{ampere,spirv}.cpp "$here"/engine/{pack,seek,package,shader_sources}.cpp \
    "$src/xc2_nav_mesh.cpp" "$shader"/{refl.cpp,translate.o} "$cold/zstd/zstd.a" "$cap/capstone-build/libcapstone.a" \
    -Wl,--start-group "$host"/lib/libclang*.a "$host"/lib/libLLVM*.a -Wl,--end-group \
    "${system[@]}" -pthread -lcrypto -l:libshaderc.so.1 -lzstd -l:liblz4.so.1 -o test
mkdir cache
./test "$input" "$run/cache" invalid
# 挂载原包会创建零长度分页占位。失败时不能生成程序或着色器产物。
[[ -z $(find cache -mindepth 1 '!' '(' -type f -path cache/input.nup.pages-v1.cache -size 0c ')' -print -quit) ]]
for mode in cold warm; do
    /usr/bin/time -f 'real=%e maxrss=%M' ./test "$input" "$run/cache" "$mode"
done
for name in programs.bin source.bin spirv/results.tsv spirv.preload.pack; do
    cmp "$shader/cache/shader-nup-0/$name" "$run/cache/shader-nup-0/$name"
done
echo '程序整体摘要与串行版一致，四份着色器产物逐字节相同'
