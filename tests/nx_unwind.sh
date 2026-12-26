#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
umask 077
here=$(cd "$(dirname "$0")/.." && pwd)
out=$(realpath "${1:?指定 lift.sh 的构建目录}")
nx=$(realpath "${2:?指定已打补丁的 nxrecomp 根目录}")
src=$(realpath "${XC_EXEFS:?}")
sdk=$(realpath "${PS5_PAYLOAD_SDK:?}")
[[ "$out" != "$here" && "$out" != "$here/"* ]] || exit 2
cd "$(mktemp -d "$out/unwind-XXXXXXXX")"
flags=(-std=c++20 -O1 -I"$here/engine/compiler" -I"$here/engine" -I"$nx/include" -I"$out/reference/tools/gen_cpp")
clang++-18 "${flags[@]}" "$here/tests/nx_resume.cpp" -o resume-gen
./resume-gen > generated_resume.inc
clang++-18 "${flags[@]}" -I. -fsanitize=undefined -fno-sanitize-recover=all "$here/tests/nx_resume_run.cpp" -o resume
./resume
clang++-18 "${flags[@]}" -fsanitize=undefined -fno-sanitize-recover=all "$here/tests/nx_unwind.cpp" -o unwind
"$sdk/bin/prospero-clang++" "${flags[@]}" -c "$here/tests/nx_unwind.cpp" -o unwind-target.o
./unwind "$src" | python3 -B "$here/tests/check_nx_unwind.py" "$nx" "$src"
