#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 用独立副本验证旧版到新版的增量组片，清单固定使用上一次完整基准的入口集合。
set -euo pipefail
umask 077
here=$(realpath "$(dirname "$0")/..")
base=$(realpath "${1:?指定旧版空缓存测量目录}")
current=$(realpath "${2:?指定新版含 profile 和 gaps 的目录}")
headers=$(realpath "${3:?指定 nx_integer.sh 输出的目录}/headers.cpp")
reg=$(realpath "${4:?指定 nx_registry.sh 的输出目录}")
pauth=$(realpath "${5:?指定认证运行库 PS5 目标文件}")
source=$(realpath "${XC_EXEFS:?}")
export XC_SITE_DIR=${XC_SITE_DIR:?}
[[ "$current" != "$here" && "$current" != "$here/"* ]] || exit 2
run=$(mktemp -d "$current/incremental-XXXXXXXX")
echo "private test directory $run"
export XC_PRIOR_ENTRIES=$run/entries
python3 -B "$here/tests/check_nx_objects.py" "$base" --allow-partial --partition "$XC_PRIOR_ENTRIES"
cp --reflink=auto "$base"/part-*.trial "$run/"
for pass in 1 2; do
    /usr/bin/time -f 'real=%e maxrss=%M' "$current/profile" "$source" "$headers" "$run" 4 3 2>&1 | tee "$run/$pass.log"
done
python3 -B - "$run" <<'PY'
from pathlib import Path
import re
import sys
def stats(n):
    log = (Path(sys.argv[1]) / f"{n}.log").read_text(encoding="utf-8")
    return tuple(map(int, re.search(r"functions=(\d+)/110631 instructions=(\d+) units=(\d+) hits=(\d+) bytes=(\d+)", log).groups()))
a, b = stats(1), stats(2)
assert a[:3] == b[:3] and a[4] == b[4] and 0 < a[3] <= b[3] == b[2]
PY
python3 -B "$here/tests/check_nx_objects.py" "$run" --incremental --allow-partial \
    --classify "$current/gaps" "$source" --link-pauth "$pauth" --registry "$reg"
