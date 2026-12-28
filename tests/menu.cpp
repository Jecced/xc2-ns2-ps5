// SPDX-License-Identifier: GPL-3.0-or-later
// 使用 PS5 同版本 ImGui 和实际菜单代码，无图形设备、无游戏数据。
#include <filesystem>
#include <fstream>
#include "../engine/save_library.hpp"
#include "../engine/sky_probe.hpp"
#include "../engine/menu_pad.hpp"
#include "../engine/home_pause.hpp"
#include "../engine/setup_text.hpp"
#include "../engine/scene.hpp"
#include "../engine/live_settings.hpp"
#include "../engine/temporal.hpp"
#include "../engine/runtime_entries.hpp"
#include "../engine/menu_defaults.hpp"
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
std::atomic<const char*> cache_status{"校验通过"};
std::atomic<uint64_t> render_extent{(uint64_t(2560)<<32)|1440};
struct { bool logging{}; double real=54,gen=6,out=60; struct Times {
    double p99_us=18500;
} times;
const Times& timing() const { return times; }
} monitor;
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
namespace xc::ps5 {
int restores{};
bool restore_menu_settings() {
    ++restores;
    if (!writable) return false;
    for (auto v:display_defaults) config_write(v.section,v.key,v.value);
    for (auto v:menu_defaults) config_write(v.section,v.key,v.value);
    return true;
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
    assert(argc==3);
    ImGui::CreateContext();
    auto& io=ImGui::GetIO();
    io.IniFilename=io.LogFilename=nullptr;
    io.ConfigFlags|=ImGuiConfigFlags_NavEnableGamepad;
    io.BackendFlags|=ImGuiBackendFlags_HasGamepad|ImGuiBackendFlags_RendererHasTextures;
    io.ConfigNavCursorVisibleAlways=true;
    auto* font=io.Fonts->AddFontFromFileTTF(argv[1],18);
    assert(font);
    for (char32_t ch : U"格尔特蒙特返航港·ΔY推荐传送地标游戏已暂停删除备份当前进度确认取消天空白光对照泛光关闭面板后切换分辨率动态调整提前提交需重启游戏")
        if (ch) assert(font->IsGlyphInFont(ch));
    xc::ps5::route_available=true;
    OverlayTest s;
    s.zh=std::string_view(argv[2])=="zh";
    assert(std::string_view(s.local_status("暂停"))==(s.zh?"未知":"Unknown"));
    assert(std::string_view(s.local_status("界面分离"))==(s.zh?"已分离界面":"Separate HUD"));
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
    xc::ps5::home.change(true,[]{return uint64_t(150);});
    int height=1080;
    auto frame=[&] {
        io.DisplaySize={float(height*16/9),float(height)};
        ImGui::NewFrame();
        s.draw_ps5_menu({{unsigned(io.DisplaySize.x),unsigned(io.DisplaySize.y)}});
        ImGui::Render();
        for (auto* tex:ImGui::GetPlatformIO().Textures) {
            if (tex->Status==ImTextureStatus_WantDestroy) {
                tex->SetTexID(ImTextureID_Invalid);
                tex->SetStatus(ImTextureStatus_Destroyed);
            } else {
                tex->SetTexID(1);
                tex->SetStatus(ImTextureStatus_OK);
            }
        }
        assert(ImGui::GetDrawData()->TotalVtxCount>0);
    };
    auto tap=[&](ImGuiKey key) {
        io.AddKeyEvent(key,true);frame();
        io.AddKeyEvent(key,false);frame();frame();
    };
    auto right=ImGuiKey_GamepadDpadRight, left=ImGuiKey_GamepadDpadLeft;
    auto down=ImGuiKey_GamepadDpadDown, press=ImGuiKey_GamepadFaceDown;
    frame();frame();frame();
    // 并排单选只在确认时写入，焦点经过另一档不触发帧生成重建。
    tap(right);
    assert(!xc::ps5::method && !ini.count("ps5.framegen"));
    tap(press);
    assert(xc::ps5::method==1 && ini.at("ps5.framegen")=="1");
    tap(right);tap(press);
    assert(xc::ps5::method==2 && ini.at("ps5.framegen")=="2");
    tap(left);tap(left);tap(press);
    assert(!xc::ps5::method && !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup));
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
        auto* window=ImGui::FindWindowByName(s.tr("异度之刃 2   /   PS5 设置","Xenoblade Chronicles 2   /   PS5 Settings"));
        assert(window);
        for (int i=0;i<16 && GImGui->NavId!=window->GetID(label);++i) tap(down);
        if(GImGui->NavId!=window->GetID(label)) fprintf(stderr,"missing: %s\n",label);
        assert(GImGui->NavId==window->GetID(label));
    };
    auto radio=[&](const char* label,int count,int target) {
        auto* window=ImGui::FindWindowByName(s.tr("异度之刃 2   /   PS5 设置","Xenoblade Chronicles 2   /   PS5 Settings"));
        auto index=[&] {
            for(int i=0;i<count;++i) {
                const auto key=std::string("###")+label+"-"+std::to_string(i);
                if(GImGui->NavId==window->GetID(key.c_str())) return i;
            }
            return -1;
        };
        auto old=ini;
        for(int i=0;i<18 && index()<0;++i) tap(down);
        assert(index()>=0);
        for(int i=0;i<count && index()!=target;++i) tap(index()>target?left:right);
        assert(index()==target && old==ini);
        tap(press);
        assert(!ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup));
    };
    auto choose=[&](const char* label,int from,int target) {
        const auto row=std::string("##")+label;
        focus(row.c_str());
        const auto id=GImGui->NavId;
        const auto old=ini;
        tap(press);
        auto* list=ImGui::FindWindowByName(label);
        assert(list && list->Active && !list->ScrollMax.x && !list->ScrollMax.y);
        assert(ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup));
        for (int i=from;i!=target;i+=from<target?1:-1) tap(from<target?down:ImGuiKey_GamepadDpadUp);
        assert(ini==old);
        tap(press);
        assert(!ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup));
        assert(GImGui->NavId==id);
    };
    assert(!xc::ps5::landmark_hint);
    radio(s.tr("导航模式","Guidance mode"),2,1);
    assert(xc::ps5::nav_mode==2 && ini.at("xc2.nav_mode")=="2");
    writable=false;
    radio(s.tr("导航模式","Guidance mode"),2,0);
    assert(xc::ps5::nav_mode==2 && ini.at("xc2.nav_mode")=="2");
    writable=true;
    focus(s.tr("推荐传送地标","Fast travel hints"));tap(press);
    assert(xc::ps5::landmark_hint && ini.at("ps5.landmark_hint")=="true");
    tap(ImGuiKey_GamepadDpadUp);tap(ImGuiKey_GamepadDpadUp);tap(press);
    assert(!xc2::nav::enabled() && ini.at("xc2.nav_overlay")=="false" && xc::ps5::landmark_hint);
    writable=false;tap(press);
    assert(!xc2::nav::enabled() && ini.at("xc2.nav_overlay")=="false");
    writable=true;tap(press);
    assert(xc2::nav::enabled() && ini.at("xc2.nav_overlay")=="true" && xc::ps5::landmark_hint && xc::ps5::nav_mode==2);
    focus(s.tr("推荐传送地标","Fast travel hints"));
    writable=false;tap(press);
    assert(xc::ps5::landmark_hint && ini.at("ps5.landmark_hint")=="true");
    writable=true;tap(press);
    assert(!xc::ps5::landmark_hint && ini.at("ps5.landmark_hint")=="false");
    assert(!xc::ps5::nav_banner);
    focus(s.tr("顶部导航提示","Guidance banner"));tap(press);
    assert(xc::ps5::nav_banner && ini.at("ps5.nav_banner")=="true" && !xc::ps5::landmark_hint);
    writable=false;tap(press);
    assert(xc::ps5::nav_banner && ini.at("ps5.nav_banner")=="true");
    writable=true;tap(press);
    assert(!xc::ps5::nav_banner && ini.at("ps5.nav_banner")=="false");
    auto prev=ImGuiKey_GamepadL1,next=ImGuiKey_GamepadR1;
    assert(s.last_p99_ms==18.5);
    xc::ps5::monitor.times.p99_us=200000; // 暂停绘制不得覆盖进设置前的统计值。
    tap(next);assert(s.page==1);
    assert(s.last_p99_ms==18.5);
    focus(s.tr("提前提交一帧（实验）","Submit one frame ahead (experimental)"));tap(press);
    assert(s.lead_one && ini.at("nvn.present_ahead")=="1" && ini.at("nvn.acquire_wait")=="true" &&
           ini.at("nvn.snapshot_instances")=="true");
    writable=false;tap(press);
    assert(s.lead_one && ini.at("nvn.present_ahead")=="1");
    writable=true;tap(press);
    assert(!s.lead_one && ini.at("nvn.present_ahead")=="0");
    tap(prev);tap(next);
    tap(next);assert(s.page==2);
    choose(s.tr("游戏按键布局","In-game layout"),0,2);
    assert(xc::ps5::layout==2 && ini.at("ps5.button_layout")=="2");
    xc::builtin::session.ready=true;
    tap(next);assert(s.page==3);
    focus(s.tr("战斗无敌（己方）","Party invincibility"));tap(press);
    assert(xc::builtin::session.protect);
    choose(s.tr("经验倍率","EXP multiplier"),0,1);
    assert(xc::builtin::session.exp==2);
    choose(s.tr("金钱倍率","Money multiplier"),0,2);
    assert(xc::builtin::session.money==4);
    auto& cheats=xc::builtin::session;
    const auto settings=ini;
    choose(s.tr("异刃信赖度倍率","Blade Trust multiplier"),0,3);
    choose(s.tr("武技点倍率","Weapon Points (WP)"),0,2);
    choose(s.tr("道具拾取倍率","Item pickup multiplier"),0,1);
    assert(cheats.trust==8 && cheats.wp==4 && cheats.pickup==2 && ini==settings);
    focus(s.tr("关闭内置金手指","Disable built-in cheats"));tap(press);
    assert(cheats.trust==1 && cheats.wp==1 && cheats.pickup==1 && ini==settings);
    assert(!xc::builtin::session.protect && xc::builtin::session.exp==1 && xc::builtin::session.money==1);
    focus(s.tr("即时切换队伍领袖","Quick leader switch"));tap(press);
    assert(ini.at("xc2.party_switch")=="true");
    tap(down);tap(press);
    assert(ini.at("xc2.dual_aegis")=="true");
    tap(prev);tap(prev);assert(s.page==1);
    auto up=ImGuiKey_GamepadDpadUp;
    auto temporal=[&](ImGuiKey direction) {
        radio(s.tr("超分方式","Upscaling method"),3,xc::ps5::temporal_mode+(direction==down?1:-1));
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
    choose(s.tr("减少拖影","Ghosting reduction"),2,3);
    assert(xc::ps5::anti_ghost==3 && ini.at("ps5.anti_ghost")=="3");
    writable=false;
    choose(s.tr("减少拖影","Ghosting reduction"),3,2);
    assert(xc::ps5::anti_ghost==3 && ini.at("ps5.anti_ghost")=="3");
    writable=true;
    choose(s.tr("减少拖影","Ghosting reduction"),3,2);
    assert(xc::ps5::anti_ghost==2 && ini.at("ps5.anti_ghost")=="2");
    auto choose_next=[&] {
        choose(s.tr("渲染分辨率","Render resolution"),s.res_idx,s.res_idx+1);
    };
    auto check=[&](int i,const char* cls,const char* width,const char* height) {
        assert(s.res_idx==i && xc::ps5::resolution_index()==i);
        assert(ini.at("xc2.native_res")==(i==xc::ps5::automatic?"0":"2") && ini.at("xc2.res_class")==cls);
        assert(ini.at("xc2.native_w")==width && ini.at("xc2.native_h")==height);
    };
    auto& sizes=xc::ps5::dynamic_resolution;
    choose_next();check(1,"1","3840","2160");
    assert(sizes.pending==1 && s.status_msg==s.tr("关闭面板后切换分辨率","Resolution changes on close"));
    writable=false;
    choose_next();check(1,"1","3840","2160");
    assert(sizes.pending==1 && sizes.target==-1);
    writable=true;
    choose_next();check(2,"0","0","0");
    choose_next();check(3,"2","2560","1440");
    assert(!sizes.apply_menu(false) && sizes.pending==3 && sizes.target==-1);
    assert(!xc::ps5::save_resolution(-1) && !xc::ps5::save_resolution(4));
    assert(sizes.apply_menu(true) && sizes.request==1440 && sizes.target.exchange(-1)==1440);
    assert(xc::ps5::save_resolution(0));
    s.res_idx=xc::ps5::resolution_index();
    check(0,"2","2560","1440");
    assert(sizes.apply_menu(true) && !sizes.request && sizes.target.exchange(-1)==1440);
    assert(s.visible);
    s.res_idx=xc::ps5::native_4k;
    sizes.reverted=0;
    frame();
    assert(s.res_idx==0 && sizes.reverted==-1);
    writable=false;
    radio(s.tr("游戏帧率","Game frame rate"),3,1);
    assert(s.fps_idx==0 && !ini.count("xc2.fps"));
    auto& live=xc::ps5::live_settings;
    assert(live.rate==-1);
    writable=true;
    for (int target:{1,0,2,1}) {
        radio(s.tr("游戏帧率","Game frame rate"),3,target);
        assert(live.rate==(target==1?60:target==0?30:0));
        assert(sizes.at60==(target==1) && s.status_msg==s.tr("已保存","Saved"));
    }
    focus(s.tr("提前提交一帧（实验）","Submit one frame ahead (experimental)"));
    writable=false;
    tap(press);
    assert(live.ahead==0 && !s.lead_one);
    writable=true;
    tap(press);assert(s.lead_one && live.lead(0)==1);
    tap(press);assert(!s.lead_one && live.lead(1)==0);
    writable=false;
    focus(s.tr("FSR 1 画面放大","FSR 1 upscaling"));tap(press);
    assert(s.upscale_idx==0 && !ini.count("upscale.mode"));
    s.old_sharp=67;s.old_volume=50;s.old_vibration=85;
    s.sharp_dirty=s.volume_dirty=s.vibration_dirty=true;
    s.flush_sliders();
    assert(s.sharp_pct==67 && nxrt::extras::current.upscale.sharpness==0.67);
    assert(s.audio_vol==50 && nxrt::audio::gain==0.5f && xc::ps5::strength==85);
    tap(prev);tap(prev);assert(s.page==5);tap(prev);assert(s.page==4);
    focus(s.tr("记录性能日志","Log performance"));
    focus(s.tr("详细调试日志","Detailed debug logs"));
    tap(press);assert(!s.detailed_log && live.detail==-1);
    writable=true;
    tap(press);assert(s.detailed_log && live.logging(false));
    tap(press);assert(!s.detailed_log && !live.logging(true));
    writable=false;
    const auto language=s.tr("游戏语言","Game language");
    focus((std::string("##")+language).c_str());
    const auto prior=ini;
    tap(press);tap(down);tap(next);
    assert(s.page==4 && ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup));
    tap(ImGuiKey_GamepadFaceRight);
    assert(!ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup) && s.visible && prior==ini);
    choose(language,0,1);assert(s.lang_idx==0 && live.language==-1);
    writable=true;
    const bool original_ui=s.zh;
    choose(language,0,10);
    assert(s.lang_idx==10 && live.language==10 && ini.at("system.language")=="zh-Hans" && s.zh==original_ui);
    choose(language,10,0);
    assert(!s.lang_idx && live.language==0 && ini.at("system.language")=="auto");
    const auto reset=s.tr("恢复默认值","Restore defaults");
    auto open_reset=[&] {
        focus(reset);
        tap(press);
        auto* modal=ImGui::FindWindowByName(reset);
        if (modal) fprintf(stderr,"modal %d active %d size %.1f %.1f scroll %.1f %.1f content %.1f %.1f\n",height,modal->Active,modal->Size.x,modal->Size.y,modal->ScrollMax.x,modal->ScrollMax.y,modal->ContentSize.x,modal->ContentSize.y);
        assert(modal && modal->Active && modal->ScrollMax.x<.5f && modal->ScrollMax.y<.5f);
        assert(modal->Pos.x>=0 && modal->Pos.y>=0 && modal->Pos.x+modal->Size.x<=io.DisplaySize.x &&
               modal->Pos.y+modal->Size.y<=io.DisplaySize.y);
        assert(GImGui->NavId==modal->GetID(s.tr("取消","Cancel")));
        tap(next);
        assert(s.page==4 && s.visible);
    };
    ini["fs.save_dir"]="/keep/save";
    ini["custom.setting"]="custom";
    ini["xc2.party_switch"]="true";
    ini["xc2.dual_aegis"]="true";
    s.lang_idx=10;
    s.res_idx=2;
    ini["nvn.prewarm_boot"]="false";
    s.detailed_log=true;
    s.sharp_pct=23;
    s.audio_vol=13;
    xc::ps5::method=2;
    xc::ps5::anti_ghost=3;
    xc::ps5::layout=3;
    xc::ps5::nav_banner=true;
    xc::builtin::session.protect=true;
    xc::builtin::session.exp=8;
    cheats.trust=8;cheats.wp=4;cheats.pickup=2;
    const auto before=ini;
    open_reset();tap(press);
    assert(!xc::ps5::restores && ini==before && s.visible);
    open_reset();tap(right);tap(ImGuiKey_GamepadFaceRight);
    assert(!xc::ps5::restores && ini==before && s.visible);
    writable=false;
    open_reset();tap(right);tap(press);
    assert(xc::ps5::restores==1 && ini==before && xc::ps5::method==2 && xc::ps5::anti_ghost==3 &&
           xc::ps5::layout==3 && xc::ps5::nav_banner && s.audio_vol==13 && s.sharp_pct==23 &&
           s.lang_idx==10 && s.res_idx==2 && s.detailed_log && xc::builtin::session.exp==8 &&
           xc::builtin::session.protect && s.page==4);
    assert(cheats.trust==8 && cheats.wp==4 && cheats.pickup==2);
    assert(sizes.pending==-1);
    writable=true;
    open_reset();tap(right);tap(press);
    assert(xc::ps5::restores==2 && s.page==4 && s.visible);
    assert(cheats.trust==1 && cheats.wp==1 && cheats.pickup==1);
    assert(ini.at("fs.save_dir")=="/keep/save" && ini.at("custom.setting")=="custom");
    assert(ini.at("xc2.dual_aegis")=="false" && ini.at("xc2.party_switch")=="false");
    assert(!xc::ps5::method && xc::ps5::adaptive && xc::ps5::low_latency && xc::ps5::split_hud);
    assert(!s.hud_pos && s.compact_hud && s.last_hud_pos==1 && s.show_frametime);
    assert(!s.res_idx && s.fps_idx==1 && !s.lang_idx && s.lead_one);
    assert(live.rate==60 && live.ahead==1 && live.language==0 && live.detail==0);
    assert(sizes.pending==0);
    assert(xc::ps5::layout==2 && xc::ps5::strength==100 && !xc2::nav::enabled());
    assert(xc::ps5::nav_mode==1 && !xc::ps5::landmark_hint && !xc::ps5::nav_banner);
    assert(xc::ps5::temporal_mode==1 && xc::ps5::anti_ghost==2 && xc::ps5::temporal_dirty);
    assert(s.sharp_pct==80 && s.upscale_idx==1 && nxrt::extras::current.upscale.sharpness==0.8 &&
           nxrt::extras::current.upscale.mode==nxrt::extras::UpscaleMode::Fsr1);
    assert(ini.at("nvn.prewarm_boot")=="false");
    assert(!s.detailed_log && xc::ps5::monitor.logging);
    assert(s.audio_vol==100 && nxrt::audio::gain==1.f);
    assert(!xc::builtin::session.protect && xc::builtin::session.exp==1 && xc::builtin::session.money==1);
    tap(right);
    focus(s.tr("退出到 PS5 主画面","Exit to PS5 home screen"));tap(press);
    tap(next);assert(s.page==4);
    tap(ImGuiKey_GamepadFaceRight);assert(s.visible);
    char sandbox[]="/tmp/xc-menu-XXXXXX";
    assert(mkdtemp(sandbox));
    auto root=std::filesystem::path(sandbox)/"save", profile=root/"account"/std::string(32,'1');
    std::filesystem::create_directories(profile);
    std::ofstream(profile/"bf2savefile.sav")<<"progress";
    auto& lib=xc::saves::library;
    lib.boot(root.string());
    tap(next);assert(s.page==5);
    focus(s.tr("手动备份","Back up now"));
    tap(press);
    assert(lib.list.size()==1);
    for(int i=0;i<5;++i) lib.backup();
    assert(lib.list.size()==6);
    frame();frame();
    auto popup=[] {return ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup);};
    // 当前进度一行只保留手动备份和刷新，继续右移不能触发删除。
    tap(right);tap(right);
    focus(s.tr("刷新","Refresh"));tap(press);
    assert(!popup() && !lib.pending.id && lib.has_current() && lib.list.size()==6);
    tap(left);focus(s.tr("手动备份","Back up now"));
    tap(down);tap(right);
    focus(s.tr("下一页","Next"));tap(press);assert(s.save_page==1);
    tap(down);
    for(int i=0;i<3 && !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup);++i) {
        tap(press);
        if(!ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup)) tap(down);
    }
    assert(ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup));
    assert(s.save_action==OverlayTest::SaveAction::restore);
    tap(ImGuiKey_GamepadFaceRight);
    assert(!lib.pending.id);
    tap(right);tap(press);
    assert(popup() && s.save_action==OverlayTest::SaveAction::erase_backup);
    tap(ImGuiKey_GamepadFaceRight);
    assert(lib.list.size()==6);
    tap(press);tap(right);tap(press);
    assert(lib.list.size()==5 && !lib.pending.id && lib.has_current());
    focus(s.tr("手动备份","Back up now"));
    tap(down);tap(down);
    tap(press);tap(right);tap(press);
    assert(lib.pending.id);
    focus(s.tr("手动备份","Back up now"));
    tap(right);tap(right);focus(s.tr("取消恢复","Cancel restore"));tap(press);
    assert(!lib.pending.id && lib.has_current() && lib.list.size()==5);
    tap(next);assert(s.page==0);
    writable=true;
