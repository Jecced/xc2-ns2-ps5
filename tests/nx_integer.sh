#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 前置条件为 engine/compiler/build.sh。私有样本仅用于比较，执行用例均为合成输入。
set -euo pipefail
umask 077
here=$(cd "$(dirname "$0")/.." && pwd)
t=$(realpath "${1:?指定编译目录}")
nx=$(realpath "${2:?指定已应用上游补丁的 nxrecomp 根目录}")
sdk=$(realpath "${PS5_PAYLOAD_SDK:?}")
host=$(realpath "${SW_SOURCE:?}/build/ps5/llvm/host")
[[ "$t" != "$here" && "$t" != "$here/"* ]] || exit 2
dir=$(mktemp -d "$t/nx-XXXXXXXX")
echo "private test directory $dir"
cd "$dir"
flags=(-std=c++20 -O2 -I"$here/engine/compiler")
clang++-18 "${flags[@]}" -Wall -Wextra -Werror "$here/tests/nx_integer.cpp" -o test
"$sdk/bin/prospero-clang++" "${flags[@]}" -c "$here/tests/nx_integer.cpp" -o target.o
args=()
if [[ -n ${XC_EXEFS:-} ]]; then args+=("$(realpath "$XC_EXEFS")"); fi
python3 -B "$here/tests/nx_integer.py" "$dir/test" "$nx" "$dir/cases.cpp" "${args[@]}"
clang++-18 -std=c++20 -O1 -fsanitize=undefined -fno-sanitize-recover=all -I"$nx/include" \
    -I"$dir" "$here/tests/nx_execution.cpp" -o execute
./execute
echo '#include <nxrecomp/cxx.h>' > prefix.cpp
"$sdk/bin/prospero-clang++" -std=c++20 -DNX_INLINE_INDIRECT -DNX_NOESCAPE_CTX -DNDEBUG \
    -ffp-contract=off -fno-exceptions -fno-rtti -E -P -I"$nx/include" prefix.cpp -o headers.cpp
read -ra system <<<"$("$host/bin/llvm-config" --link-static --system-libs support)"
clang++-18 -std=c++20 -I"$here/engine/compiler" -fuse-ld=lld "$here/tests/nx_cpp20.cpp" \
    "$t/clang-host.o" -Wl,--start-group "$host"/lib/libclang*.a "$host"/lib/libLLVM*.a \
    -Wl,--end-group "${system[@]}" -pthread -o check
./check headers.cpp cases.cpp compiled.o
"$sdk/bin/llvm-nm" --defined-only compiled.o > symbols
[[ $(grep -c ' T integer_' symbols) == 128 ]]
echo "128 C++20 functions compiled, synthetic execution passed"
