"""在模拟窗口上运行适配后的菜单检测与导航判断，不启动游戏或读写存档。"""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import sys

src = Path(sys.argv[1]) / "port/xc2/xc2/src"
live = (src / "input/xc2_live_input.cpp").read_text(encoding="utf-8")
overlay = (src.parents[2] / "ps5base/ps5/xc3n2_overlay_ps5.cpp").read_text(encoding="utf-8")
assert all(key not in live for key in ("nav::toggle()", "toggle_picker()", "chord_f3", "chord_f4"))
assert "chord1" not in overlay and "chord2" not in overlay and "s.handle_shortcuts(" in overlay
assert overlay.index("s.ribbon_sink.active = false;") < overlay.index("cb(canvas);") < overlay.index("s.nav_ribbon.record(")
assert "rd.view = f.scene_depth_view;" in overlay
assert "impl_->nav_ribbon.shutdown();" in overlay
party = (src / "xc2_party_switch.cpp").read_text(encoding="utf-8")
nav = (src / "xc2_nav_overlay.cpp").read_text(encoding="utf-8")
boot = (src / "xc2_boot.cpp").read_text(encoding="utf-8")


def between(s, first, stop):
    start = s.index(first)
    return s[start:s.index(stop, start)]


probe = between(party, "bool ui_window_alive(", "void update_lb_hud(")
condition = between(party, "if (c && (xc2::nav::enabled()", " {")
gate = between(nav, "    static uint32_t last_draw_map =", "    const uint64_t mb =")
assert nav.index("apply_world_lod_overrides(mb_base") < nav.index(gate) < nav.index("draw_beacon(c, pr.sx")
assert "std::atomic<bool> g_game_menu_open{false};" in party
callbacks = between(boot, "xc2::nav::draw(c);", "});")
assert all(item in callbacks for item in ("voice::draw(c)", "party::draw_overlay(c)", "prompts::tick()"))
projection = between(nav, "struct Projected {", "uint32_t kind_color(")
arrow = between(nav, "void draw_edge_arrow(", "// Every string the overlay")
hint = between(nav, "    // 4. Collect skip-travel landmarks", "    // 4b.")
banner = between(nav, "    // 4c.", "    // 5. Project and draw markers")
loop = between(nav, "    // 5. Project and draw markers", "        // Draw subtle teal pin")

