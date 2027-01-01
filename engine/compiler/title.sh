#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 生成不含个人游戏模块的标题入口。仅使用固定版本的公开源码、交叉编译器和已构建的引擎。
set -euo pipefail
umask 077
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$(dirname "$here")")
engine=$(realpath "${1:?指定引擎目录}")
deps=$(realpath "${2:?指定含 ampere 的 third_party 目录}")
output=$(realpath -m "${3:?指定新的私有构建目录}")
sw=$(realpath "${SW_SOURCE:?}")
sdk=$(realpath "${PS5_PAYLOAD_SDK:?}")
qemu=$(realpath "${XC_QEMU_PAUTH:?指定已核验的 QEMU 源码文件}")
zstd=$(realpath "${XC_ZSTD_ARCHIVE:?指定 zstd v1.5.7 标签源码归档}")
[[ "$output" != "$root" && "$output" != "$root/"* && ! -e "$output" ]] || exit 2
(cd "$engine/bin"; sha256sum -c --status SHA256SUMS.txt)
xc=$engine/port/xc2
rt=$xc/third_party/fefw-recomp/runtime
nx=$rt/../recomp/include
llvm=$sw/build/ps5/llvm
cxx=$sdk/bin/prospero-clang++
cc=$sdk/bin/prospero-clang
mkdir -p "$output"
cd "$output"
bash "$here/build.sh" "$output"
bash "$here/build_zstd.sh" "$output" "$zstd"
bash "$root/tools/prepare-pauth.sh" "$qemu" "$output"
python3 -B "$here/adapt_link.py" "$sw/runtime" linker
python3 -B "$here/embed_sites.py" "$xc/xc2/sites" xc_sites.hpp
mkdir reference adapted
git -C "${XC_SW_GIT:-$sw}" archive 9abe0fb672ad3394cef85037640ef05edefb1183 tools/gen_cpp runtime/nvn/maxwell ps5/probe/s8_compat.c |
    tar -C reference -x
sed -e '/^#ifdef S9_OUTPUT_SINK/,$d' -e '/^static Instruction instruction(uint32_t w, U pc)$/,+1{
  /^{$/a\    if(auto extra=xc::compiler::extraOp(w,pc); !extra.empty()) return {"op",extra,{},0};
}' reference/tools/gen_cpp/emit.cpp > reference/tools/gen_cpp/xc_emitter.hpp
grep -q 'xc::compiler::extraOp' reference/tools/gen_cpp/xc_emitter.hpp
m=reference/runtime/nvn/maxwell
(cd "$deps/ampere"; sha256sum --check <<'EOF'
b20d3b7e98e699b256ae15eaa90a6aa2a14aa2d7f403f42bcc0717a3b20a467c  common/common_types.h
6ee3e24d23f18c907e2d9b5437e44a533c277d39857e5c77c8c9d21d2ad17684  lower_to_maxwell.h
EOF
)
python3 -B "$here/adapt_ampere.py" "$deps/ampere/lower_to_maxwell.h" adapted/lower_to_maxwell.h
python3 -B "$here/adapt_maxwell.py" "$m/translate.c" adapted/translate.c
echo '#include <nxrecomp/cxx.h>' > prefix.cpp
"$cxx" -std=c++20 -DNX_INLINE_INDIRECT -DNX_NOESCAPE_CTX -DNDEBUG -ffp-contract=off \
    -fno-exceptions -fno-rtti -E -P -I"$nx" prefix.cpp -o headers-raw.cpp
python3 -B "$here/prepare_headers.py" headers-raw.cpp headers.cpp
llvm-objcopy-18 -I binary -O elf64-x86-64 --rename-section .data=.rodata,alloc,load,readonly,data,contents headers.cpp headers.o
flags=(-std=c++20 -O2 "-DXC_MAIN_O2=${XC_MAIN_O2:-0}" -ffunction-sections -fdata-sections -fvisibility=hidden -I. -Ilinker -I"$here" -I"$root/engine"
       -I"$xc/xc2/src" -I"$rt/src/gfx/nvn" -I"$rt/include" -I"$nx" -Ireference/tools/gen_cpp
       -I"$sw/build/s9-cpp/deps/capstone-5.0.9/src/include" -I"$xc/third_party/miniz"
       -I"$engine/port/ps5base/third_party/zstd/lib" -Iadapted -I"$deps/ampere" -I"$m" -I"$sw/.deps/ps5/shaderc/include"
       -D__PROSPERO__ -DXC_PACK_TARGET -DXC2_BUILD_STAMP='"xc2-ps5-1e1c3e2"')
"$cc" -std=gnu11 -O2 -I"$m" -c adapted/translate.c -o maxwell.o
"$cc" -std=gnu11 -O2 -c linker/gamecode_link.c -o link.o
"$cc" -O2 -c reference/ps5/probe/s8_compat.c -o compatibility.o
objects=(headers.o clang-target.o link.o compatibility.o maxwell.o zstd-encode.o)
for name in nx_title nx_graphics lift nx_exports nx_tag nx_pauth nx_event ampere spirv; do
    extra=()
    if [[ $name == nx_graphics ]]; then
        extra+=(-I"$llvm/llvm-project-18.1.8.src/llvm/include" -I"$llvm/target/include")
    fi
    echo "compile $name"
    "$cxx" "${flags[@]}" "${extra[@]}" -c "$here/$name.cpp" -o "$name.o"
    objects+=("$name.o")
done
"$sdk/bin/ld.lld" -r "${objects[@]}" -o native-entry.o
"$sdk/bin/llvm-nm" --undefined-only -C native-entry.o > undefined.txt
if grep -E 'xc::compiler::|_binary_headers_cpp_|xc_gamecode_link|nxmod_' undefined.txt; then exit 6; fi
sha256sum native-entry.o > native.sha256
