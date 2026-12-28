# SPDX-License-Identifier: GPL-3.0-or-later
"""用正式构建中的显示更新与主视图回调测试切档，不依赖主机或游戏数据。"""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
display = (Path(sys.argv[1]) / "port/xc2/xc2/src/display/xc2_native_res.cpp").read_text(encoding="utf-8")


def section(start, end):
    a = display.index(start)
    return display[a:display.index(end, a)]


def callback(address):
    body = section(f"nxrt::hook_add_entry(main_base + {address},", "\n    });")
    return body[body.index("[]("):] + "\n};\n"


# 只模拟视图记录和外部调用。自动档仍执行原来的主视图重建、预设恢复和输出复位。
source = r"""
#include "dynamic_resolution.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#define NXLOG_I(...) ((void)0)
struct Ctx { uint64_t x[9]{}; };
namespace nxrt::mem {
bool is_mapped(uint64_t a,unsigned) { return a!=0; }
}
namespace nxrt::nvn {
void set_game_viewport_info(unsigned,unsigned,unsigned,unsigned,bool,bool) {}
}
int reported=0;
namespace xc::ps5 {
void note_render(int w,int h) { assert(w*9==h*16); reported=h; }
}
unsigned slot=0;
bool ctx_view_index(uint64_t,unsigned* index) { *index=slot; return true; }
bool lock_render_size() { return false; }
""" + section("struct Xc2LiveResState {", "static void xc2_note_cam_aspect") + r"""
static void xc2_tick_live_res_on_guest() {
    std::lock_guard<std::mutex> lk(g_xc2_live_res.req_mu);
    if (g_xc2_live_res.phase == Xc2LiveResState::Phase::ApplyPathA) {
""" + section("        g_xc2_live_res.uw_aspect.store(16.0f", "    } else if (g_xc2_live_res.phase == Xc2LiveResState::Phase::WaitSettleForPathA)") + r"""
    }
}
auto tick = """ + callback("0x8d9ce0") + "auto rebuild = " + callback("0x844120") + r"""
int main() {
    auto& d=xc::ps5::dynamic_resolution;
    auto& live=g_xc2_live_res;
    uint64_t mgr[320]{},ctx[220]{},view[8]{},up[16]{},preset[10]{};
    mgr[1]=uintptr_t(ctx);
    mgr[2336/8]=uintptr_t(up);
    ctx[0x5e0/8]=uintptr_t(view);
    ctx[1520/8]=uintptr_t(preset);
    Ctx c{};
    auto report=[&](int h,int base) {
        int dims[]={h/9*16,h,base/9*16,base};
        std::memcpy(view+3,dims,sizeof dims);
        c.x[0]=uintptr_t(mgr);
        rebuild(&c,0,nullptr);
    };
    auto set=[&](int index,int h,int base) {
        d.pending=index;
        assert(d.apply_menu(true));
        assert(tick(&c,0,nullptr)==1 && c.x[0]==unsigned(base==1440?2:0));
        assert(live.nat_mode==2 && live.nat_h==h && live.nat_w==h/9*16);
        auto generation=live.nat_scale_gen.load();
        tick(&c,0,nullptr);
        assert(generation==live.nat_scale_gen);
        report(h,base);
        assert(reported==h && !live.has_pending);
        assert(up[6]==((uint64_t(base)<<32)|unsigned(base/9*16)));
    };
    set(xc::ps5::dynamic_60,1440,1440);
    d.request=720;
    d.target=720;
    tick(&c,0,nullptr);
    assert(live.nat_h==720);
    report(720,1440);
    set(0,1440,1440);
    assert(!d.request);
    set(xc::ps5::native_4k,2160,2160);
    d.pending=xc::ps5::automatic;
    assert(d.apply_menu(true));
    tick(&c,0,nullptr);
    assert(live.menu_auto && live.has_pending && !live.nat_mode);
    slot=1;
    report(720,2160);
    assert(live.has_pending && reported==2160);
    slot=0;
    report(720,2160);
    assert(!live.has_pending && !live.menu_auto && !live.lock_720 && reported==720);
    assert(!up[6] && (up[3]>>32)==1 && preset[8]==7);
    assert(tick(&c,0,nullptr)==0);
    set(0,1440,1440);
    set(xc::ps5::native_4k,2160,2160);
    set(xc::ps5::dynamic_60,1440,1440);
    assert(d.request==1440);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "live"
    subprocess.run(["c++", "-std=c++20", "-I", str(root / "engine"), "-x", "c++", "-", "-o", str(exe)],
                   input=source, text=True, encoding="utf-8", check=True)
    subprocess.run([exe], check=True)
print("主视图实时切换、动态降档恢复、自动模式和次视图隔离通过")
