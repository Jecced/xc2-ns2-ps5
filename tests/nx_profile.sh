#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 构建独立的 C++ 转换耗时测试。私有样本和所有目标都留在仓库外。
set -euo pipefail
umask 077
here=$(cd "$(dirname "$0")/.." && pwd)
t=$(realpath "${1:?指定编译目标目录}")
nx=$(realpath "${2:?指定已打补丁的 nxrecomp 根目录}")
export XC_SITE_DIR="${XC_SITE_DIR:-$nx/../../../xc2/sites}"
out=$(realpath "${3:?指定 lift.sh 的构建目录}")
dir=$(realpath "${4:?指定已通过 nx_integer.sh 的目录}")
exefs=$(realpath "${XC_EXEFS:?指定私有程序模块目录}")
sdk=$(realpath "${PS5_PAYLOAD_SDK:?}")
host=$(realpath "${SW_SOURCE:?}/build/ps5/llvm/host")
cap="$SW_SOURCE/build/s9-cpp/deps"
[[ "$t" != "$here" && "$t" != "$here/"* ]] || exit 2
[[ -s "$dir/headers.cpp" && -s "$out/reference/tools/gen_cpp/xc_emitter.hpp" ]] || exit 2
run=$(mktemp -d "$t/profile-XXXXXXXX")
echo "private test directory $run"
cd "$run"
python3 -B "$here/tests/nx_sites.py" "$XC_SITE_DIR"
python3 -B "$here/engine/compiler/embed_sites.py" "$XC_SITE_DIR" xc_sites.hpp
unset XC_SITE_DIR
flags=(-std=c++20 -O1 -ffunction-sections -fdata-sections -I. -I"$here/engine/compiler" -I"$here/engine"
       -I"$nx/include" -I"$out/reference/tools/gen_cpp" -I"$cap/capstone-5.0.9/src/include")
clang++-18 "${flags[@]}" -fsanitize=undefined -fno-sanitize-recover=all "$here/tests/nx_tail.cpp" -o tail
./tail
clang++-18 "${flags[@]}" -fsanitize=undefined -fno-sanitize-recover=all "$here/tests/nx_jump.cpp" \
    "$cap/capstone-build/libcapstone.a" -o jump
./jump
clang++-18 "${flags[@]}" -c "$here/engine/compiler/lift.cpp" -o lift-host.o
"$sdk/bin/prospero-clang++" "${flags[@]}" -c "$here/engine/compiler/lift.cpp" -o lift-target.o
"$sdk/bin/prospero-clang++" "${flags[@]}" -c "$here/tests/nx_profile.cpp" -o profile-target.o
ld.lld-18 -r profile-target.o lift-target.o "$t/clang-target.o" -o verified.o
llvm-nm-18 --undefined-only -C verified.o > undefined.txt
if grep -F 'xc::compiler::' undefined.txt; then exit 3; fi
read -ra system <<<"$("$host/bin/llvm-config" --link-static --system-libs support)"
clang++-18 "${flags[@]}" -fuse-ld=lld -Wl,--gc-sections "$here/tests/nx_profile.cpp" \
    lift-host.o "$t/clang-host.o" "$cap/capstone-build/libcapstone.a" \
    -Wl,--start-group "$host"/lib/libclang*.a "$host"/lib/libLLVM*.a -Wl,--end-group \
    "${system[@]}" -pthread -o profile
for pass in 1 2; do
    /usr/bin/time -f 'real=%e maxrss=%M' ./profile "$exefs" "$dir/headers.cpp" "$run" 4 "${XC_TEST_JOBS:-1}" 2>&1 | tee "$pass.log"
done
python3 -B - <<'PY'
from pathlib import Path
import re
def stats(n):
    log = Path(f"{n}.log").read_text(encoding="utf-8")
    return tuple(map(int, re.search(r"functions=(\d+)/110631 instructions=(\d+) units=(\d+) hits=(\d+) bytes=(\d+)", log).groups()))
a, b = stats(1), stats(2)
assert a[:3] == b[:3] and a[4] == b[4] and a[3] == 0 and b[3] == a[2] > 0
PY
clang++-18 "${flags[@]}" -fsanitize=undefined -fno-sanitize-recover=all "$here/tests/nx_gaps.cpp" \
    "$cap/capstone-build/libcapstone.a" -o gaps
python3 -B "$here/tests/check_nx_objects.py" "$run" --allow-partial --classify ./gaps "$exefs"
if [[ -n ${XC_REFERENCE_LIFT:-} ]]; then
    expected=$(sed -nE 's#^functions=([0-9]+)/.*#\1#p' 1.log)
    ./profile "$exefs" - - --compare | python3 -B "$here/tests/check_nx_leaves.py" "$XC_REFERENCE_LIFT" "$expected"
fi
