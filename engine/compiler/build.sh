#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 输出到私有构建目录，不向仓库写入生成物。
set -euo pipefail
umask 077
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$(dirname "$here")")
out=$(realpath -m "${1:?指定仓库外目录}")
[[ "$out" != "$root" && "$out" != "$root/"* ]] || exit 2
mkdir -p "$out"
cd "$out"
sw=$(realpath "${SW_SOURCE:?}")
sdk=$(realpath "${PS5_PAYLOAD_SDK:?}")
llvm=$sw/build/ps5/llvm
src=$llvm/llvm-project-18.1.8.src
host=$llvm/host
[[ $("$host/bin/llvm-config" --version) == 18.1.8 ]]
for mode in host target; do
    tree=$llvm/$mode
    cxx=clang++-18
    if [[ $mode == target ]]; then cxx=$sdk/bin/prospero-clang++; fi
    flags=(-std=c++20 -O1 -fno-rtti -ffunction-sections -fdata-sections -I"$here")
    "$cxx" "${flags[@]}" -I"$src/clang/include" -I"$tree/tools/clang/include" \
        -I"$src/llvm/include" -I"$tree/include" -c "$here/clang.cpp" -o "clang-$mode.o"
done
# 与主机程序使用相同版本的编译器库和 PS5 目标，先在本地验证。
libs=(-Wl,--start-group "$host"/lib/libclang*.a "$host"/lib/libLLVM*.a -Wl,--end-group)
read -ra system <<<"$("$host/bin/llvm-config" --link-static --system-libs support)"
clang++-18 -std=c++20 -I"$here" -fuse-ld=lld "$root/tests/clang_object.cpp" clang-host.o \
    "${libs[@]}" "${system[@]}" -pthread -o test-compiler
./test-compiler
