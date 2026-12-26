#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 使用独立缓存目录。旧版对照只参与生成后的结果校验。
set -euo pipefail
umask 077
here=$(realpath "$(dirname "$0")/..")
python3 -B -c "import zstandard, elftools"
out=$(realpath "${1:?指定编译目录}")
work=$(realpath "${2:?指定已准备的移植目录}")
input=$(realpath "${3:?指定原始 NUP}")
sw=$(realpath "${SW_SOURCE:?}")
sdk=$(realpath "${PS5_PAYLOAD_SDK:?}")
[[ "$out" != "$here" && "$out" != "$here/"* && -f "$input" && ${input,,} == *.nup ]] || exit 2
run=$(mktemp -d "$out/shader-archive-XXXXXXXX")
echo "private test directory $run"
cd "$run"
llvm=$sw/build/ps5/llvm
host=$llvm/host
xc=$work/port/xc2
rt=$xc/third_party/fefw-recomp/runtime
be=$rt/src/gfx/nvn
lib=$work/port/ps5base/third_party/zstd/lib
src=$xc/xc2/src
m=$out/reference/runtime/nvn/maxwell
flags=(-std=c++20 -O2 -ffunction-sections -fdata-sections -I"$here/engine" -I"$src" -I"$be" -I"$rt/include"
       -I"$rt/../recomp/include" -I"$llvm/llvm-project-18.1.8.src/llvm/include"
       -I"$xc/third_party/miniz" -I"$out/adapted" -I"$out/ampere" -I"$m" -I"$sw/.deps/ps5/shaderc/include")
"$sdk/bin/prospero-clang++" "${flags[@]}" -DXC_PACK_TARGET -D__PROSPERO__ -I"$llvm/target/include" \
    -c "$here/tests/shader_archive.cpp" -o shader-target.o
grep -q '^// ---- the runtime cache' "$be/nvn_shaders.cpp"
sed '/^\/\/ ---- the runtime cache/,$d; /#include <windows.h>/d; /#include <nxrt\//d; /#include <zstd.h>/d' \
    "$be/nvn_shaders.cpp" > refl.cpp
echo '}' >> refl.cpp
python3 -B "$here/engine/compiler/adapt_maxwell.py" "$m/translate.c" translate.c
clang-18 -std=gnu11 -O2 -I"$m" -c translate.c -o translate.o
mkdir zstd
(cd zstd && cc -O3 -DZSTD_DISABLE_ASM -c "$lib"/{common,decompress}/*.c && ar rcs zstd.a ./*.o)
read -ra system <<<"$("$host/bin/llvm-config" --link-static --system-libs support)"
clang++-18 "${flags[@]}" -I"$host/include" -I"$lib" -DZSTD_DISABLE_ASM -fuse-ld=lld -Wl,--gc-sections \
    "$here/tests/shader_archive.cpp" "$here"/engine/compiler/{ampere,spirv}.cpp "$here"/engine/{pack,seek,package,shader_sources}.cpp \
    "$src/xc2_nav_mesh.cpp" refl.cpp translate.o zstd/zstd.a -Wl,--start-group "$host"/lib/libLLVM*.a \
    -Wl,--end-group "${system[@]}" -pthread -l:libshaderc.so.1 -lzstd -l:liblz4.so.1 -o test
mkdir cache
for pass in cold warm; do
    /usr/bin/time -f 'real=%e maxrss=%M' ./test "$input" "$run/cache" "$pass"
done
cache=$run/cache/shader-nup-0
PYTHONPATH="$here/engine" python3 -B -c \
    'from pathlib import Path; import sys; from check_title import check_pack; check_pack(Path(sys.argv[1]))' "$cache"
if [[ -n ${XC_TRIAL_REFERENCE:-} ]]; then
    python3 -B "$here/tests/check_bindings.py" "$cache/spirv/results.tsv" "$XC_TRIAL_REFERENCE"
fi
if [[ -n ${XC_REFERENCE_PACK:-} ]]; then
    python3 -B "$here/tests/compare_shader_pack.py" "$cache" "$XC_REFERENCE_PACK"
fi
python3 -B - "$cache" "$input" <<'PY'
from pathlib import Path
import subprocess
import sys
root, archive = map(Path, sys.argv[1:])
for name in ("source.bin", "programs.bin", "spirv/results.tsv", "spirv.preload.pack"):
    with (root / name).open("r+b") as f:
        f.seek(-1, 2)
        old = f.read(1)
        def write(value):
            f.seek(-1, 2)
            f.write(value)
            f.flush()
        try:
            write(bytes([old[0]^1]))
            subprocess.run(["./test", archive, root.parent, "reject"], check=True)
        finally:
            write(old)
print("四项损坏检查通过")
# 旧版目录可能每个文件都完整，但材质深度的计算结果已经过期。
with (root / "source.bin").open("r+b") as f:
    version = f.read(8)
    if version != b"XSCUPKV3":
        raise ValueError("着色器版本断言需随生成器更新")
    try:
        f.seek(0)
        f.write(b"XSCUPKV2")
        f.flush()
        subprocess.run(["./test", archive, root.parent, "reject"], check=True)
    finally:
        f.seek(0)
        f.write(version)
print("通过旧版本拒绝检查")
PY
./test "$input" "$run/cache" warm
if [[ ${XC_SHADER_RECOVERY:-0} == 1 ]]; then
    python3 -B "$here/tests/shader_recovery.py" "$run/test" "$input" "$cache"
fi
