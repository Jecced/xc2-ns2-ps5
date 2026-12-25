#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# tests/spirv_trial.sh 完成后，从标准输入读取 ampere_input.py 产生的私有样本流。
set -euo pipefail
umask 077
here=$(cd "$(dirname "$0")/.." && pwd)
out=$(realpath "${1:?指定编译目录}")
work=$(realpath "${2:?指定已准备的 XC2 引擎}")
sw=$(realpath "${SW_SOURCE:?}")
[[ "$out" != "$here" && "$out" != "$here/"* ]] || exit 2
cd "$out"
t=$(mktemp -d "$out/bindings-XXXXXXXX")
rt="$work/port/xc2/third_party/fefw-recomp/runtime/src/gfx/nvn"
m=reference/runtime/nvn/maxwell
clang++-18 -std=c++20 -I"$here/engine/compiler" -fsanitize=undefined -fno-sanitize-recover=all \
    "$here/tests/nx_storage.cpp" -o "$t/storage"
"$t/storage"
clang++-18 -std=c++20 -I"$here/engine/compiler" "$here/tests/preload_integrity.cpp" -lzstd -o "$t/integrity"
"$t/integrity" "$t/negative"
# 仅在构建目录提取平台无关的反射逻辑，不引入 Windows 缓存和文件接口。
grep -q '^// ---- the runtime cache' "$rt/nvn_shaders.cpp"
sed '/^\/\/ ---- the runtime cache/,$d; /#include <windows.h>/d; /#include <nxrt\//d; /#include <zstd.h>/d' \
    "$rt/nvn_shaders.cpp" > "$t/refl.cpp"
echo '}' >> "$t/refl.cpp"
clang++-18 -std=c++20 -I"$rt" -O2 -c "$t/refl.cpp" -o "$t/ref.o"
python3 -B "$here/engine/compiler/adapt_maxwell.py" "$m/translate.c" "$t/translate.c"
clang-18 -std=gnu11 -O2 -I"$m" -c "$t/translate.c" -o "$t/m.o"
clang++-18 -O2 -pthread -std=c++20 -I"$rt" -I"$m" -I"$sw/.deps/ps5/shaderc/include" \
    -I"$here/engine/compiler" -Iadapted -Iampere "$here/tests/reflect_trial.cpp" \
    "$here"/engine/compiler/{ampere,spirv}.cpp "$t/ref.o" "$t/m.o" \
    -l:libshaderc.so.1 -lSPIRV-Tools -lzstd -o "$t/test"
echo "private test directory $t"
"$t/test" "$t/cache" > "$t/bindings.tsv"
PYTHONPATH="$here/engine" python3 -B -c \
    'from pathlib import Path; import sys; from check_title import check_pack; check_pack(Path(sys.argv[1]))' "$t/cache"
if [[ -n ${XC_TRIAL_REFERENCE:-} ]]; then
    python3 -B "$here/tests/check_bindings.py" "$t/cache/spirv/results.tsv" "$XC_TRIAL_REFERENCE"
fi
