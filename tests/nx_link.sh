#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
umask 077
here=$(realpath "$(dirname "$0")/..")
compiler=$(realpath "${1:?指定编译器工作目录}")
nx=$(realpath "${2:?指定 nxrecomp 根目录}")
sdk=$(realpath "${PS5_PAYLOAD_SDK:?}")
sw=$(realpath "${SW_SOURCE:?}")
[[ "$compiler" != "$here" && "$compiler" != "$here/"* ]] || exit 2
v=$(mktemp -d "$compiler/link-XXXXXXXX")
echo "private test directory $v"
cd "$v"
python3 -B "$here/engine/compiler/adapt_link.py" "$sw/runtime" linker
san=(-fsanitize=address,undefined -fno-sanitize-recover=all)
flags=(-std=c++20 -O1 -Ilinker -I"$nx/include" -I"$here/engine" -I"$here/engine/compiler")
target="$sdk/bin/prospero-clang++"
clang-18 -std=gnu11 -O1 -Wall -Werror "${san[@]}" -c linker/gamecode_link.c -o host.o
"$sdk/bin/prospero-clang" -std=gnu11 -O2 -Wall -Werror -c linker/gamecode_link.c -o target.o
echo '#include "nx_link.hpp"' >check.cpp
"$target" "${flags[@]}" -c check.cpp -o check.o
sample() {
    "$target" "${flags[@]}" -fPIC -fno-plt -ffunction-sections -fdata-sections -fvisibility=hidden \
        -c "$here/tests/nx_link_sample.cpp" "$@"
}
sample -DSAMPLE_BODY -o functions.o
sample -o table.o
sample -DSAMPLE_BAD -o invalid.o
sample -DSAMPLE_BODY -DSAMPLE_UNKNOWN -o extra.o
clang++-18 "${flags[@]}" "${san[@]}" "$here/tests/nx_link.cpp" host.o -o test
./test functions.o table.o invalid.o extra.o
