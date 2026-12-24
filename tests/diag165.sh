#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
tmp=$(mktemp -d)
mkdir "$tmp/nxrt"
touch "$tmp/nxrt/gfx.h" "$tmp/nxrt/log.h"
g++ -std=c++20 -Wall -Wextra -Werror -Wno-missing-field-initializers -I"$tmp" -Iengine -I"$VK_INCLUDE" tests/diag165.cpp -l:libvulkan.so.1 -o "$tmp/probe"
cd "$tmp"
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json ./probe
