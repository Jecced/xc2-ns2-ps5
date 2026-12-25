#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 接续 nx_integer.sh。第四个参数为该测试打印的私有目录，第五个为可选的旧版对照目录。
set -euo pipefail
umask 077
here=$(cd "$(dirname "$0")/.." && pwd)
t=$(realpath "${1:?指定内置编译器目录}")
nx=$(realpath "${2:?指定已应用上游补丁的 nxrecomp 根目录}")
out=$(realpath "${3:?指定 lift.sh 的构建目录}")
dir=$(realpath "${4:?指定已通过 nx_integer.sh 的目录}")
exefs=$(realpath "${XC_EXEFS:?指定私有程序模块目录}")
sdk=$(realpath "${PS5_PAYLOAD_SDK:?}")
host=$(realpath "${SW_SOURCE:?}/build/ps5/llvm/host")
cap="$SW_SOURCE/build/s9-cpp/deps"
[[ "$t" != "$here" && "$t" != "$here/"* ]] || exit 2
[[ -s "$dir/headers.cpp" && -s "$out/reference/tools/gen_cpp/xc_emitter.hpp" ]] || exit 2
old=""
if [[ $# == 5 ]]; then old=$(realpath "$5"); fi
cd "$(mktemp -d "$t/leaves-XXXXXXXX")"
flags=(-std=c++20 -O1 -ffunction-sections -fdata-sections -I"$here/engine/compiler" -I"$here/engine"
       -I"$nx/include" -I"$out/reference/tools/gen_cpp" -I"$cap/capstone-5.0.9/src/include")
clang++-18 "${flags[@]}" -c "$here/engine/compiler/lift.cpp" -o lift-host.o
"$sdk/bin/prospero-clang++" "${flags[@]}" -c "$here/engine/compiler/lift.cpp" -o lift-target.o
read -ra system <<<"$("$host/bin/llvm-config" --link-static --system-libs support)"
clang++-18 "${flags[@]}" -fuse-ld=lld -Wl,--gc-sections "$here/tests/nx_leaves.cpp" \
    lift-host.o "$t/clang-host.o" "$cap/capstone-build/libcapstone.a" \
    -Wl,--start-group "$host"/lib/libclang*.a "$host"/lib/libLLVM*.a -Wl,--end-group \
    "${system[@]}" -pthread -o test-leaf
./test-leaf "$exefs" "$dir/headers.cpp" | "$sdk/bin/llvm-nm" - |
    awk '/ T f_/{a++} / U /{b++} END{print "symbols",a,"undefined",b+0; if(a!=4114 || b)exit 1}'
if [[ -n "$old" ]]; then
    ./test-leaf "$exefs" "$dir/headers.cpp" --compare |
        python3 -B "$here/tests/check_nx_leaves.py" "$old"
fi
