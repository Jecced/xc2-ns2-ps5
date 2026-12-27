# SPDX-License-Identifier: GPL-3.0-or-later
"""直接测试移植后的投影偏移判断和返回路径。测试中没有电脑端配置或图形设备。"""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
port = Path(sys.argv[1]) / "port/xc2"
display = (port / "xc2/src/display/xc2_native_res.cpp").read_text(encoding="utf-8")
replay = (port / "third_party/fefw-recomp/runtime/src/gfx/nvn/api_dlss_replay.cpp").read_text(encoding="utf-8")
assert "const int mode = xc::ps5::temporal_mode.load();" in replay
assert "mode == 0 ? Upscaler::Bilinear : Upscaler::Taau" in replay
check = display.index("static bool upscaler_is_spatial()")
hook = display.index("if (upscaler_is_spatial())", display.index("hook_add_entry(main_base + 0x83f660"))
source = r"""
#include "temporal.hpp"
#include <cassert>
#include <cstring>
namespace nxrt::mem {
bool is_mapped(uint64_t a,unsigned size) {return a && size==8;}
}
struct Context { uint64_t x[9]{}; };
""" + display[check:display.index("\n}", check)+2] + """
int project(Context* c) {
""" + display[hook:display.index("\n    });", hook)] + """
}
int main() {
    using namespace xc::ps5;
    for (int mode:{1,0,2,0,1,2,-1}) {
        temporal_active=mode==0?1:0; // 模拟尚未送显的旧帧。
        select_temporal(mode,2);
        float shift[2]{.25f,-.375f};
        Context c;
        c.x[8]=reinterpret_cast<uintptr_t>(shift);
        assert(project(&c)==int(mode==0));
        if (mode==0) assert(shift[0]==0 && shift[1]==0);
        else assert(shift[0]==.25f && shift[1]==-.375f);
    }
}
"""
with tempfile.TemporaryDirectory() as work:
    subprocess.run(["c++", "-std=c++20", "-I", str(root / "engine"), "-x", "c++", "-", "-o", "test"],
                   input=source, cwd=work, text=True, encoding="utf-8", check=True)
    subprocess.run(["./test"], cwd=work, check=True)
print("投影偏移跟随 PS5 抗锯齿选项，切换及旧帧滞后测试通过")
