#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 在 compiler/trial.sh 后执行。这里只检查 ABI 包装和外部引用，不认为函数体已就绪。
set -euo pipefail
umask 077
out=$(realpath "${1:?指定编译目录}")
src=$(realpath "${2:?指定私有模块目录}")
sdk=$(realpath "${PS5_PAYLOAD_SDK:?}")
names=(main sdk subsdk0 rtld subsdk1 subsdk2 subsdk3)
counts=(48973 45922 2033 46 2154 9970 1533)
for i in 3 2 4 6 5 0 1; do
    "$out/test-rtld" "$src/${names[i]}" --entry-only="$i" |
        "$sdk/bin/llvm-nm" - |
        awk -v i="$i" -v n="${counts[i]}" '
            $2=="t" && $3~/^xc_fn_/ {wrap[substr($3,7)]++;a++}
            $1=="U" && $2~/^f_/ {body[substr($2,3)]++;b++}
            $1=="U" && $2=="xc_enter_cpu" {bridge++}
            $3=="xc_entries_"i {table++}
            END {
                if(a!=n || b!=n || bridge!=1 || table!=1) exit 1
                for(k in wrap) if(wrap[k]!=1 || body[k]!=1) exit 1
                print "module",i,"paired",a
            }'
done
