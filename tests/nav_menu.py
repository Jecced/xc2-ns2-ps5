"""在模拟窗口上运行适配后的菜单检测与导航判断，不启动游戏或读写存档。"""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import sys

src = Path(sys.argv[1]) / "port/xc2/xc2/src"
party = (src / "xc2_party_switch.cpp").read_text(encoding="utf-8")
nav = (src / "xc2_nav_overlay.cpp").read_text(encoding="utf-8")
boot = (src / "xc2_boot.cpp").read_text(encoding="utf-8")


def between(s, first, stop):
    start = s.index(first)
    return s[start:s.index(stop, start)]


probe = between(party, "void update_game_menu_state(", "void update_lb_hud(")
condition = between(party, "if (c && (xc2::nav::enabled()", " {")
gate = between(nav, "    const bool menu_open = xc2::party::main_menu_open();", "    const uint64_t mb =")
assert nav.index("apply_world_lod_overrides(mb_base") < nav.index(gate) < nav.index("draw_beacon(c, pr.sx")
assert "std::atomic<bool> g_game_menu_open{false};" in party
callbacks = between(boot, "xc2::nav::draw(c);", "});")
assert all(item in callbacks for item in ("voice::draw(c)", "party::draw_overlay(c)", "prompts::tick()"))

program = r"""
#include <atomic>
#include <cassert>
#include <cstdint>
#include <initializer_list>
#define NXLOG_I(...) ((void)0)
struct Ctx { uint64_t x[32]{}; };
int mode=2, windows=0, probes=0, markers=0, toasts=0;
bool feature_on=false, keyboard=false;
std::atomic<bool> g_game_menu_open{false}, g_restore_pending{false};
struct { bool valid; } g_pre_battle;
namespace xc2::party { bool main_menu_open() { return g_game_menu_open; } }
namespace xc2::nav { bool enabled() { return mode>0; } }
namespace xc2::prompts { bool keyboard_style_active() { return keyboard; } }
uint64_t request_buffer_below_sp(Ctx*) { ++probes; return 42; }
bool ui_window_alive(Ctx*,uint64_t,unsigned kind) {
    assert(kind==0x5f || kind==0x60);
    return windows & (kind==0x5f?1:2);
}
void draw_toast(int,float) { ++toasts; }
""" + probe + """
void tick(Ctx* c) {
    """ + condition + """ update_game_menu_state(c);
}
void draw(int c=0,float scale=1) {
""" + gate + """
    ++markers;
}
int main() {
    Ctx c{};
    for (mode=1;mode<=2;mode++) {
        markers=toasts=probes=0;
        for (int visible : {0,1,1,3,2,2,0,2,0}) {
            windows=visible;
            int before=markers;
            tick(&c);
            draw();
            assert(markers==before+(!windows) && markers==toasts);
            assert(c.x[31]==0 && xc2::party::main_menu_open()==bool(windows));
        }
        assert(probes==9 && markers==3);
    }
    mode=0; probes=markers=toasts=0;
    tick(&c); draw();
    assert(probes==0 && markers==0 && toasts==1);
    keyboard=true; tick(&c); keyboard=false;
    feature_on=true; tick(&c); feature_on=false;
    g_restore_pending=true; tick(&c);
    assert(probes==3);
}
"""
with TemporaryDirectory() as d:
    subprocess.run(["c++", "-std=c++20", "-x", "c++", "-", "-o", "check"], cwd=d,
                   input=program, text=True, encoding="utf-8", check=True)
    subprocess.run(["./check"], cwd=d, check=True)
print("导航菜单检查通过，覆盖两种导航、两个窗口、子菜单交接、关闭和恢复")
