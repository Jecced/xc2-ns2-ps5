#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# 只从已检查的独立版 ELF 制作既有安装的更新目录，不读取主机文件、个人游戏或历史安装。
set -euo pipefail
umask 077
here=$(realpath "$(dirname "$0")/..")
link=$(realpath "$1")
compiler=$(realpath "$2")
out=$(realpath -m "$3")
sdk=$(realpath "$PS5_PAYLOAD_SDK")
title=$(realpath "$TITLE_BUILD")
tool="$title/host/ps5-native-tool"
[[ "$out" != "$here" && "$out" != "$here/"* && ! -e "$out" && ! -L "$3" ]] || {
    echo '请指定仓库外的新目录' >&2
    exit 2
}
[[ -x "$tool" && -f "$link/xc2.elf" && ! -L "$link/xc2.elf" && -e "$compiler/native-entry.o" ]]
if [[ -e "$here/.git" ]]; then
    python3 -B "$here/tools/check_release.py" --history
fi
python3 -B "$here/engine/check_native_title.py" "$link/xc2.elf" \
    --build-root "$here" --build-root "$compiler" --build-root "$sdk" --build-root "$title"
mkdir "$out"
mkdir "$out/files" "$out/files/licenses"
"$tool" link --in "$link/xc2.elf" --out "$out/eboot.elf" --stub-dir "$sdk/target/lib" \
    --stub "$title/stubs/libSceAgc.so" --stub "$title/stubs/libSceAgcDriver.so" \
    --stub "$link/stubs/libSceIme.so" --module-sdk 0x02000009 --companion-sdk 0x08050001 --file-name eboot.elf
"$tool" self --sign --in "$out/eboot.elf" --out "$out/files/eboot.bin" --magic 0x1D3D154F
"$tool" self --inspect --file "$out/files/eboot.bin" >/dev/null
(cd "$out/files" && sha256sum eboot.bin) > "$out/eboot.sha256"
cp "$link/BC7ENC-LICENSE.txt" "$link/FidelityFX-LICENSE.txt" "$compiler/ZSTD-LICENSE.txt" \
   "$here/LICENSE" "$here/NOTICE" "$here/SOURCES.md" "$out/files/"
cp "$here/licenses/SavageWind-MIT.txt" "$here/licenses/NotoSansSC-OFL.txt" "$here/licenses/ThirdParty.txt" "$out/files/licenses/"
cp "$here/examples/1440p-4k.ini.example" "$out/files/xc2ns2.ini"
python3 -B "$here/tools/check_release.py" --update "$out/files" --sha256 "$(cut -d' ' -f1 "$out/eboot.sha256")" \
    --link "$link" --compiler "$compiler"
echo '更新内容仅限 files 子目录，保留玩家数据目录中的配置与存档。'
