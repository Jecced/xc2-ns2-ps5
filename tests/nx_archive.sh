#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 不需要散文件、Python 转换产物、旧编译库或着色器预加载包。未通过全部转换时返回 4。
set -euo pipefail
umask 077
here=$(realpath "$(dirname "$0")/..")
compiler=$(realpath "${1:?指定 build.sh 输出目录}")
nx=$(realpath "${2:?指定已打补丁的 nxrecomp 根目录}")
out=$(realpath "${3:?指定 lift.sh 输出目录}")
work=$(realpath "${4:?指定移植目录}")
input=$(realpath "${5:?指定私有增强版 NUP}")
[[ "$compiler" != "$here" && "$compiler" != "$here/"* && -f "$input" && ${input,,} == *.nup ]] || exit 2
sdk=$(realpath "${PS5_PAYLOAD_SDK:?}")
host=$(realpath "${SW_SOURCE:?}/build/ps5/llvm/host")
cap=$SW_SOURCE/build/s9-cpp/deps
lib="$work/port/ps5base/third_party/zstd/lib"
run=$(mktemp -d "$compiler/archive-XXXXXXXX")
echo "private test directory $run"
cd "$run"
python3 -B "$here/engine/compiler/embed_sites.py" "$work/source/xc2/xc2/sites" xc_sites.hpp
unset XC_EXEFS XC_SITE_DIR XC_REFERENCE_LIFT XC_PRIOR_ENTRIES
echo '#include <nxrecomp/cxx.h>' > prefix.cpp
"$sdk/bin/prospero-clang++" -std=c++20 -DNX_INLINE_INDIRECT -DNX_NOESCAPE_CTX -DNDEBUG \
    -ffp-contract=off -fno-exceptions -fno-rtti -E -P -I"$nx/include" prefix.cpp -o headers-raw.cpp
python3 -B "$here/engine/compiler/prepare_headers.py" headers-raw.cpp headers.cpp
llvm-objcopy-18 -I binary -O elf64-x86-64 --rename-section .data=.rodata,alloc,load,readonly,data,contents headers.cpp headers.o
flags=(-std=c++20 -O1 -ffunction-sections -fdata-sections -I. -I"$here/engine/compiler" -I"$here/engine"
       -I"$nx/include" -I"$out/reference/tools/gen_cpp" -I"$cap/capstone-5.0.9/src/include" -I"$lib" -DZSTD_DISABLE_ASM)
for mode in target host; do
    cxx=clang++-18
    if [[ $mode == target ]]; then cxx=$sdk/bin/prospero-clang++; fi
    "$cxx" "${flags[@]}" -c "$here/engine/compiler/lift.cpp" -o "lift-$mode.o"
    "$cxx" "${flags[@]}" -c "$here/tests/nx_archive.cpp" -o "archive-$mode.o"
done
ld.lld-18 -r archive-target.o lift-target.o headers.o "$compiler/clang-target.o" -o checked.o
llvm-nm-18 --undefined-only -C checked.o > unresolved.txt
if grep -E 'xc::compiler::|_binary_headers_cpp_' unresolved.txt; then exit 6; fi
mkdir zstd
(cd zstd && cc -O3 -DZSTD_DISABLE_ASM -c "$lib"/{common,decompress}/*.c && ar rcs zstd.a ./*.o)
read -ra system <<<"$("$host/bin/llvm-config" --link-static --system-libs support)"
clang++-18 "${flags[@]}" -fuse-ld=lld -Wl,--gc-sections archive-host.o lift-host.o headers.o "$compiler/clang-host.o" \
    "$here"/engine/{pack,seek,package}.cpp zstd/zstd.a "$cap/capstone-build/libcapstone.a" \
    -Wl,--start-group "$host"/lib/libclang*.a "$host"/lib/libLLVM*.a -Wl,--end-group \
    "${system[@]}" -pthread -lcrypto -l:liblz4.so.1 -o archive
mkdir cache
for pass in 1 2; do
    status=0
    /usr/bin/time -f 'real=%e maxrss=%M' ./archive "$input" "$run/cache" "${XC_TEST_JOBS:-3}" >"cache/$pass.log" 2>&1 || status=$?
    cat "cache/$pass.log"
    [[ $status == 0 || $status == 4 ]] || exit "$status"
    if [[ $pass == 1 ]]; then initial=$status; else [[ $initial == "$status" ]] || exit 7; fi
done
exit "$status"
