#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 只编译固定开源平台源码。引导对象、导入描述和运行库均不从任何现有游戏复制。
# 来源见 Savage Wind ps5/tools/build-title.sh 与 ps5/tooling/PROVENANCE.md。
set -euo pipefail
umask 077
root=$(realpath "$(dirname "$0")/..")
dest=$(realpath -m "${1:?指定工具输出目录}")
sw=$(realpath "${SW_SOURCE:?缺少平台源码}")
sdk=$(realpath "${PS5_PAYLOAD_SDK:?缺少开源平台工具链}")
[[ ! -e "$dest" && ! -L "$1" && "$dest" != "$root" && "$dest" != "$root/"* ]] || exit 2
mkdir -p "$dest/host" "$dest/obj" "$dest/stubs"
native="$sw/ps5/tooling/native"
tool="$dest/host/ps5-native-tool"
cxx=(clang++-18 -std=c++20 -O2 -Wall -Wextra -Werror)
"${cxx[@]}" "$native/native_app_builder.cpp" "$native/self_container.cpp" \
    "$native/elf_object.cpp" "$native/sce_module_writer.cpp" -lz -o "$tool"
"${cxx[@]}" "$native/libc_builder.cpp" -o "$dest/host/libc-builder"
"$dest/host/libc-builder" "$native/runtime/api-surface.txt" "$native/runtime/imports.txt" "$dest/libc.raw.elf"
"$tool" self --sign --in "$dest/libc.raw.elf" --out "$dest/libc.prx"
(cd "$dest"; sha256sum --strict -c "$sw/ps5/runtime/libc.prx.sha256")
cc=(sh "$sw/ps5/tooling/prospero-clang18")
"${cc[@]}" -std=c++20 -O2 -Wall -Wextra -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections \
    -c "$native/app_crt.cpp" -o "$dest/obj/app_crt.o"
stub() {
    "${cc[@]}" -std=c11 -O2 -fPIC -c "$sw/ps5/tooling/ps5-stubs/$2" -o "$dest/obj/$1.o"
    "$sdk/bin/prospero-lld" --shared -soname "$1.prx" -o "$dest/stubs/$1.so" "$dest/obj/$1.o"
}
stub libSceAgc agc_link_stub.c
stub libSceAgcDriver agc_driver_link_stub.c
