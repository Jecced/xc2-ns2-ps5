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
#include "live_settings.hpp"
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
bool test_live_language(const char* automatic) {
    using namespace nxrt::services;
    auto& choice=xc::ps5::live_settings.language;
    const auto& original=profile();
    const auto before=original.language;
    auto check=[&](int index,const char* code) {
        choice=index;
        const auto& p=profile();
        return !std::strcmp(language_code(p.language),code) && original.language==before &&
            p.program_id==original.program_id && p.supported_languages==original.supported_languages;
    };
    bool ok=check(10,"zh-Hans") && check(8,"ja") && check(3,"en-GB") &&
            check(1,"es") && check(11,"zh-Hant") && check(0,automatic);
    choice=-1;
    return ok && &profile()==&original;
}
bool test_4k_intent() {
    xc2::display::set_boot_window_size(3840,2160);
    auto r=xc2::display::resolve_render_intent();
    return r.mode==2 && r.rcls==1 && r.w==3840 && r.h==2160 && !r.ultrawide;
}
"""
Path(sys.argv[2]).write_text(out, encoding="utf-8", newline="\n")
