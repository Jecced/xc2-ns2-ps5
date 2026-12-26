#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 仅在私有目录产生地址表和临时目标。检查符号配对，不执行任何游戏函数。
set -euo pipefail
umask 077
here=$(realpath "$(dirname "$0")/..")
out=$(realpath "${1:?指定编译目录}")
nx=$(realpath "${2:?指定 nxrecomp 根目录}")
dir=$(realpath "${3:?指定 nx_integer.sh 输出的目录}")
source=$(realpath "${XC_EXEFS:?}")
ref=$(realpath "${XC_REFERENCE_LIFT:?}")
sdk=$(realpath "${PS5_PAYLOAD_SDK:?}")
[[ "$out" != "$here" && "$out" != "$here/"* ]] || exit 2
cd "$(mktemp -d "$out/registry-XXXXXXXX")"
echo "private test directory $PWD"
flags=(-std=c++20 -O1 -I"$here/engine/compiler" -I"$here/engine" -I"$nx/include" -I"$out/reference/tools/gen_cpp")
if [[ -n ${XC_ENGINE_DIR:-} ]]; then
    engine=$(realpath "$XC_ENGINE_DIR")
    flags+=(-DXC_ENGINE_BIND -I"$engine/port/xc2/xc2/src")
fi
clang++-18 "${flags[@]}" -fsanitize=undefined -fno-sanitize-recover=all "$here/tests/nx_registry.cpp" -o gen
"$sdk/bin/prospero-clang++" "${flags[@]}" -D__PROSPERO__ -c "$here/tests/nx_registry.cpp" -o gen-target.o
if [[ -n ${XC_ENGINE_DIR:-} ]]; then
    llvm-nm-18 --undefined-only gen-target.o > interface.txt
    for symbol in xc2_rt_main xc2_rt_build_stamp xc2_rt_set_modules; do grep -wq "$symbol" interface.txt; done
    (cd "$engine/bin"; sha256sum -c --status SHA256SUMS.txt)
    ld.lld-18 -r gen-target.o "$engine/bin/joined.o" -o engine-interface.o
    llvm-nm-18 --undefined-only engine-interface.o > external.txt
    if grep -E ' (xc2_rt_|nxmod_)' external.txt; then exit 6; fi
fi
./gen "$source" .
python3 -B - "$ref" "$dir" <<'PY'
from pathlib import Path
import ast
import re
import subprocess
import sys

ref, compiler = map(Path, sys.argv[1:])
pattern = re.compile(r"\{\s*0x([0-9a-f]+)ULL,\s*([fu]_[0-9a-f]+)\s*\}")
counts = [0, 0]
symbols = 0
for index, name in enumerate("main sdk subsdk0 rtld subsdk1 subsdk2 subsdk3".split()):
    actual = Path(name + ".cpp")
    reference = (ref / name / f"module_{name}.cpp").read_text(encoding="utf-8")
    expected = pattern.findall(reference)
    entries = re.findall(r'  \{ ("(?:\\.|[^"\\])*"), 0x([0-9a-f]+)ULL, ([01]) \},', reference)
    observed = Path(name + ".symbols").read_text(encoding="utf-8").splitlines()
    assert entries and observed == [f"{value} {defined} {ast.literal_eval(label)}" for label, value, defined in entries]
    symbols += len(entries)
    assert expected and pattern.findall(actual.read_text(encoding="utf-8")) == expected
    obj = Path(name + ".o")
    subprocess.run([compiler / "check", compiler / "headers.cpp", actual, obj], check=True)
    names = subprocess.check_output(["llvm-nm-18", "--format=posix", obj], text=True)
    external = {line.split()[0] for line in names.splitlines() if line.split()[1] == "U"}
    assert external == {key for _, key in expected}
    defined = {line.split()[0] for line in names.splitlines() if line.split()[1] == "D"}
    assert {line.split()[0] for line in names.splitlines() if line.split()[1] == "R"} == {f"xc_native_abi_{index}"}
    tables = {f"xc_native_fns_{index}"}
    if any(key.startswith("u_") for _, key in expected):
        tables.add(f"xc_native_resume_{index}")
    assert defined == tables
    for _, key in expected:
        counts[key.startswith("u_")] += 1
assert counts == [110631, 1967], counts
print("registration entries", counts[0], "resume", counts[1], "symbols", symbols)
PY