#ifdef XC_DEVTOOLS
    const auto original=ini;
    for (int i=1;i<=2120;++i) {
        xc::ps5::probe_temporal();
        int expected=i<180?1:i<450?2:i<630?0:i<900?2:i<1740?1:i<2100?2:1;
        assert(xc::ps5::temporal_mode==expected && xc::ps5::anti_ghost==2);
    }
    assert(ini==original);
#endif
    s.status_msg.clear();
    xc::ps5::method=2;
    xc::ps5::running_method=2;
    xc::ps5::status="界面分离";
    s.hud_pos=1;s.compact_hud=false;
    xc2::nav::set_enabled(true);
    xc::ps5::temporal_dirty=false;
    s.upscale_idx=1;
    xc::ps5::temporal_active=1;
    const ImGuiStyle original_style=ImGui::GetStyle();
    for (int h:{720,1080,1440,2160}) {
        height=h;
        s.ui_scale=std::max(.75f,float(height)/1080.f);
        ImGui::GetStyle()=original_style;
        ImGui::GetStyle().ScaleAllSizes(s.ui_scale);
        io.FontGlobalScale=s.ui_scale;
        for (int i=0;i<6;++i) {
            frame();frame();
            auto* win=ImGui::FindWindowByName(s.tr("异度之刃 2   /   PS5 设置","Xenoblade Chronicles 2   /   PS5 Settings"));
            assert(s.page==i && win && win->Active);
            fprintf(stderr,"%s page %d height %d content %.0fx%.0f viewport %.0fx%.0f\n",argv[2],i,height,
                win->ContentSize.x,win->ContentSize.y,win->InnerRect.GetWidth(),win->InnerRect.GetHeight());
            assert(win->ContentSize.x<=win->InnerRect.GetWidth()-2*win->WindowPadding.x+1);
            assert(!win->ScrollMax.y);
            assert(win->ContentSize.y+win->WindowPadding.y+55*s.ui_scale<=win->InnerRect.GetHeight());
            if (i==4) {
                choose(language,0,11);
                assert(s.lang_idx==11);
                choose(language,11,0);
                assert(!s.lang_idx);
                // 在各档字号下均应能容纳整页。
                const float full=win->ContentSize.y;
                frame();frame();
                assert(win->ContentSize.y==full && !win->ScrollMax.y);
                open_reset();
                tap(ImGuiKey_GamepadFaceRight);
                assert(s.visible && s.page==4 && xc::ps5::restores==2);
            }
            tap(next);
        }
    }
    assert(xc::ps5::menu_draws.load()>100 && xc::ps5::menu_changes.load()>=5);
    tap(prev);tap(prev);assert(s.page==4);
    auto old_settings=ini;
    assert(!xc::sky::request.load());
    focus(s.tr("天空白光对照（12 秒）","Sky glare test (12 s)"));
    tap(press);
    assert(!s.visible && xc::sky::request.load() && old_settings==ini);
    xc::ps5::home.change(false,[]{return uint64_t(5000);});
    std::filesystem::remove_all(sandbox);
    ImGui::DestroyContext();
}
