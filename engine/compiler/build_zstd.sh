#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# XC3 的 PS5 宿主只带解压器，压缩符号由占位实现提供。
# 生成独立命名的压缩对象，避免替换正在工作的原包读取路径。
set -euo pipefail
umask 077
here=$(cd "$(dirname "$0")/../.." && pwd)
out=$(realpath "${1:?指定仓库外的编译目录}")
archive=$(realpath "${2:?指定 facebook/zstd 的 v1.5.7 标签源码归档}")
[[ "$out" != "$here" && "$out" != "$here/"* ]] || exit 2
sdk=$(realpath "${PS5_PAYLOAD_SDK:?}")
echo "37d7284556b20954e56e1ca85b80226768902e2edabd3b649e9e72c0c9012ee3  $archive" | sha256sum --check
cd "$out"
dir=$(mktemp -d "$out/encode-XXXXXXXX")
cd "$dir"
tar -xzf "$archive" zstd-1.5.7/lib zstd-1.5.7/LICENSE
src=zstd-1.5.7/lib
"$sdk/bin/prospero-clang" -DZSTD_DISABLE_ASM -DZSTD_LEGACY_SUPPORT=0 -std=gnu11 -O2 \
    -ffunction-sections -fdata-sections -c "$src"/common/*.c "$src"/compress/*.c
"$sdk/bin/ld.lld" -r ./*.o -o combined
"$sdk/bin/llvm-nm" -g --defined-only combined | awk 'NF==3 {print $3,"xc_encoder_"$3}' > symbols
grep -q '^ZSTD_compress ' symbols
"$sdk/bin/llvm-objcopy" --redefine-syms=symbols combined "$out/zstd-encode.o"
cp zstd-1.5.7/LICENSE "$out/ZSTD-LICENSE.txt"
