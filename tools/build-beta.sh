#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 用已准备的开源工具链，从干净目录生成原包版安装和更新包。不接入主机。
set -euo pipefail
umask 077
export PYTHONDONTWRITEBYTECODE=1
root=$(realpath "$(dirname "$0")/..")
refs=$(realpath "${1:?指定两个参考仓库的父目录}")
sw=$(realpath "${SW_SOURCE:?指定含固定提交和目标工具链的 Savage Wind 工作树}")
export SW_SOURCE="$sw"
export PS5_PAYLOAD_SDK="${PS5_PAYLOAD_SDK:-$sw/.deps/ps5/ps5-payload-sdk}"
export VK_INCLUDE="${VK_INCLUDE:-$sw/.deps/ps5/radv/include}"
export RADV_ARCHIVE="${RADV_ARCHIVE:-$sw/.deps/ps5/radv/libvulkan_radeon.ps5.a}"
export MIHAWK_ROOT="${MIHAWK_ROOT:-$sw/.deps/ps5/mihawkgen}"
if [[ ${2:-} == --check ]]; then
    exec python3 -B "$root/tools/build_inputs.py" "$refs"
fi
dest=$(realpath -m "${2:?指定全新构建目录}")
[[ ! -e "$dest" && ! -L "$2" && "$dest" != "$root" && "$dest" != "$root/"* &&
   "$dest" != "$sw/"* && "$dest" != "$refs/"* ]] || { echo "需要仓库外新目录" >&2; exit 2; }
# 后续工具会更换工作目录，先固定来自调用者的路径。
for key in PS5_PAYLOAD_SDK VK_INCLUDE RADV_ARCHIVE MIHAWK_ROOT XC_ZSTD_ARCHIVE XC_QEMU_PAUTH BC7ENC_ROOT XC_MEDIA_MIRROR; do
    if [[ -n ${!key:-} ]]; then
        path=$(realpath -m "${!key}")
        export "$key=$path"
    fi
done
cd "$root"
start_tree=
if [[ -e .git ]]; then
    [[ -z $(git status --porcelain --untracked-files=all) ]] || { echo "需要干净的源码树" >&2; exit 2; }
    python3 -B tools/public_tree.py --scan
    start_tree=$(git rev-parse 'HEAD^{tree}')
fi
python3 -B tools/build_inputs.py "$refs" --stage "$dest/sources"
export SW_SOURCE="$dest/sources" XC_SW_GIT="$sw" XC_MANAGED_HOME=1 XC_DEVTOOLS=0
export TITLE_BUILD="$dest/platform" XC_NATIVE_DIR="$dest/native"
bash tools/prepare_platform.sh "$TITLE_BUILD"
bash engine/build.sh "$refs" "$dest/engine"
bash engine/compiler/title.sh "$dest/engine" "$root/third_party" "$XC_NATIVE_DIR"
bash engine/link_title.sh "$dest/engine" --native "$dest/link"
python3 -B tools/link_inventory.py "$dest/link"
bash tools/package-update.sh "$dest/link" "$dest/native" "$dest/update"
python3 -B tools/package_beta.py "$dest" "$dest/release"
if [[ -n ${start_tree:-} ]]; then
    [[ -z $(git status --porcelain --untracked-files=all) && $(git rev-parse 'HEAD^{tree}') == "$start_tree" ]] ||
        { echo '编译期间源码发生变化' >&2; exit 2; }
    printf '%s\n' "$start_tree" > "$dest/source.tree"
fi
echo '安装包和更新包验证完成。'
