#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""在模拟主机时钟上运行生成后的真实暂停循环，覆盖设置、后台和两者交替。"""
from pathlib import Path
import subprocess
import sys
import tempfile

port = Path(sys.argv[1]) / "port/xc2"
rt = port / "third_party/fefw-recomp/runtime/src/gfx"
fps = (port / "xc2/src/fps/xc2_frame_rate.cpp").read_text(encoding="utf-8")
play = (rt / "play/play.cpp").read_text(encoding="utf-8")
display = (rt / "nvn/nvn_present.cpp").read_text(encoding="utf-8")
assert fps.index("if (home_wait())") < fps.index("if (!pace_game)") < fps.index("nxrt::play::frame_boundary_tick();")
pump = play[play.index("void pump_settings() {"):play.index("void frame_boundary_tick() {")]
assert all(k in pump for k in ("platform::pump_events()", "queue_drain(", "source->poll(", "set_menu_pad(",
                               "if (settings_visible()) nvn::present_last_frame_again()"))
assert 'if (!frozen) { NXFT("present.movie_tick")' in display and "if (!again) counters().presents" in display
assert "if (!again || !frozen) extras::pace_note_present();" in display
code = fps[fps.index("static bool home_wait() {"):fps.index("void arm_frame_boundary(uint64_t main_base) {")]
code = code.replace("steady_clock", "TestClock").replace("std::this_thread::sleep_for", "fake_sleep")
source = r"""
#include "home_pause.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace std::chrono;
#define NXLOG_I(...) ((void)0)
static bool pause_on_home,settings,away,broken;
static int scenario,beats,loops,pumps,resets,cut,flushed;
static uint64_t wall=4000,at;
struct TestClock {
    using time_point=steady_clock::time_point;
    static time_point now() {return time_point(milliseconds(wall));}
};
struct LARGE_INTEGER { uint64_t QuadPart; };
void QueryPerformanceCounter(LARGE_INTEGER* t) {t->QuadPart=wall;}
int sceSystemServiceGetStatus(void* data) {
    auto* out=static_cast<xc::ps5::ShellStatus*>(data);
    out->background=away;
    return broken?-1:0;
}
void xc3n2_ps5_frame_heartbeat(){++beats;}
namespace xc::ps5 {void scene_cut(){++cut;}}
namespace nxrt {
bool config_get_bool(const char*,const char*,bool){return pause_on_home;}
void log_flush(){
    assert(flushed<2 && xc::ps5::home.paused.load()==(flushed==0));
    ++flushed;
}
void diag_progress(){assert(xc::ps5::home.paused && flushed==1);}
namespace platform {bool gamepad_rumble(unsigned,int,int,int){return true;}}
namespace play {
struct Limiter {void reset_schedule(){++resets;}};
Limiter* limiter(){static Limiter l;return &l;}
struct Frames {uint64_t frames;};
Frames frame_clock(){return {42};}
bool settings_visible(){return settings;}
void pump_settings(){
    assert(settings && !away);
    ++pumps;
    ++xc::ps5::menu_draws;
}
}
namespace nvn {
struct Stats {uint64_t presents;};
Stats backend_stats(){return {42};}
}
}
static auto read_clock=[] {return wall;};
void fake_sleep(milliseconds duration){
    using xc::ps5::home;
    ++loops;
    assert(loops<2000 && home.paused && home.tick(read_clock)==at);
    wall+=duration.count();
    if(scenario==0) settings=loops<800;
    if(scenario==1) {
        if(loops==2) away=true;
        if(loops==12) away=false;
        if(loops==15) settings=false;
    }
    if(scenario==2) away=loops<6;
    if(scenario==3) {
        if(loops==2) {settings=false;away=true;}
        if(loops==10) away=false;
    }
}
""" + code + r"""
int main(int argc,char** argv){
    using xc::ps5::home;
    pause_on_home=argc==1;
    auto run=[](int n,bool menu,bool background,bool expected,int draws,int sleeps) {
        settings=menu;away=background;scenario=n;
        loops=pumps=beats=resets=cut=flushed=0;
        wall+=100;
        at=home.tick(read_clock);
        auto epoch=home.seq.load();
        assert(home_wait()==expected && flushed==(expected?2:0));
        assert(!home.paused && home.seq==epoch+(expected?4:0) && home.tick(read_clock)==at);
        assert(pumps==draws && loops==sleeps && beats==expected && cut==expected && resets==expected);
        wall+=17;
        assert(home.tick(read_clock)==at+17);
    };
    run(0,true,false,true,800,800);
    run(1,true,false,true,5,15);
    run(2,false,true,pause_on_home,0,pause_on_home?6:0);
    run(3,true,false,true,2,pause_on_home?10:2);
    broken=true;
    run(4,false,true,false,0,0);
    run(0,true,false,true,800,800);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    inc = Path(__file__).resolve().parents[1] / "engine"
    subprocess.run(["c++", "-std=c++20", "-I", inc, "-x", "c++", "-", "-o", "pause"],
                   input=source, cwd=tmp, encoding="utf-8", check=True)
    for args in ([], ["disable_home"]):
        subprocess.run(["./pause", *args], cwd=tmp, check=True)
print("通过设置暂停、切换后台、仅返回设置、关闭后台暂停、状态读取失败和计时恢复检查")
