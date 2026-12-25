#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
umask 077
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$(dirname "$here")")
out=$(realpath "${1:?指定编译器构建目录}")
[[ "$out" != "$root" && "$out" != "$root/"* ]] || exit 2
cd "$out"
sw=$(realpath "${SW_SOURCE:?}")
sdk=$(realpath "${PS5_PAYLOAD_SDK:?}")
nx=$(realpath "${2:?指定 nxrecomp 头文件目录}")
mkdir -p reference
git -C "$sw" archive 9abe0fb672ad3394cef85037640ef05edefb1183 tools/gen_cpp runtime/cpu.h 'runtime/simd*.h' ps5/probe/s8_compat.c | tar -x -C reference
# 只引入解析器与指令发射器，裁掉原作专有的命令行、布局和生成入口。
sed -e '/^#ifdef S9_OUTPUT_SINK/,$d' -e '/^static Instruction instruction(uint32_t w, U pc)$/,+1{
  /^{$/a\    if(auto extra=xc::compiler::extraOp(w,pc); !extra.empty()) return {"op",extra,{},0};
}' reference/tools/gen_cpp/emit.cpp > reference/tools/gen_cpp/xc_emitter.hpp
grep -q 'xc::compiler::extraOp' reference/tools/gen_cpp/xc_emitter.hpp
clang++-18 -std=c++20 -I"$here" "$root/tests/extra_ops.cpp" -o test-ops
./test-ops > synthetic.c
clang-18 -std=gnu11 -Wall -Werror -O2 -DXC_HOST_THREADS -pthread synthetic.c -o synthetic
./synthetic
"$sdk/bin/prospero-clang" -std=gnu11 -Wall -Werror -O2 -c synthetic.c -o synthetic-target.o
cap=$sw/build/s9-cpp/deps
flags=(-std=c++20 -O1 -ffunction-sections -fdata-sections -I"$here" -I"$here/.." -I"$nx" -Ireference/tools/gen_cpp -I"$cap/capstone-5.0.9/src/include")
clang++-18 "${flags[@]}" -c "$here/lift.cpp" -o lift-host.o
clang++-18 "${flags[@]}" -fuse-ld=lld -Wl,--gc-sections "$root/tests/lift_scan.cpp" lift-host.o "$cap/capstone-build/libcapstone.a" -o lift-scan
"$sdk/bin/prospero-clang++" "${flags[@]}" -c "$here/lift.cpp" -o lift-target.o
