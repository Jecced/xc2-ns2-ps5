#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 使用不可执行的堆验证链接和绑定。缺少任何入口或有额外导出都返回失败。
set -euo pipefail
umask 077
here=$(realpath "$(dirname "$0")/..")
compiler=$(realpath "${1:?指定编译器工作目录}")
nx=$(realpath "${2:?指定 nxrecomp 根目录}")
out=$(realpath "${3:?指定 lift.sh 输出目录}")
work=$(realpath "${4:?指定移植目录}")
cache=$(realpath "${5:?指定原包缓存目录}")
runtime=$(realpath "${6:?指定来宾辅助函数的可重定位目标}")
images=$(realpath "${XC_EXEFS:?}")
sdk=$(realpath "${PS5_PAYLOAD_SDK:?}")
sw=$(realpath "${SW_SOURCE:?}")
[[ "$compiler" != "$here" && "$compiler" != "$here/"* ]] || exit 2
v=$(mktemp -d "$compiler/binding-XXXXXXXX")
echo "private test directory $v"
cd "$v"
(cd "$work/bin"; sha256sum -c --status SHA256SUMS.txt)
cc=$here/engine/compiler
python3 -B "$cc/adapt_link.py" "$sw/runtime" linker
flags=(-std=c++20 -O1 -Ilinker -I"$nx/include" -I"$here/engine" -I"$cc"
       -I"$out/reference/tools/gen_cpp" -I"$work/port/xc2/xc2/src")
clang-18 -std=gnu11 -O2 -Wall -Werror -c linker/gamecode_link.c -o host.o
clang++-18 "${flags[@]}" -DXC_NATIVE_TEST "$here/tests/nx_link_archive.cpp" host.o -o probe
"$sdk/bin/prospero-clang++" "${flags[@]}" -c "$cc/nx_exports.cpp" -o api.o
"$sdk/bin/prospero-clang++" "${flags[@]}" -c "$here/tests/nx_link_archive.cpp" -o probe.o
"$sdk/bin/prospero-clang" -std=gnu11 -O2 -Wall -Werror -c linker/gamecode_link.c -o target.o
ld.lld-18 -r api.o probe.o target.o "$work/bin/joined.o" "$runtime" -o linked.o
python3 -B - "$here/tests" "$cache" "$cc/nx_exports.cpp" <<'PY'
import hashlib
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0,sys.argv[1])
from check_nx_archive import check_linkage, modules, report

def names(*args):
    return set(subprocess.check_output(["llvm-nm-18","-j",*args],text=True).splitlines())

path=Path(sys.argv[2])
units=report(path/"1.log")[3]
if not 1<=units<=4096:
    raise ValueError("分片数错误")
parts=[f"part-{i}" for i in range(units)]
for stem in parts+modules:
    raw=(path/(stem+".trial")).read_bytes()
    if raw[32:64]!=hashlib.sha256(raw[64:]).digest():
        raise ValueError("缓存摘要不符")
    Path(stem+".o").write_bytes(raw[64:])
check_linkage(Path("."),units)
api=re.findall(r"^        XC_API\((\w+)\),",Path(sys.argv[3]).read_text(encoding="utf-8"),re.M)
if api!=sorted(set(api)) or not api:
    raise ValueError("宿主表不唯一或顺序错误")
used=names("--undefined-only",*(p+".o" for p in parts))
used={name for name in used if name and not name.endswith(":") and not re.fullmatch(r"[fu]_[0-9a-f]+",name)}
if used!=set(api):
    raise ValueError(f"生成目标与宿主表不一致 {sorted(set(api)^used)}")
libc={"__cxa_guard_acquire","__cxa_guard_release","memcpy","memset"}
if set(api)&names("--undefined-only","linked.o")!=libc or not set(api)-libc<=names("--defined-only","linked.o"):
    raise ValueError("引擎宿主表引用错误")
Path("exports.txt").write_text("\n".join(api)+"\n",encoding="utf-8")
print(f"目标所需 {len(api)} 个接口均在宿主表，标准运行库 {len(libc)} 个")
PY
./probe exports.txt "$images" part-*.o main.o sdk.o subsdk0.o rtld.o subsdk1.o subsdk2.o subsdk3.o
