#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
umask 077
here=$(cd "$(dirname "$0")/.." && pwd)
out=$(realpath "${1:?指定仓库外的测试目录}")
[[ "$out" != "$here" && "$out" != "$here/"* ]] || exit 2
cd "$out"
# teasergames/dbk-recomp 39037e9a662cf24f5ccd6d39aa5c6ebdc124b08b，Eglantine，GPL-3.0-or-later
(cd ampere; sha256sum --check <<'EOF'
b20d3b7e98e699b256ae15eaa90a6aa2a14aa2d7f403f42bcc0717a3b20a467c  common/common_types.h
6ee3e24d23f18c907e2d9b5437e44a533c277d39857e5c77c8c9d21d2ad17684  lower_to_maxwell.h
EOF
)
mkdir -p adapted
python3 -B "$here/engine/compiler/adapt_ampere.py" ampere/lower_to_maxwell.h adapted/lower_to_maxwell.h
flags=(-std=c++20 -O2 -Iadapted -Iampere -I"$here/engine/compiler")
"${PS5_PAYLOAD_SDK:?}/bin/prospero-clang++" "${flags[@]}" -c "$here/engine/compiler/ampere.cpp" -o ampere-target.o
clang++-18 "${flags[@]}" "$here/tests/ampere.cpp" "$here/engine/compiler/ampere.cpp" -o test-ampere
./test-ampere
