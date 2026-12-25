#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
umask 077
here=$(cd "$(dirname "$0")/.." && pwd)
out=$(realpath "${1:?指定已通过 ampere.sh 的构建目录}")
[[ "$out" != "$here" && "$out" != "$here/"* ]] || exit 2
cd "$out"
sw=$(realpath "${SW_SOURCE:?}")
sdk=$(realpath "${PS5_PAYLOAD_SDK:?}")
git -C "$sw" archive 9abe0fb672ad3394cef85037640ef05edefb1183 runtime/nvn/maxwell | tar -C reference -x
m=reference/runtime/nvn/maxwell
python3 -B "$here/engine/compiler/adapt_maxwell.py" "$m/translate.c" adapted/translate.c
flags=(-I"$m" -I"$sw/.deps/ps5/shaderc/include" -I"$here/engine/compiler" -Iadapted -Iampere -O2)
"$sdk/bin/prospero-clang" -std=gnu11 -O2 -I"$m" -c adapted/translate.c -o maxwell-target.o
"$sdk/bin/prospero-clang++" -std=c++20 "${flags[@]}" -c "$here/engine/compiler/spirv.cpp" -o spirv-target.o
"$sdk/bin/prospero-clang++" -std=c++20 "${flags[@]}" -c "$here/engine/compiler/ampere.cpp" -o ampere-target.o
clang-18 -std=gnu11 -O2 -I"$m" -c adapted/translate.c -o maxwell.o
clang++-18 -std=c++20 "${flags[@]}" -DXC_VULKAN_TRIAL "$here/tests/ampere.cpp" \
    "$here"/engine/compiler/{ampere,spirv}.cpp maxwell.o -l:libshaderc.so.1 -lSPIRV-Tools -o test-spirv
./test-spirv
