#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 仅在构建程序时准备 QEMU 依赖。主机首次启动无需网络和脚本。
set -euo pipefail
src=$(realpath "${1:?指定 QEMU v9.2.0 的 target/arm/tcg/pauth_helper.c}")
out=$(realpath -e "${2:?指定构建目录}")
tmp=$(mktemp "$out/qemu-XXXXXX")
trap 'rm -f -- "$tmp"' EXIT
cp -- "$src" "$tmp"
echo "6359019622866d3520455269d142bd635acc76d08d602e01f7939eb8661358eb  $tmp" | sha256sum -c - >/dev/null
# 原样保留许可、单元变换和标准算法，排除对 QEMU 设备模型的依赖。
sed -n '1,18p;30,308p' "$tmp" > "$out/xc_qemu_pauth.inc"
