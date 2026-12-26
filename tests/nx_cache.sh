#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 只在独立新建的目录中模拟缺片和缓存损坏，不更改基准目录。
set -euo pipefail
umask 077
here=$(realpath "$(dirname "$0")/..")
compiler=$(realpath "${1:?指定 build.sh 输出目录}")
nx=$(realpath "${2:?指定 nxrecomp 根目录}")
out=$(realpath "${3:?指定 lift.sh 输出目录}")
work=$(realpath "${4:?指定移植目录}")
input=$(realpath "${5:?指定私有增强版 NUP}")
cold=$(realpath "${6:?指定同版本 nx_archive.sh 的空缓存运行目录}")
sdk=$(realpath "${PS5_PAYLOAD_SDK:?}")
sw=$(realpath "${SW_SOURCE:?}")
host=$sw/build/ps5/llvm/host
cap=$sw/build/s9-cpp/deps
lib="$work/port/ps5base/third_party/zstd/lib"
[[ "$compiler" != "$here" && "$compiler" != "$here/"* ]] || exit 2
run=$(mktemp -d "$compiler/products-XXXXXXXX")
echo "private test directory $run"
cd "$run"
flags=(-std=c++20 -O1 -ffunction-sections -fdata-sections -I"$cold" -I"$here/engine/compiler" -I"$here/engine"
       -I"$nx/include" -I"$out/reference/tools/gen_cpp" -I"$cap/capstone-5.0.9/src/include" -I"$lib" -DZSTD_DISABLE_ASM)
"$sdk/bin/prospero-clang++" "${flags[@]}" -c "$here/tests/nx_cache.cpp" -o sample.o
ld.lld-18 -r sample.o "$cold/lift-target.o" "$cold/headers.o" "$compiler/clang-target.o" -o checked.o
llvm-nm-18 --undefined-only -C checked.o > unresolved.txt
if grep -E 'xc::compiler::|_binary_headers_cpp_' unresolved.txt; then exit 6; fi
read -ra system <<<"$("$host/bin/llvm-config" --link-static --system-libs support)"
clang++-18 "${flags[@]}" -fuse-ld=lld -Wl,--gc-sections "$here/tests/nx_cache.cpp" "$cold/lift-host.o" \
    "$cold/headers.o" "$compiler/clang-host.o" "$here"/engine/{pack,seek,package}.cpp \
    "$cold/zstd/zstd.a" "$cap/capstone-build/libcapstone.a" \
    -Wl,--start-group "$host"/lib/libclang*.a "$host"/lib/libLLVM*.a -Wl,--end-group \
    "${system[@]}" -pthread -lcrypto -l:liblz4.so.1 -o test
# 在相同的受校验对象上跑一次正式会话，测试分配器不授予堆执行权限。
python3 -B "$here/engine/compiler/adapt_link.py" "$sw/runtime" linker
clang-18 -std=gnu11 -O2 -Wall -Werror -c linker/gamecode_link.c -o host.o
sed -nE 's/^ +XC_API\(([a-zA-Z0-9_]+)\),$/\1/p' "$here/engine/compiler/nx_exports.cpp" > exports.txt
clang++-18 "${flags[@]}" -Ilinker -I"$work/port/xc2/xc2/src" -fuse-ld=lld -Wl,--gc-sections \
    "$here/tests/nx_program.cpp" host.o "$cold/lift-host.o" "$cold/headers.o" "$compiler/clang-host.o" \
    "$here"/engine/{pack,seek,package}.cpp "$cold/zstd/zstd.a" "$cap/capstone-build/libcapstone.a" \
    -Wl,--start-group "$host"/lib/libclang*.a "$host"/lib/libLLVM*.a -Wl,--end-group \
    "${system[@]}" -pthread -lcrypto -l:liblz4.so.1 -o program
mkdir cache
for item in "$cold"/cache/*.trial; do
    filename=$(basename "$item" .trial)
    cp --reflink=auto "$item" "cache/$filename.nxobj"
done
test -s cache/rtld.nxobj
./program "$input" "$run/cache" exports.txt
./test "$input" "$run/cache" 104
mv cache/rtld.nxobj original
./test "$input" "$run/cache" 103
cmp original cache/rtld.nxobj
printf '\x00' | dd of=cache/rtld.nxobj bs=1 seek=64 conv=notrunc status=none
./test "$input" "$run/cache" 103
cmp original cache/rtld.nxobj
./test "$input" "$run/cache" 104

# 可选慢测。对象损坏且文件头内的内容校验值也变化时，整套摘要仍必须拒绝旧缓存。
if [[ ${XC_NX_REPAIR:-0} == 1 ]]; then
    python3 -B - <<'PY'
from pathlib import Path
import hashlib
file=Path("cache/rtld.nxobj")
raw=bytearray(file.read_bytes())
raw[-1]^=1
raw[32:64]=hashlib.sha256(raw[64:]).digest()
file.write_bytes(raw)
PY
    ./test "$input" "$run/cache" 0
    cmp original cache/rtld.nxobj
    ./test "$input" "$run/cache" 104
fi
