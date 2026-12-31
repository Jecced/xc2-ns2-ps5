#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 只读检查安装和更新包。独立运行主机侧组件回归，不连接主机、不需要游戏或可选模型。
set -euo pipefail
umask 077
export PYTHONDONTWRITEBYTECODE=1
root=$(realpath "$(dirname "$0")/..")
build=$(realpath "${1:?指定 build-beta.sh 的输出}")
work=$(realpath -m "${2:?指定仓库外新测试目录}")
[[ ! -e "$work" && ! -L "$2" && "$work" != "$root" && "$work" != "$root/"* &&
    "$work" != "$build" && "$work" != "$build/"* ]] || exit 2
cd "$root"
[[ -r "$build/engine/port/.xc-mode" && $(cat "$build/engine/port/.xc-mode") == 0 ]]
if [[ -e .git ]]; then
    python3 -B tools/public_tree.py --scan
fi
python3 -B tools/package_beta.py "$build" "$build/release" --check
python3 -B engine/check_native_title.py "$build/link/xc2.elf" --build-root "$build" --build-root "$root"
python3 -B tools/link_inventory.py "$build/link" --check
for name in release_bundle link_inventory build_inputs check_release pipeline_recipes public_tree player_guide package_beta boot_report_test pace_report_test turn_report_test; do
    python3 -B "tests/$name.py"
done
python3 -B tests/release_paths.py "$build/engine" --release-only
runtime="$build/engine/port/xc2/third_party/fefw-recomp/runtime"
python3 -B tests/movie_memory_ps5.py "$runtime/third_party/dav1d/include"
python3 -B tests/movie_output.py "$runtime"
python3 -B tests/movie_audio.py "$runtime"
python3 -B tests/movie_lifetime.py "$runtime"
bash tests/menu.sh "$build/engine"
python3 -B tests/kernel_wait.py "$build/engine"
python3 -B tests/resize_pressure.py "$build/engine"
cmake_args=(-S "$root" -B "$work" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON)
if [[ ${XC_TEST_VULKAN:-0} == 1 ]]; then
    cmake_args+=(-DXC_VULKAN=ON "-DVK_INCLUDE=${VK_INCLUDE:?}" "-DMIHAWK_ROOT=${MIHAWK_ROOT:?}")
else
    cmake_args+=(-DXC_VULKAN=OFF)
fi
cmake "${cmake_args[@]}"
cmake --build "$work" --parallel "${JOBS:-8}"
ctest --test-dir "$work" --output-on-failure --no-tests=error
if [[ ${XC_TEST_SHADERS:-0} == 1 ]]; then
    bash tests/shader_predicate.sh "$build" "$work"
    python3 -B tests/vertex_input.py "$build/engine"
fi
