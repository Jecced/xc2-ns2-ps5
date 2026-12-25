#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 复用 reflect_trial.sh 的独立测试程序，串行和三路分别创建新包并按字节核对。
set -euo pipefail
umask 077
here=$(cd "$(dirname "$0")/.." && pwd)
compiled=$(realpath "${1:?指定反射测试程序}")
blocks=$(realpath "${2:?指定私有样本目录}")
results=$(realpath "${3:?指定对照表}")
out=$(realpath "${4:?指定独立测试目录}")
[[ "$out" != "$here" && "$out" != "$here/"* ]] || exit 2
cd "$(mktemp -d "$out/shader-jobs-XXXXXXXX")"
echo "private test directory $PWD"
if XC_SHADER_JOBS=4 "$compiled" </dev/null; then exit 3; else [[ $? == 7 ]]; fi
if printf 'x' | XC_SHADER_JOBS=3 "$compiled"; then exit 4; else [[ $? == 2 ]]; fi
for jobs in 1 3; do
    python3 -B "$here/tests/ampere_input.py" "$blocks" "$results" |
        XC_SHADER_JOBS=$jobs /usr/bin/time -f 'real=%e maxrss=%M' "$compiled" "cache$jobs" > "$jobs.tsv"
    python3 -B "$here/tests/check_bindings.py" "cache$jobs/spirv/results.tsv" "$results"
done
cmp 1.tsv 3.tsv
cmp cache1/spirv.preload.pack cache3/spirv.preload.pack
cmp cache1/spirv/results.tsv cache3/spirv/results.tsv
