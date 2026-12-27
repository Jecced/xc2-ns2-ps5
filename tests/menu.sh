#!/usr/bin/env bash
# 使用构建目录中固定版本的 ImGui，验证控制器导航及设置写入。
set -euo pipefail
work=$(realpath "${1:?指定引擎工作目录}")
ui="$work/port/ps5base/third_party/imgui"
cd "$(dirname "$0")/.."
bin=$(mktemp -d "$work/menu-test-XXXXXXXX")
trap 'rm -f -- "$bin/menu" "$bin/defaults" "$bin/art"; rmdir -- "$bin"' EXIT
rt="$work/port/xc2/third_party/fefw-recomp/runtime"
c++ -std=c++20 -ffunction-sections -fdata-sections -Wl,--gc-sections -I"$rt/include" tests/native_defaults.cpp "$rt/src/diag/config.cpp" "$rt/src/diag/ini_merge.cpp" -o "$bin/defaults"
"$bin/defaults" examples/1440p-4k.ini.example "$bin/restore-test"
flags=()
if [[ "$(cat "$work/port/.xc-mode")" == 1 ]]; then flags+=(-DXC_DEVTOOLS=1); fi
c++ -std=c++20 "${flags[@]}" -I"$ui" -Iinclude tests/menu.cpp src/storage.cpp "$ui"/{imgui,imgui_widgets,imgui_draw,imgui_tables}.cpp -o "$bin/menu"
"$bin/menu" engine/menu.ttf zh
"$bin/menu" engine/menu.ttf en
c++ -std=c++20 -Iengine -I"$ui" tests/index_art.cpp "$ui"/{imgui,imgui_widgets,imgui_draw,imgui_tables}.cpp -o "$bin/art"
"$bin/art" engine/menu.ttf
python3 tests/prompts.py "$work"
python3 tests/nav_menu.py "$work"
python3 -B tests/jitter_mode.py "$work"
python3 -B tests/live_resolution.py "$work"
python3 -B tests/settings_pause.py "$work"
python3 tests/assists.py "$work"
python3 -B tests/vamm_faults.py "$work"
