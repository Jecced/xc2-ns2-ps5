// SPDX-License-Identifier: GPL-3.0-or-later
// 使用 PS5 同版本 ImGui 和实际菜单代码，无图形设备、无游戏数据。
#include "../engine/menu_pad.hpp"
#include "../engine/scene.hpp"
#include "../engine/temporal.hpp"
#include "../engine/runtime_entries.hpp"
#include "../engine/builtin.hpp"
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cassert>
#include <chrono>
#include <map>
#include <string>
#include <unistd.h>

namespace xc2::nav {
bool active=true;
bool enabled() { return active; }
void set_enabled(bool on) { active=on; }
}
namespace xc::ps5 {
int method{},running_method{};
bool adaptive=true,low_latency=true,log_failed{};
std::atomic<int> strength{100};
std::atomic<bool> pulse{};
const char* status="关闭";
std::atomic<const char*> cache_status{"测试"};
std::atomic<uint64_t> render_extent{(uint64_t(2560)<<32)|1440};
struct { bool logging{}; double real=54,gen=6,out=60; struct Times {
    double p99_us{};
    Times summarize() { return {}; }
} times; } monitor;
struct { void close() { std::abort(); } } reporter;
}
namespace nxrt {
namespace cheats {
std::vector<RuntimeEntry> runtime_entries(){return {};}
bool set_running(std::size_t,const RuntimeEntry&){return false;}
}
namespace extras {
enum class UpscaleMode {Off,Fsr1};
struct Settings { struct { UpscaleMode mode; double sharpness; } upscale; };
Settings current{};
Settings settings(){return current;}
void set_settings(Settings s){current=s;}
}
namespace audio { float gain{}; void set_master_volume(float f){gain=f;} }
namespace nvn::be::gpu { void pipeline_cache_save(){} }
void log_flush(){}
}
void sceSystemServiceLoadExec(const char*,void*) { std::abort(); }
std::map<std::string,std::string> ini;
bool writable=true;
bool config_write(const char* g,const char* k,const std::string& value) {
    if (writable) ini[std::string(g)+"."+k]=value;
    return writable;
}
bool config_write_keys(const char* g,const std::map<std::string,std::string>& values) {
    for (auto& [k,v]:values) if (!config_write(g,k.c_str(),v)) return false;
    return true;
}
bool config_get_bool(const char* g,const char* k,bool) {return ini[std::string(g)+"."+k]=="true";}
namespace nxrt {
using ::config_write_keys;
int config_get_int(const char* g,const char* k,int fallback) {
    auto it=ini.find(std::string(g)+"."+k);
    return it==ini.end()?fallback:std::stoi(it->second);
}
}
#include "../engine/resolution.hpp"
struct FrameInfo { struct {unsigned width,height;} extent; };
struct OverlayTest {
    float ui_scale=1;
    std::atomic<bool> visible{true};
    int hud_pos=1,res_idx{},fps_idx{},audio_vol{},upscale_idx{},sharp_pct{},lang_idx{};
    bool show_frametime=true;
    std::string status_msg;
    struct {const char* credit_url="github.com/Cloudiny";} legal_notice;
    void ensure_legal_notice(){}
#include "../engine/menu.inc"
};
int main(int argc,char** argv) {
    assert(argc==2);
    ImGui::CreateContext();
    auto& io=ImGui::GetIO();
    io.IniFilename=io.LogFilename=nullptr;
    io.ConfigFlags|=ImGuiConfigFlags_NavEnableGamepad;
    io.BackendFlags|=ImGuiBackendFlags_HasGamepad;
    io.ConfigNavCursorVisibleAlways=true;
    auto* font=io.Fonts->AddFontFromFileTTF(argv[1],18);
    unsigned char* pixels{};
    int w,h;
    io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
    assert(pixels);
    for (char32_t ch : U"格尔特蒙特返航港·ΔY推荐传送地标")
        if (ch) assert(font->IsGlyphInFont(ch));
    xc::ps5::route_available=true;
    OverlayTest s;
    s.visible=false;
    xc::ps5::nav_requests=1;
    s.handle_shortcuts(false);
    assert(!xc2::nav::enabled() && ini.at("xc2.nav_overlay")=="false");
    writable=false;
    xc::ps5::nav_requests=1;
    s.handle_shortcuts(false);
    assert(!xc2::nav::enabled());
    writable=true;
    xc::ps5::nav_requests=1;
    xc::ps5::open_requested=true;
    s.handle_shortcuts(false);
    assert(s.visible && xc2::nav::enabled() && ini.at("xc2.nav_overlay")=="true");
    xc::ps5::nav_requests=1;
    s.handle_shortcuts(false);
    assert(s.visible && xc2::nav::enabled());
    s.status_msg.clear();
    auto frame=[&] {
        io.DisplaySize={1920*s.ui_scale,1080*s.ui_scale};
        ImGui::NewFrame();
        s.draw_ps5_menu({{unsigned(io.DisplaySize.x),unsigned(io.DisplaySize.y)}});
        ImGui::Render();
        assert(ImGui::GetDrawData()->TotalVtxCount>0);
    };
    auto tap=[&](ImGuiKey key) {
        io.AddKeyEvent(key,true);frame();
        io.AddKeyEvent(key,false);frame();frame();
    };
    auto right=ImGuiKey_GamepadDpadRight, left=ImGuiKey_GamepadDpadLeft;
    auto down=ImGuiKey_GamepadDpadDown, press=ImGuiKey_GamepadFaceDown;
    frame();frame();frame();
    tap(right);tap(press);
    assert(xc::ps5::method==1 && ini.at("ps5.framegen")=="1");
    tap(right);tap(press);
    assert(xc::ps5::method==2 && ini.at("ps5.framegen")=="2");
    tap(left);tap(left);tap(press);
    assert(!xc::ps5::method);
    tap(down);tap(press);
    assert(!s.hud_pos && ini.at("ps5.fps_hud_pos")=="0");
    tap(right);tap(press);
    assert(s.hud_pos==1 && s.compact_hud && ini.at("ps5.compact_hud")=="true");
    tap(right);tap(press);
    assert(!s.compact_hud && s.hud_pos==1);
    writable=false;
    tap(left);tap(press);
    assert(!s.compact_hud && s.hud_pos==1 && ini.at("ps5.compact_hud")=="false");
    writable=true;
    auto focus=[&](const char* label) {
        auto* window=ImGui::FindWindowByName("异度之刃 2   /   PS5 设置");
        assert(window);
        for (int i=0;i<16 && GImGui->NavId!=window->GetID(label);++i) tap(down);
        assert(GImGui->NavId==window->GetID(label));
    };
    assert(!xc::ps5::landmark_hint);
    focus("导航模式");tap(press);tap(down);tap(press);
    assert(xc::ps5::nav_mode==2 && ini.at("xc2.nav_mode")=="2");
    writable=false;
    focus("导航模式");tap(press);tap(ImGuiKey_GamepadDpadUp);tap(press);
    assert(xc::ps5::nav_mode==2 && ini.at("xc2.nav_mode")=="2");
    writable=true;
    focus("推荐传送地标");tap(press);
    assert(xc::ps5::landmark_hint && ini.at("ps5.landmark_hint")=="true");
    tap(ImGuiKey_GamepadDpadUp);tap(ImGuiKey_GamepadDpadUp);tap(press);
    assert(!xc2::nav::enabled() && ini.at("xc2.nav_overlay")=="false" && xc::ps5::landmark_hint);
    writable=false;tap(press);
    assert(!xc2::nav::enabled() && ini.at("xc2.nav_overlay")=="false");
    writable=true;tap(press);
    assert(xc2::nav::enabled() && ini.at("xc2.nav_overlay")=="true" && xc::ps5::landmark_hint && xc::ps5::nav_mode==2);
    focus("推荐传送地标");
    writable=false;tap(press);
    assert(xc::ps5::landmark_hint && ini.at("ps5.landmark_hint")=="true");
    writable=true;tap(press);
    assert(!xc::ps5::landmark_hint && ini.at("ps5.landmark_hint")=="false");
    assert(!xc::ps5::nav_banner);
    focus("顶部导航提示");tap(press);
    assert(xc::ps5::nav_banner && ini.at("ps5.nav_banner")=="true" && !xc::ps5::landmark_hint);
    writable=false;tap(press);
    assert(xc::ps5::nav_banner && ini.at("ps5.nav_banner")=="true");
    writable=true;tap(press);
    assert(!xc::ps5::nav_banner && ini.at("ps5.nav_banner")=="false");
    auto prev=ImGuiKey_GamepadL1,next=ImGuiKey_GamepadR1;
    tap(next);assert(s.page==1);
    focus("提前提交一帧（实验）");tap(press);
    assert(s.lead_one && ini.at("nvn.present_ahead")=="1" && ini.at("nvn.acquire_wait")=="true" &&
           ini.at("nvn.snapshot_instances")=="true");
    writable=false;tap(press);
    assert(s.lead_one && ini.at("nvn.present_ahead")=="1");
    writable=true;tap(press);
    assert(!s.lead_one && ini.at("nvn.present_ahead")=="0");
    tap(prev);tap(next);
    focus("时域重建");tap(press);tap(next);assert(s.page==1);
    tap(ImGuiKey_GamepadFaceRight);
    tap(next);assert(s.page==2);
    focus("游戏按键布局");tap(press);tap(down);tap(down);tap(press);
    assert(xc::ps5::layout==2 && ini.at("ps5.button_layout")=="2");
    xc::builtin::session.ready=true;
    tap(next);assert(s.page==3);
    focus("战斗无敌（己方）");tap(press);
    assert(xc::builtin::session.protect);
    focus("经验倍率");tap(press);tap(down);tap(press);
    assert(xc::builtin::session.exp==2);
    focus("金钱倍率");tap(press);tap(down);tap(down);tap(press);
    assert(xc::builtin::session.money==4);
    focus("关闭全部内置金手指");tap(press);
    assert(!xc::builtin::session.protect && xc::builtin::session.exp==1 && xc::builtin::session.money==1);
    focus("即时切换队伍领袖");tap(press);
    assert(ini.at("xc2.party_switch")=="true");
    tap(down);tap(press);
    assert(ini.at("xc2.dual_aegis")=="true");
    tap(prev);tap(prev);assert(s.page==1);
    auto up=ImGuiKey_GamepadDpadUp;
    auto temporal=[&](ImGuiKey direction) {
        focus("时域重建");tap(press);tap(direction);tap(press);
    };
    writable=false;
    temporal(down);
    assert(xc::ps5::temporal_mode==1 && !xc::ps5::temporal_dirty);
    writable=true;
    temporal(down);
    assert(xc::ps5::temporal_mode==2 && ini.at("ps5.temporal_mode")=="2");
    assert(xc::ps5::temporal_dirty.exchange(false));
    temporal(up);temporal(up);
    assert(xc::ps5::temporal_mode==0 && ini.at("ps5.temporal_mode")=="0");
    temporal(down);
    assert(xc::ps5::temporal_mode==1 && xc::ps5::anti_ghost==2);
    focus("抗重影");tap(press);tap(down);tap(press);
    assert(xc::ps5::anti_ghost==3 && ini.at("ps5.anti_ghost")=="3");
    writable=false;
    focus("抗重影");tap(press);tap(up);tap(press);
    assert(xc::ps5::anti_ghost==3 && ini.at("ps5.anti_ghost")=="3");
    writable=true;
    focus("抗重影");tap(press);tap(up);tap(press);
    assert(xc::ps5::anti_ghost==2 && ini.at("ps5.anti_ghost")=="2");
    auto choose_next=[&] {
        focus("内部分辨率");tap(press);tap(down);tap(press);
    };
    auto check=[&](int i,const char* cls,const char* width,const char* height) {
        assert(s.res_idx==i && xc::ps5::resolution_index()==i);
        assert(ini.at("xc2.native_res")==(i==3?"0":"2") && ini.at("xc2.res_class")==cls);
        assert(ini.at("xc2.native_w")==width && ini.at("xc2.native_h")==height);
    };
    choose_next();check(1,"1","3200","1800");
    writable=false;
    choose_next();check(1,"1","3200","1800");
    writable=true;
    choose_next();check(2,"1","3840","2160");
    choose_next();check(3,"0","0","0");
    assert(!xc::ps5::save_resolution(-1) && !xc::ps5::save_resolution(4));
    assert(xc::ps5::save_resolution(0));
    s.res_idx=xc::ps5::resolution_index();
    check(0,"2","2560","1440");
    assert(s.visible);
    writable=false;
    focus("游戏帧率");tap(press);tap(down);tap(press);
    assert(s.fps_idx==0 && !ini.count("xc2.fps"));
    focus("空间放大");tap(press);tap(down);tap(press);
    assert(s.upscale_idx==0 && !ini.count("upscale.mode"));
    s.old_sharp=67;s.old_volume=50;s.old_vibration=85;
    s.sharp_dirty=s.volume_dirty=s.vibration_dirty=true;
    s.flush_sliders();
    assert(s.sharp_pct==67 && nxrt::extras::current.upscale.sharpness==0.67);
    assert(s.audio_vol==50 && nxrt::audio::gain==0.5f && xc::ps5::strength==85);
    tap(prev);tap(prev);assert(s.page==4);
    focus("启动时预热已记录的管线");tap(press);assert(s.boot_warm);
    focus("游戏语言");tap(press);tap(down);tap(press);assert(s.lang_idx==0);
    focus("退出到 PS5 桌面");tap(press);
    tap(next);assert(s.page==4);
    tap(ImGuiKey_GamepadFaceRight);assert(s.visible);
    tap(next);assert(s.page==0);
    writable=true;
    const auto original=ini;
    for (int i=1;i<=2120;++i) {
        xc::ps5::probe_temporal();
        int expected=i<180?1:i<450?2:i<630?0:i<900?2:i<1740?1:i<2100?2:1;
        assert(xc::ps5::temporal_mode==expected && xc::ps5::anti_ghost==2);
    }
    assert(ini==original);
    xc::ps5::method=2;
    s.upscale_idx=1;
    xc::ps5::temporal_active=1;
    for (int scale=1;scale<=2;++scale) {
        s.ui_scale=float(scale);
        io.FontGlobalScale=s.ui_scale;
        if (scale==2) ImGui::GetStyle().ScaleAllSizes(2);
        for (int i=0;i<5;++i) {
            frame();frame();
            auto* win=ImGui::FindWindowByName("异度之刃 2   /   PS5 设置");
            assert(s.page==i && win && win->Active);
            fprintf(stderr,"page %d scale %d content %.0fx%.0f viewport %.0fx%.0f\n",i,scale,
                win->ContentSize.x,win->ContentSize.y,win->InnerRect.GetWidth(),win->InnerRect.GetHeight());
            assert(win->ContentSize.x<=win->InnerRect.GetWidth()-2*win->WindowPadding.x+1);
            assert(!win->ScrollMax.y);
            if (i==4) {
                // 关闭来源行后不留空白，恢复时两种字号都应回到原高度。
                const float full=win->ContentSize.y;
                s.show_port_credit=false;
                frame();frame();
                assert(win->ContentSize.y<full && !win->ScrollMax.y);
                s.show_port_credit=true;
                frame();frame();
                assert(win->ContentSize.y==full);
            }
            tap(next);
        }
    }
    ImGui::DestroyContext();
}
