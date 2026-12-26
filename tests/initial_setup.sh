#!/usr/bin/env bash
# 仅在新临时目录测试，原包只读，运行结束后清理测试生成的私有缓存。
set -euo pipefail
umask 077
work=$(realpath "${1:?指定引擎工作目录}")
input=$(realpath "${2:?指定增强版原包}")
[[ -f $input && ${input,,} == *.nup ]]
out=$(mktemp -d "$work/setup-XXXXXXXX")
trap 'rm -rf -- "$out"' EXIT
cd "$(dirname "$0")/.."
lib="$work/port/ps5base/third_party/zstd/lib"
rt="$work/port/xc2/third_party/fefw-recomp/runtime"
src="$work/port/xc2/xc2/src"
ui="$work/port/ps5base/third_party/imgui"
(cd "$out"; cc -O3 -DZSTD_DISABLE_ASM -c "$lib"/{common,decompress}/*.c; ar rcs zstd.a ./*.o)
flags=(-std=c++20 -O3 -ffunction-sections -Wl,--gc-sections -DZSTD_DISABLE_ASM -pthread -Iengine -I"$src" -I"$rt/include" -I"$rt/../recomp/include" -I"$lib")
c++ "${flags[@]}" tests/boot_cache.cpp engine/{pack,seek}.cpp "$out/zstd.a" -o "$out/check-cache"
"$out/check-cache" "$out/synthetic.cache"
bc="$work/bin/engine/bc7enc_rdo-b9438627eef73a1157e84201b6fa6eb2ffd6d9f0"
bc=${BC7ENC_ROOT:-$bc}
t="$work/port/ps5base/third_party"
c++ "${flags[@]}" -I"$work/port/stb" -I"$work/port/xc2/third_party/miniz" -I"$bc" -I"$t/tiling/include" -I"$t/textures/include" \
    "$t/tiling/src/tegra_tiling.cpp" "$bc/bc7enc.cpp" engine/{home_art,buttons,shader_sources}.cpp tests/initial_setup.cpp tests/shader_host.cpp "$src/xc2_nav_mesh.cpp" engine/{pack,seek,package}.cpp \
    "$out/zstd.a" -lcrypto -l:liblz4.so.1 -o "$out/check"
f="$out/input.nup"
ln -s "$input" "$f"
mkdir -p "$out/PPSA89202/sce_sys"
sys="$out/PPSA89202/sce_sys"
printf '%s' '{"titleId":"PPSA89202","attribute3":4456512}' > "$sys/param.json"
# 模拟占位图标，只用于验证登记路径与失败重试。
printf '\211PNG\r\n\032\n\000\000\000\015IHDR\000\000\002\000\000\000\002\000' > "$sys/icon0.png"
python3 -B tools/managed_home.py "$out/PPSA89202"
XC_TEST_PAIR=1 XC_HOME_TEST="$sys" "$out/check" "$f" 5 0
python3 -B tools/check_desktop.py "$sys"
# 同一原包换名，确认初始化不会从头开始。只重命名临时目录内的测试链接。
renamed="$out/异度之刃 2 Switch 2 Edition.NUP"
mv -- "$f" "$renamed"
XC_TEST_PAIR=1 "$out/check" "$renamed" 0 1
mv -- "$renamed" "$f"
"$out/check" "$f" 0 1
cmp "$f.home/pic0.dds" "$f.home/pic1.dds"
# 模拟旧版封面。即使检查值和尺寸仍正确，也应只更新图片，下一次直接命中。
python3 -B - "$f.home/art-v1.bin" <<'PY'
from pathlib import Path
import struct
import sys
marker = Path(sys.argv[1])
record = marker.read_bytes()
assert len(record) == 80 and struct.unpack_from("<I", record, 64)[0] == 3
marker.write_bytes(record[:64] + struct.pack("<I", 2) + record[68:])
PY
"$out/check" "$f" 1 1
"$out/check" "$f" 0 1
cmp "$f.home/pic0.dds" "$sys/pic0.dds"
cmp "$f.home/icon0.png" "$sys/icon0.png"
printf 'bad' > "$f.home/pic0.dds"
"$out/check" "$f" 1 1
cmp "$f.home/pic0.dds" "$f.home/pic1.dds"
printf 'bad' > "$f.audio-v2.cache"
"$out/check" "$f" 1 1
c++ -std=c++20 -Iengine -I"$ui" tests/index_art.cpp "$ui"/{imgui,imgui_widgets,imgui_draw,imgui_tables}.cpp -o "$out/art"
"$out/art" engine/menu.ttf
