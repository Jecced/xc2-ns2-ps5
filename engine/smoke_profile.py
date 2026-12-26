"""只编译引擎中的标题配置与渲染意图解析器，不启动窗口或初始化游戏服务。"""
from pathlib import Path
import sys


def extract(path, begin, end):
    text = path.read_text(encoding="utf-8")
    if text.count(begin) != 1 or text.count(end) != 1:
        raise ValueError(f"{path.name} 的配置入口已改变")
    start = text.index(begin)
    return text[start:text.index(end, start)]


root = Path(sys.argv[1])
common = root / "third_party/fefw-recomp/runtime/src/services/common.cpp"
display = root / "xc2/src/display/xc2_native_res.cpp"
save = extract(common, "std::string save_dir() {", "// [fs] tag_textures")
profile = extract(common, "// ---- title profile ", "std::string romfs_dir()")
intent = extract(display, "namespace xc2::display {", "// The dynamic-resolution lock:")
out = r"""// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include "nxrt/config.h"
#include "setup_text.hpp"
#include "nxrt/game.h"
#include "nxrt/log.h"
#include "nxrt/render_quality.h"
#include "nxrt/services.h"
#include "display/xc2_native_res.h"
#include <windows.h>
namespace nxrt::services {
""" + profile + save + "\n}\n" + intent + """
}
const char* read_profile_language() {
    nxrt::services::profile_reload();
    return nxrt::services::language_code(nxrt::services::profile().language);
}
bool test_4k_intent() {
    xc2::display::set_boot_window_size(3840,2160);
    auto r=xc2::display::resolve_render_intent();
    return r.mode==2 && r.rcls==1 && r.w==3840 && r.h==2160 && !r.ultrawide;
}
"""
Path(sys.argv[2]).write_text(out, encoding="utf-8", newline="\n")
