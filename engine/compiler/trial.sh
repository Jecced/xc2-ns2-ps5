#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 在仓库外对实机目标做私有编译测试，不保存游戏代码。
set -euo pipefail
umask 077
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$(dirname "$here")")
out=$(realpath "${1:?指定编译器构建目录}")
[[ "$out" != "$root" && "$out" != "$root/"* ]] || exit 2
cd "$out"
sw=$(realpath "${SW_SOURCE:?}")
sdk=$(realpath "${PS5_PAYLOAD_SDK:?}")
host=$sw/build/ps5/llvm/host
cat > prefix.c <<'EOF'
#include "cpu.h"
#include "simd.h"
#include <setjmp.h>
#undef FN_ENTER
#define FN_ENTER(a) ((void)0)
jmp_buf *rt_setjmp_slot(Cpu *c, uint64_t gbuf);
EOF
"$sdk/bin/prospero-clang" -std=gnu11 -O1 -march=x86-64-v3 -E -dD -Ireference/runtime prefix.c > prefix.d
# 删除编译器内建定义和带有本地目录的文件标记，保留宏和内联函数。
awk '/^# 1 "prefix.c" 2/{start=1} start && !/^# [0-9]/' prefix.d > prefix.inc
grep -q '^#define LD64' prefix.inc
cat > include.S <<'EOF'
.section .rodata
.global xc_header_begin,xc_header_end
xc_header_begin:
.incbin "prefix.inc"
xc_header_end:
.section .note.GNU-stack,"",@progbits
EOF
clang-18 -c include.S -o include.o
read -ra system <<<"$("$host/bin/llvm-config" --link-static --system-libs support)"
clang++-18 -std=c++20 -I"$here" -fuse-ld=lld -Wl,--gc-sections "$root/tests/rtld_compile.cpp" \
    clang-host.o lift-host.o include.o "$sw/build/s9-cpp/deps/capstone-build/libcapstone.a" \
    -Wl,--start-group "$host"/lib/libclang*.a "$host"/lib/libLLVM*.a -Wl,--end-group \
    "${system[@]}" -pthread -o test-rtld
dir=$(mktemp -d "$out/check-rtld-XXXXXXXX")
trap 'rm -f -- "$dir/rtld_0.trial"; rmdir "$dir"' EXIT
time ./test-rtld "${2:?指定私有 rtld 路径}" "$dir" | grep 'hits=0$'
time ./test-rtld "$2" "$dir" | grep 'hits=1$'
# 去掉 64 字节测试缓存头，校验 ELF 符号。任何指向缺失来宾函数的引用均为失败。
tail -c +65 "$dir/rtld_0.trial" | "$sdk/bin/llvm-nm" - > "$out/rtld-symbols.txt"
[[ $(grep -c ' T f_' "$out/rtld-symbols.txt") == 46 ]]
if grep ' U f_' "$out/rtld-symbols.txt"; then exit 1; fi
printf 'broken' > "$dir/rtld_0.trial"
./test-rtld "$2" "$dir" | grep 'hits=0$'
