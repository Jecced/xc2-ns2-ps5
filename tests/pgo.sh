#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 仅使用临时样例，在 Linux 上验证 LLVM 19 插桩、快照、合并、反馈编译和损坏文件拒绝。
set -euo pipefail
umask 077
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
cd "$tmp"
cat > sample.cpp <<'CPP'
int foo(int x) { return x ? x : -9; }
void indirect(void (*p)(), void *d, void *s, int n) { p(); __builtin_memcpy(d, s, n); }
CPP
cat > test.cpp <<'CPP'
#include "pgo_snapshot.hpp"
extern int foo(int);
int main() {
    for (int i=0; i<17; ++i) foo(i);
    if (snapshot("missing/probe.profraw")) return 1;
    return !snapshot("probe.profraw");
}
CPP
common=(-std=c++20 -Os -mllvm -disable-vp -fno-autolink)
clang++-19 -std=c++20 -I"$root/engine" -c test.cpp
clang++-19 "${common[@]}" -fprofile-generate -c sample.cpp
clang++-19 -fuse-ld=lld-19 sample.o test.o -o test
./test
test ! -e probe.profraw.tmp
llvm-profdata-19 merge probe.profraw -o probe.profdata
llvm-profdata-19 show --all-functions --counts probe.profdata | grep -F 'Block counts: [17, 1]'
clang++-19 "${common[@]}" -fprofile-use=probe.profdata -Werror=profile-instr-out-of-date -c sample.cpp
clang++-19 "${common[@]}" -fprofile-use=probe.profdata -Werror=profile-instr-out-of-date -flto=thin -c sample.cpp -o thin.o
echo 'extern int foo(int); int main() { return foo(0) != -9 || foo(17) != 17; }' > smoke.cpp
clang++-19 -fuse-ld=lld-19 -Wl,--lto-O2,--thinlto-jobs=2,--thinlto-cache-dir=cache smoke.cpp thin.o -o smoke
./smoke
test -n "$(find cache -name 'llvmcache-*' -print -quit)"
head -c 100 probe.profraw > broken.profraw
if llvm-profdata-19 merge broken.profraw -o broken.profdata 2>/dev/null; then exit 1; fi
echo 'PGO 快照、反馈编译与 ThinLTO 链接通过'