program = r"""
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <initializer_list>
#include <algorithm>
#include <cmath>
#include <vector>
#include "menu_pad.hpp"
#define NXLOG_I(...) ((void)0)
#define XC_DETAIL_I(...) ((void)0)
struct Ctx { uint64_t x[32]{}; };
int mode=2, windows=0, probes=0, markers=0, toasts=0;
bool feature_on=false, keyboard=false, g_probe_reported=false;
std::atomic<bool> g_game_menu_open{false}, g_restore_pending{false};
struct { bool valid; } g_pre_battle;
namespace xc2::party { bool main_menu_open() { return g_game_menu_open; } }
namespace xc2::nav { bool enabled() { return mode>0; } }
namespace xc2::prompts { bool keyboard_style_active() { return keyboard; } }
alignas(16) uint64_t scratch_data[6]{};
const uint64_t scratch_addr=reinterpret_cast<uint64_t>(scratch_data);
constexpr uint64_t g_main_base=0x7100000000ull;
bool mapped=true;
int opened=0,closed=0,looked_up=0;
uint64_t request_buffer_below_sp(Ctx*) { ++probes; return mapped?scratch_addr:0; }
void read_guest(uint64_t at,uint64_t& value) {
    assert(at==scratch_addr+8);
    value=scratch_data[1];
}
namespace nxrt {
// 只模拟游戏函数边界。每次调用都会改动临时寄存器，后一次查询必须有独立的入口状态。
void dispatch_call(Ctx* c,uint64_t fn) {
    assert(c->x[30]==0 && c->x[31]==scratch_addr);
    assert(c->x[12]==0x1234);
    c->x[30]=0x112230;
    c->x[12]=55;
    switch (fn-g_main_base) {
    case 0x3e1300: {
        ++looked_up;
        const auto kind=c->x[0];
        assert(kind==0x5f || kind==0x60);
        c->x[0]=(windows & (kind==0x5f?1:2))?kind:(kind==0x5f?0:~0u);
        break;
    }
    case 0x7891c0:
        assert(c->x[0]==scratch_addr && (c->x[1]==0x5f || c->x[1]==0x60));
        assert(opened==closed && !scratch_data[1]);
        ++opened;
        scratch_data[1]=0x200;
        break;
    case 0x7892a0:
        assert(c->x[0]==scratch_addr && opened==closed+1);
        ++closed;
        break;
    default: assert(false);
    }
}
}
struct Vec3 { float x,y,z; };
bool g_trace=false;
namespace xc::ps5 { bool landmark_hint=false,nav_banner=false; bool detailed_log() { return g_trace; } }
struct LandmarkInfo { Vec3 pos; };
int scans=0,names=0,hints=0;
void collect_landmarks(uint64_t,std::vector<LandmarkInfo>& out) {
    ++scans;
    out.push_back({{43,-1,0}});
}
bool read_landmark_localized_name(uint64_t,const LandmarkInfo&,char* out,size_t n) {
    ++names;
    std::snprintf(out,n,"传送点");
    return true;
}
struct ImVec2 { float x,y; };
struct ImDrawList {
    struct Buffer {
        int Size=0;
        struct Vertex { ImVec2 pos; };
        Vertex operator[](int) {return {{20,30}};}
    } VtxBuffer;
} list;
int arrows=0;
namespace nxrt::gfx {
struct HudCanvas {
    int width=3840, height=2160;
    bool has_scene_vp=true;
    void* draw_list=&list;
    void triangle_filled(float,float,float,float,float,float,uint32_t) const {++arrows;}
};
}
void draw_toast(const nxrt::gfx::HudCanvas&,float) { ++toasts; }
struct NavStrings {
    const char *key_hint="", *custom="custom", *skip="skip", *nav="nav",
               *status_full="full", *status_beacon="beacon";
};
NavStrings nav_strings() { return {}; }
std::atomic<bool> g_debug{false};
int banners=0,lookups=0;
std::string tag;
void draw_cross_map_banner(const nxrt::gfx::HudCanvas&,float,float,const char* label,
                           const char*,const char*,const char*,const char*,uint32_t) {
    ++banners;
    tag=label;
}
template<class... Args> void resolve_cross_map_hint(Args...) { ++lookups; }
void top(bool using_custom_pin,bool cross,int64_t cur_ms) {
    nxrt::gfx::HudCanvas c;
    const uint64_t mb=0;
    float scale=2,s_vis_alpha=1;
    uint32_t map_id=1;
    std::string custom_pin_name="pin";
    struct { bool valid; } offmap{cross};
    std::vector<int> markers;
    if (!cross) markers.push_back(1);
""" + banner + """
}
void draw_beacon(const nxrt::gfx::HudCanvas& c,float x,float y,float,uint32_t,float dist,float,bool,const char* line) {
    assert(x>0 && x<c.width && y>0 && y<c.height && dist>0);
    if (line && *line) {
        assert(std::strcmp(line,">> 传送点 · 43m (ΔY +1m)")==0);
        ++hints;
    }
    ++markers;
    list.VtxBuffer.Size+=4;
}
uint32_t kind_color(int) { return 0; }
struct Marker { Vec3 pos; int kind; float dist,dy; };
float vp[16]={},game_vp[16]={};
""" + projection + arrow + """
""" + probe + """
void tick(Ctx* c) {
    """ + condition + """ update_game_menu_state(c);
}
void draw(bool hide_now=false,float distance=72) {
    nxrt::gfx::HudCanvas c;
    float scale=2, s_vis_alpha=0;
    uint32_t map_id=1;
    int64_t cur_ms=1000;
    const uint64_t mb=0;
    std::vector<Marker> markers={{{0,0,0},0,distance,0}};
""" + gate + """
""" + hint + """
""" + loop + """
    }
}
int main() {
    Ctx c{};
    c.x[12]=0x1234;
    c.x[30]=0x7100100010ull;
    const auto original=c;
    vp[15]=game_vp[15]=1;
    vp[12]=game_vp[12]=4;
    draw();
    assert(markers==1 && arrows==2);
    game_vp[12]=0;
    draw();
    assert(markers==2 && arrows==2);
    vp[12]=0;
    draw(true);
    assert(markers==2);
    draw();
    assert(markers==3 && arrows==2);
    draw(false,138);
    assert(markers==4 && !scans && !names && !hints);
    xc::ps5::landmark_hint=true;
    draw(false,100);
    assert(markers==5 && !scans);
    draw(false,138);
    assert(markers==6 && scans==1 && names==1 && hints==1);
    vp[12]=game_vp[12]=4;
    draw(false,138);
    assert(markers==7 && arrows==4 && scans==2 && names==2 && hints==2);
    xc::ps5::landmark_hint=false;
    draw(false,138);
    assert(markers==8 && arrows==6 && scans==2 && names==2 && hints==2);
    top(false,false,1000);
    top(true,false,1010);
    top(false,true,1020);
    assert(!toasts && !banners && !lookups);
    xc::ps5::nav_banner=true;
    top(false,false,1030);
    assert(banners==1 && tag=="nav");
    top(true,false,1040);
    assert(banners==2 && tag=="custom");
    top(false,true,1050);
    assert(banners==3 && tag=="skip" && lookups==1);
    top(false,false,13000);
    assert(banners==3);
    xc::ps5::nav_banner=false;
    g_debug=true;
    top(false,true,14000);
    assert(banners==3 && lookups==EXPECTED_LOOKUPS);
    g_trace=true;
    g_debug=false;
    xc::ps5::nav_banner=true;
    vp[12]=game_vp[12]=0;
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
    assert(probes==0 && markers==0 && toasts==0);
    keyboard=true; tick(&c); keyboard=false;
    feature_on=true; tick(&c); feature_on=false;
    g_restore_pending=true; tick(&c);
    assert(probes==3);
    g_restore_pending=false;
    using namespace xc::ps5;
    constexpr PadKeys keys{1,2,4,8,16,32};
    for (auto shoulder:{keys.l,keys.r}) {
        MenuPad pad;
        for (unsigned i=0;i<1000;++i) {
            const auto time=i*1000;
            auto press=pad.poll(keys,keys.minus|shoulder,0,time,true,false);
            assert(press.navigation && !press.open && !press.game);
            mode=mode?0:1;
            int before=looked_up;
            for (windows=0;windows<4;++windows) {
                tick(&c);
                assert(!std::memcmp(&c,&original,sizeof c));
                assert(opened==closed);
                if(mode) assert(g_game_menu_open==bool(windows));
            }
            assert(looked_up-before==(mode?6:0));
            assert(!pad.poll(keys,keys.minus|shoulder,0,time+730,true,false).navigation);
            assert(!pad.poll(keys,0,0,time+800,true,false).game);
        }
    }
    mode=1; mapped=false;
    const auto before=looked_up;
    tick(&c);
    assert(before==looked_up && !std::memcmp(&c,&original,sizeof c));
}
"""
developer=(Path(sys.argv[1]) / "port/.xc-mode").read_text(encoding="utf-8").strip()=="1"
program=program.replace("EXPECTED_LOOKUPS", "2" if developer else "1")
with TemporaryDirectory() as d:
    subprocess.run(["c++", "-std=c++20", "-I", str(Path(__file__).resolve().parents[1]/"engine"),
                    "-x", "c++", "-", "-o", "check"], cwd=d,
                   input=program, text=True, encoding="utf-8", check=True)
    subprocess.run(["./check"], cwd=d, check=True)
print("导航检查通过，覆盖两种快捷键共 2000 次切换、独立窗口调用、首次进场、屏外菱形、镜头回退、演出、菜单恢复、地标和顶部提示开关")
