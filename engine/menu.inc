// SPDX-License-Identifier: GPL-3.0-or-later
// 此段在 PS5 Overlay::Impl 中编译，沿用手柄导航及法律声明。
bool zh=::xc::loading::use_chinese();
const char* tr(const char* chinese,const char* english) const { return zh?chinese:english; }
const char* local_status(std::string_view value) const {
    // 日志和统计保留原始状态文本，显示时才选择语言。
    static constexpr struct { const char* source; const char* zh; const char* en; } rows[]={
        {"关闭","已关闭","Off"},{"未加载","未加载","Not loaded"},{"冷启动","首次加载","First run"},
        {"重建","重新生成中","Rebuilding"},{"校验通过","校验通过","Verified"},
        {"驱动不可用","驱动不可用","Driver unavailable"},{"驱动拒绝，重建","缓存不兼容，正在重建","Incompatible cache. Rebuilding"},
        {"载入成功","已加载","Loaded"},{"缓存大小异常","缓存大小异常","Invalid cache size"},
        {"内存不足","内存不足","Out of memory"},{"快照失败","读取失败","Read failed"},
        {"写入失败","写入失败","Write failed"},{"已保存","已保存","Saved"},
        {"显存不足，未启用","显存不足","Out of graphics memory"},
        {"加载失败，请检查模型和显存","加载失败，请检查模型和显存","Check the model and available graphics memory"},
        {"需要 SDR 和空闲交换链图像","需要 SDR 输出和空闲画面缓冲","Requires SDR and a free image buffer"},
        {"设备不支持 LSFG","不支持 LSFG","LSFG unavailable"},
        {"信号量分配失败","同步失败","Synchronization failed"},
        {"正在加载","加载中","Loading"},{"菜单暂停","菜单中暂停","Paused in menu"},
        {"过场预留","暂停补帧，给过场留出内存","Paused to free memory for video"},
        {"界面分离","已分离界面","Separate HUD"},{"整帧回退","暂时对全画面补帧","Full-frame fallback"},
        {"整帧","全画面补帧","Full frame"},{"暂无空闲图像","等待可用画面缓冲","Waiting for a free buffer"},
        {"切换失败，沿用原算法","切换失败，保留原算法","Switch failed. Previous method retained"}
    };
    for (auto& row:rows) if (value==row.source) return tr(row.zh,row.en);
    return tr("未知","Unknown");
}
#include "menu_style.inc"
#include "save_menu.inc"
bool compact_hud=false;
int last_hud_pos=1;
int page=0;
bool menu_session=false,boot_captured=false;
int boot_res{};
bool detailed_log{},lead_one{};
void apply_rate() {
    namespace fg=xc::ps5;
    const int fps=fg::LiveSettings::fps(fps_idx);
    fg::live_settings.rate=fps;
    fg::dynamic_resolution.at60=fps==60;
    if (res_idx==fg::dynamic_60) fg::dynamic_resolution.pending=res_idx;
    fg::scene_cut();
}
double last_real{},last_gen{},last_out{},last_p99_ms{};
bool save_navigation(bool enabled) {
    if (!config_write("xc2","nav_overlay",enabled?"true":"false")) {
        status_msg=tr("配置写入失败","Could not save settings");
        return false;
    }
    ::xc2::nav::set_enabled(enabled);
    status_msg=tr("已保存","Saved");
    return true;
}
void reset_settings() {
    namespace fg=xc::ps5;
    if (!fg::restore_menu_settings()) {
        status_msg=tr("恢复失败，设置未变","Reset failed. Settings unchanged.");
        return;
    }
    // 确认落盘后才同步各页。启动快照和运行中的图形资源状态仍由原有逻辑管理。
    sharp_dirty=volume_dirty=vibration_dirty=false;
    res_idx=fg::resolution_index();
    fg::dynamic_resolution.pending.store(res_idx,std::memory_order_release);
    fps_idx=1;
    lang_idx=0;
    lead_one=true;
    detailed_log=false;
    fg::live_settings.detail=0;
    fg::live_settings.language=0;
    fg::live_settings.ahead=1;
    apply_rate();
    fg::monitor.logging=true;
    hud_pos=0;
    last_hud_pos=1;
    compact_hud=show_frametime=true;
    fg::method=0;
    fg::adaptive=fg::low_latency=fg::split_hud=true;
    fg::select_temporal(1,2);
    fg::scene_cut();
    upscale_idx=1;
    sharp_pct=80;
    auto es=nxrt::extras::settings();
    es.upscale.mode=nxrt::extras::UpscaleMode::Fsr1;
    es.upscale.sharpness=sharp_pct/100.;
    nxrt::extras::set_settings(es);
    audio_vol=100;
    nxrt::audio::set_master_volume(1.f);
    fg::strength=100;
    fg::layout=2;
    fg::nav_mode=1;
    fg::landmark_hint=fg::nav_banner=false;
    ::xc2::nav::set_enabled(false);
    xc::builtin::session.reset();
    status_msg=tr("已恢复默认值","Defaults restored");
}
void handle_shortcuts(bool blocked) {
    const bool open=xc::ps5::open_requested.exchange(false);
    const auto changes=xc::ps5::nav_requests.exchange(0);
    if (blocked || visible.load()) return;
    if (changes&1) save_navigation(!::xc2::nav::enabled());
    if (open) visible.store(true,std::memory_order_release);
}
void draw_ps5_menu(const FrameInfo& f) {
    namespace fg=xc::ps5;
    fg::menu_draws.fetch_add(1,std::memory_order_relaxed);
    if (const int restored=fg::dynamic_resolution.reverted.exchange(-1); restored>=0) {
        res_idx=restored;
        status_msg=fg::dynamic_resolution.restore_failed ?
            tr("已回退，写入失败","Fallback not saved") :
            tr("显存不足，已退出原生 4K","Low memory. Native 4K off.");
    }
    float w=float(f.extent.width),h=float(f.extent.height);
    if (!boot_captured) {
        boot_res=res_idx; boot_captured=true;
    }
    bool focus=!menu_session;
    if (focus) {
        page=0;
        last_p99_ms=fg::monitor.timing().p99_us/1000.;
        last_real=fg::monitor.real; last_gen=fg::monitor.gen; last_out=fg::monitor.out;
        menu_session=true;
    } else if (!ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup) && !ImGui::IsAnyItemActive()) {
        int dir=int(ImGui::IsKeyPressed(ImGuiKey_GamepadR1,false))-int(ImGui::IsKeyPressed(ImGuiKey_GamepadL1,false));
        if (dir) {
            flush_sliders();
            page=(page+dir+6)%6;
            fg::menu_changes.fetch_add(1,std::memory_order_relaxed);
            focus=true;
        }
    }
    ImGui::PushFont(nullptr,25.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{34*ui_scale,24*ui_scale});
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{12*ui_scale,6*ui_scale});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{16*ui_scale,7*ui_scale});
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding,7*ui_scale);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing,{10*ui_scale,6*ui_scale});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,18*ui_scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0.f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg,{.073f,.135f,.208f,.99f});
    ImGui::PushStyleColor(ImGuiCol_Text,{.93f,.96f,1.f,1.f});
    ImGui::PushStyleColor(ImGuiCol_TextDisabled,{.68f,.77f,.84f,1.f});
    ImGui::PushStyleColor(ImGuiCol_NavCursor,{1.f,.81f,.39f,1.f});
    ImGui::PushStyleColor(ImGuiCol_CheckMark,{.35f,.97f,.88f,1.f});
    ImGui::PushStyleColor(ImGuiCol_Separator,{.22f,.33f,.43f,.85f});
    ImGui::PushStyleColor(ImGuiCol_FrameBg,{.15f,.24f,.33f,1.f});
    ImGui::PushStyleColor(ImGuiCol_Button,{.12f,.29f,.38f,1.f});
    ImGui::PushStyleColor(ImGuiCol_Header,{.10f,.31f,.40f,1.f});
    ImGui::PushStyleColor(ImGuiCol_SliderGrab,{.38f,.88f,.81f,1.f});
    ImGui::GetBackgroundDrawList()->AddRectFilled({0,0},{w,h},IM_COL32(0,6,16,115));
    ImGui::SetNextWindowPos({w*.5f,h*.5f},ImGuiCond_Always,{.5f,.5f});
    ImGui::SetNextWindowSize({std::min(w*.94f,1340.f*ui_scale),std::min(h*.94f,912.f*ui_scale)},ImGuiCond_Always);
    if (focus) ImGui::SetNextWindowScroll({0,0});
    if (ImGui::Begin(tr("异度之刃 2   /   PS5 设置","Xenoblade Chronicles 2   /   PS5 Settings"),nullptr,ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove)) {
        auto saved=[&](bool ok,bool restart=false) {
            status_msg=ok ? (restart ? tr("已保存，重启后生效","Saved for next launch") : tr("已保存","Saved")) : tr("配置写入失败","Could not save settings");
        };
        auto save=[&](const char* group,const char* key,const std::string& value,bool restart=false) {
            bool ok=config_write(group,key,value);
            saved(ok,restart);
            return ok;
        };
        auto option=[&](const char* label,const char* key,bool& v) {
            if (ImGui::Checkbox(label,&v)) {
                bool ok=config_write("ps5",key,v?"true":"false");
                if (!ok) v=!v;
                saved(ok);
            }
        };
        ensure_legal_notice();
        const ImVec4 gold(.95f,.84f,.58f,1.f);
        const ImVec4 aqua(.50f,.88f,.88f,1.f);
        const char* tabs[]={tr("快捷设置","Quick Settings"),tr("画面","Graphics"),tr("手柄","Controller"),tr("游戏辅助","Assists"),tr("系统","System"),tr("存档管理","Saves")};
        draw_tabs(tabs);
        const bool pending=!fg::dynamic_resolution.supported && boot_res!=res_idx;
        const char* notice=page==5?tr("本机存档","Local saves"):pending?tr("重启后生效","Restart required"):tr("自动保存","Auto-save");
        if (page==0) {
        if (last_out>0) {
            const char* names[]={tr("实际渲染","Rendered"),tr("生成帧","Generated"),tr("最终输出","Output")};
            const double values[]={last_real,last_gen,last_out};
            const auto start=ImGui::GetCursorScreenPos();
            const auto width=ImGui::GetContentRegionAvail().x;
            const auto step=(width+12*ui_scale)/3;
            auto* dl=ImGui::GetWindowDrawList();
            for (int i=0;i<3;i++) {
                const float x=start.x+i*step;
                dl->AddRectFilled({x,start.y},{x+step-12*ui_scale,start.y+52*ui_scale},IM_COL32(29,55,78,255),8*ui_scale);
                dl->AddText({x+16*ui_scale,start.y+13*ui_scale},IM_COL32(186,208,225,255),names[i]);
                char fps[32]{};
                std::snprintf(fps,sizeof fps,"%.1f FPS",values[i]);
                dl->AddText({x+step-28*ui_scale-ImGui::CalcTextSize(fps).x,start.y+13*ui_scale},
                    ImGui::GetColorU32(i==2?aqua:ImGui::GetStyleColorVec4(ImGuiCol_Text)),fps);
            }
            ImGui::Dummy({width,52*ui_scale});
        } else ImGui::TextDisabled("%s",tr("等待帧率数据","Waiting for FPS data"));
        const auto dims=fg::render_extent.load();
        if (dims) ImGui::TextDisabled(tr("渲染 %u × %u     输出 %u × %u","Render %u × %u     Output %u × %u"),unsigned(dims>>32),unsigned(dims),f.extent.width,f.extent.height);
        group_title(tr("帧率与显示","Frame rate and display"));
        const char* methods[]={tr("关闭","Off"),"MihawkGen",tr("小黄鸭 LSFG","LSFG")};
        int method=fg::method;
        if (choices(tr("帧生成","Frame generation"),&method,methods,focus) &&
            save("ps5","framegen",std::to_string(method))) fg::method=method;
        if (fg::method) {
            option(tr("自适应补帧至 60 FPS","Adaptive 60 FPS"),"adaptive",fg::adaptive);
            ImGui::SameLine(466*ui_scale);
            option(tr("低延迟模式","Low latency"),"low_latency",fg::low_latency);
            ImGui::SameLine(866*ui_scale);
            option(tr("分离游戏界面","Separate HUD"),"split_hud",fg::split_hud);
            const char* running=fg::running_method==2?tr("小黄鸭 LSFG","LSFG"):fg::running_method==1?"MihawkGen":tr("未启用","Off");
            ImGui::Text(tr("当前  %s    %s","Active  %s    %s"),running,local_status(fg::status));
        }
        const char* views[]={tr("关闭","Off"),tr("仅帧率","FPS only"),tr("详细信息","Detailed")};
        int mode=!hud_pos ? 0 : compact_hud ? 1 : 2;
        if (choices(tr("性能显示","Performance overlay"),&mode,views)) {
            const int pos=mode?last_hud_pos:0;
            const bool compact=mode?mode==1:compact_hud;
            bool ok=config_write_keys("ps5",{{"fps_hud_pos",std::to_string(pos)},
                                             {"compact_hud",compact?"true":"false"}});
            if (ok) { hud_pos=pos; compact_hud=compact; }
            saved(ok);
        }
        if (hud_pos) {
            const char* positions[]={tr("左上","Top left"),tr("顶部居中","Top middle"),tr("右上","Top right"),tr("左下","Lower left"),tr("右下","Lower right")};
            int pos=hud_pos-1;
            if (choices(tr("显示位置","Position"),&pos,positions) &&
                save("ps5","fps_hud_pos",std::to_string(pos+1))) last_hud_pos=hud_pos=pos+1;
            if (!compact_hud) option(tr("显示帧时间","Frame time"),"show_frametime",show_frametime);
        }
        group_title(tr("任务导航","Quest guidance"),
                    tr("移植自 GitHub   weile10000/xc2-ns2-recomp","Ported from GitHub   weile10000/xc2-ns2-recomp"));
        bool navigation=::xc2::nav::enabled();
        if (ImGui::Checkbox(tr("显示任务导航","Quest guidance"),&navigation)) {
            if (!save_navigation(navigation)) navigation=::xc2::nav::enabled();
        }
        ImGui::SameLine(518*ui_scale);
        ImGui::TextDisabled("%s",tr("游戏中按 R1 + 触摸板或 L1 + 触摸板切换","Toggle with R1 + Touchpad or L1 + Touchpad"));
        if (navigation) {
            if (fg::route_available) {
                int nav_style=fg::nav_mode.load()-1;
                const char* nav_styles[]={tr("仅目标标记","Marker only"),tr("目标标记和地面引导线","Marker and route")};
                if (choices(tr("导航模式","Guidance mode"),&nav_style,nav_styles) &&
                    save("xc2","nav_mode",std::to_string(nav_style+1))) fg::nav_mode=nav_style+1;
            } else ImGui::TextDisabled("%s",tr("当前仅支持目标标记","Only markers are available."));
            option(tr("推荐传送地标","Fast travel hints"),"landmark_hint",fg::landmark_hint);
            ImGui::SameLine(518*ui_scale);
            ImGui::TextDisabled("%s",tr("在距离下方显示附近的传送点","Show a nearby landmark below the distance."));
            option(tr("顶部导航提示","Guidance banner"),"nav_banner",fg::nav_banner);
            ImGui::SameLine(518*ui_scale);
            ImGui::TextDisabled("%s",tr("显示进场和跨地图提示","Show area and destination hints."));
        }
        if (ImGui::Button(tr("返回游戏","Resume"),{-1,0})) visible.store(false,std::memory_order_release);
        }
        if (page==2) {
            group_title(tr("按键布局","Button layout"));
            const char* layouts[]={tr("自动（沿用原设置）","Auto"),tr("PS5 位置  × 确认","PS5 layout    × confirm"),tr("任天堂位置  ○ 确认，PS 图标","Nintendo    ○ confirm, PS icons"),tr("任天堂位置  ○ 确认，ABXY 图标","Nintendo    ○ confirm, ABXY icons")};
            int layout=fg::layout.load();
            if (choices(tr("游戏按键布局","In-game layout"),&layout,layouts,focus)) {
                bool ok=config_write("ps5","button_layout",std::to_string(layout));
                if (ok) fg::layout=layout;
                saved(ok);
            }
            if (fg::layout.load()>=2) {
                ImGui::TextColored(gold,"%s",tr("游戏内   ○ = A    × = B    △ = X    □ = Y","In game    ○ = A    × = B    △ = X    □ = Y"));
            } else if (fg::layout.load()==1) {
                ImGui::TextColored(gold,"%s",tr("非战斗   × = A    ○ = B    △ = X    □ = Y","Outside combat    × = A    ○ = B    △ = X    □ = Y"));
            }
            ImGui::TextUnformatted(tr("L1 / R1 对应 L / R，L2 / R2 对应 ZL / ZR。","L1 / R1 = L / R       L2 / R2 = ZL / ZR"));
            group_title(tr("快捷键","Shortcuts"));
            ImGui::TextUnformatted(tr("长按触摸板 0.65 秒打开设置","Hold the Touchpad for 0.65 s to open settings."));
            ImGui::TextUnformatted(tr("切换任务导航    R1 + 触摸板    或    L1 + 触摸板","Toggle guidance    R1 + Touchpad    or    L1 + Touchpad"));
            ImGui::TextUnformatted(tr("短按触摸板打开地图，按选项键打开游戏菜单。","Tap the Touchpad for the map. Press Options for the game menu."));
            group_title(tr("震动","Vibration"));
            int vibration=fg::strength.load();
            if (percent(tr("震动强度","Vibration intensity"),&vibration)) {
                if (!vibration_dirty) old_vibration=fg::strength.load();
                fg::strength=vibration;
                vibration_dirty=true;
            }
            if (vibration_dirty && !ImGui::IsItemActive()) flush_sliders();
            if (ImGui::Button(tr("测试震动","Test vibration"))) fg::pulse=true;
        }
        if (page==3) {
            auto& builtin=xc::builtin::session;
            group_title(tr("内置金手指    /    3.0.1","Built-in cheats    /    3.0.1"),
                        tr("重启后关闭，已得奖励保留","Resets on restart. Rewards are kept."));
            if (focus) ImGui::SetKeyboardFocusHere();
            if (!builtin.ready.load()) {
                ImGui::TextDisabled("%s",tr("内置金手指暂不可用","Built-in cheats are unavailable."));
            } else {
                bool protect=builtin.protect.load();
                if (ImGui::Checkbox(tr("战斗无敌（己方）","Party invincibility"),&protect)) builtin.protect=protect;
                const char* hint=ImGui::IsItemFocused()?tr("不影响剧情伤害和强制倒地","Scripted damage and knockdowns still apply."):nullptr;
                unsigned hits=builtin.protected_hits.load();
                auto multiplier=[&](const char* label,std::atomic<unsigned>& factor,unsigned count,const char* note) {
                    const char* labels[]={tr("1 倍（关闭）","1× (Off)"),tr("2 倍","2×"),tr("4 倍","4×"),tr("8 倍","8×"),tr("16 倍","16×")};
                    static_assert(IM_ARRAYSIZE(labels)==IM_ARRAYSIZE(xc::builtin::factors));
                    int index=0;
                    const unsigned current=factor.load();
                    for (int i=1;i<IM_ARRAYSIZE(labels);i++) if (xc::builtin::factors[i]==current) index=i;
                    if (choices(label,&index,labels)) factor=xc::builtin::factors[index];
                    if (ImGui::IsItemFocused()) { hint=note; hits=count; }
                };
                multiplier(tr("经验倍率","EXP multiplier"),builtin.exp,builtin.exp_hits,
                           tr("仅增加新获得的直接经验","Only direct EXP gains are boosted."));
                multiplier(tr("金钱倍率","Money multiplier"),builtin.money,builtin.money_hits,
                           tr("仅增加收入，不影响支出","Only income is boosted. Costs stay the same."));
                multiplier(tr("异刃信赖度倍率","Blade Trust multiplier"),builtin.trust,builtin.trust_hits,
                           tr("仅影响新增信赖度","Only new Trust gains are boosted."));
                multiplier(tr("武技点倍率","Weapon Points (WP)"),builtin.wp,builtin.wp_hits,
                           tr("仅增加获得的 WP，不影响升级消耗","Only WP gains are boosted. Upgrade costs stay the same."));
                multiplier(tr("道具拾取倍率","Item pickup multiplier"),builtin.pickup,builtin.pickup_hits,
                           tr("仅部分普通掉落，不影响购物和贵重品","Common drops only. Excludes purchases and key items."));
                if (hint) ImGui::TextDisabled(tr("触发 %u 次    %s","Triggers  %u    %s"),hits,hint);
                else ImGui::TextDisabled("%s",tr("倍率仅影响新增奖励，原有上限不变。","Only new rewards change. Original caps still apply."));
                if (ImGui::Button(tr("关闭内置金手指","Disable built-in cheats"))) builtin.reset();
            }
            group_title(tr("探索与队伍","Exploration"));
            auto assist=[&](const char* label,const char* key) {
                bool value=config_get_bool("xc2",key,false);
                if (ImGui::Checkbox(label,&value)) save("xc2",key,value?"true":"false");
            };
            assist(tr("即时切换队伍领袖","Quick leader switch"),"party_switch");
            ImGui::TextDisabled("%s",tr("按住 L1，□ / ○ 切换御刃者，探索时 × / △ 切换异刃。","Hold L1. Use □ / ○ for Drivers, × / △ for Blades while exploring."));
            assist(tr("光焰同屏","Show Pyra and Mythra together"),"dual_aegis");
            ImGui::TextDisabled("%s",tr("需要满足剧情和队伍条件。","Requires the right story progress and party."));
            auto entries=nxrt::cheats::runtime_entries();
            if (!entries.empty()) {
                group_title(tr("外部金手指","External cheats"));
                ImGui::TextWrapped("%s",tr("取消勾选可暂停，已改变的数值会保留。","Uncheck to pause. Previous changes will remain."));
                for (std::size_t i=0;i<entries.size();i++) {
                    auto& row=entries[i];
                    ImGui::PushID(int(i));
                    if (ImGui::Checkbox("##running",&row.running))
                        status_msg=nxrt::cheats::set_running(i,row)?tr("本次游戏生效","Active for this session"):tr("列表已变更，请重试","List changed. Try again.");
                    ImGui::SameLine();
                    ImGui::TextWrapped("%s / %s",row.mod.c_str(),row.title.c_str());
                    ImGui::PopID();
                }
            }
        }
        if (page==1) {
            group_title(tr("抗锯齿和超分","Anti-Aliasing & Upscaling"));
            const char* modes[]={tr("关闭（双线性）","Off (Bilinear)"),"TAAU","FSR 3.1.4"};
            const char* levels[]={tr("原版","Original"),tr("低","Low"),tr("中","Medium"),tr("高","High")};
            int mode=fg::temporal_mode.load(),level=fg::anti_ghost.load();
            if (choices(tr("超分方式","Upscaling method"),&mode,modes,focus)) {
                bool ok=config_write("ps5","temporal_mode",std::to_string(mode));
                if (ok) fg::select_temporal(mode,level);
                else mode=fg::temporal_mode.load();
                saved(ok);
            }
            if (mode==1 && choices(tr("减少拖影","Ghosting reduction"),&level,levels)) {
                bool ok=config_write("ps5","anti_ghost",std::to_string(level));
                if (ok) fg::select_temporal(mode,level);
                saved(ok);
            }
            if (mode==1) ImGui::TextDisabled("%s",tr("转动镜头时有拖影，可调高一档。","Increase this if you see trails when turning the camera."));
            int active=fg::temporal_active.load();
            if (fg::temporal_dirty || active<0) ImGui::TextDisabled("%s",tr("切换中","Switching"));
            else if (active!=mode) ImGui::TextColored(gold,tr("已回退到 %s","Using %s as fallback"),modes[active]);

            const bool live_size=fg::dynamic_resolution.supported.load();
            group_title(tr("渲染设置","Rendering"),live_size ?
                tr("关闭面板后切换分辨率","Resolution changes on close") : tr("重启后生效","Restart required"));
            const auto current=fg::render_extent.load();
            if (current) ImGui::TextDisabled(tr("当前渲染 %u × %u     输出 %u × %u","Rendering %u × %u     Output %u × %u"),unsigned(current>>32),unsigned(current),f.extent.width,f.extent.height);
            const char* dims[]={"1440p",tr("原生 4K","Native 4K"),tr("自动","Auto"),
                                tr("动态 60 帧","Dynamic 60 FPS")};
            static_assert(IM_ARRAYSIZE(dims)==fg::dynamic_60+1);
            int selected=res_idx;
            if (choices(tr("渲染分辨率","Render resolution"),&selected,dims)) {
                bool ok=fg::save_resolution(selected);
                if (ok) res_idx=selected;
                saved(ok,!live_size);
                if (ok && live_size) status_msg=tr("关闭面板后切换分辨率","Resolution changes on close");
            }
            if (res_idx==fg::dynamic_60 && !fg::dynamic_resolution.at60)
                ImGui::TextDisabled("%s",tr("当前使用 1440p。选择 60 FPS 可开启动态调整。",
                                             "Using 1440p. Select 60 FPS to enable dynamic scaling."));
            const char* rates[]={"30 FPS","60 FPS",tr("默认","Default")};
            int fps=fps_idx;
            if (choices(tr("游戏帧率","Game frame rate"),&fps,rates) &&
                save("xc2","fps",std::to_string(fg::LiveSettings::fps(fps)))) {
                fps_idx=fps;
                apply_rate();
            }
            bool lead=lead_one;
            if (ImGui::Checkbox(tr("提前提交一帧（实验）","Submit one frame ahead (experimental)"),&lead)) {
                bool ok=lead ? config_write_keys("nvn",{{"present_ahead","1"},{"acquire_wait","true"},{"snapshot_instances","true"}})
                             : config_write("nvn","present_ahead","0");
                if (ok) {
                    lead_one=lead;
                    fg::live_settings.ahead=int(lead);
                    fg::scene_cut();
                }
                saved(ok);
            }
            ImGui::TextDisabled("%s",tr("可减少等待。画面闪烁或模型异常时请关闭。","May reduce stalls. Turn off if you see flicker or distorted models."));
            group_title(tr("输出缩放","Output scaling"));
            bool spatial=upscale_idx!=0;
            if (ImGui::Checkbox(tr("FSR 1 画面放大","FSR 1 upscaling"),&spatial) &&
                save("upscale","mode",spatial?"fsr1":"off")) {
                upscale_idx=spatial;
                auto es=nxrt::extras::settings();
                es.upscale.mode=upscale_idx?nxrt::extras::UpscaleMode::Fsr1:nxrt::extras::UpscaleMode::Off;
                nxrt::extras::set_settings(es);
            }
            if (upscale_idx) {
                ImGui::TextDisabled("%s",fg::clock_ms()-fg::spatial_last_ms.load()<1000
                        ? tr("FSR 1 正在放大画面","FSR 1 is active.") : tr("仅在输出分辨率更高时启用 FSR 1。","FSR 1 runs only when upscaling is needed."));
                int sharp=sharp_pct;
                if (percent(tr("锐化强度","Sharpness"),&sharp)) {
                    if (!sharp_dirty) old_sharp=sharp_pct;
                    sharp_pct=sharp;
                    auto es=nxrt::extras::settings();
                    es.upscale.sharpness=sharp_pct/100.;
                    nxrt::extras::set_settings(es);
                    sharp_dirty=true;
                }
            }
            if (sharp_dirty && !ImGui::IsItemActive()) flush_sliders();
        }
        if (page==5) draw_saves(focus,aqua,gold);
        if (page==4) {
            group_title(tr("启动与日志","Startup and logs"));
            ImGui::Text(tr("P99 帧时间 %.1f ms    内存映射 %u MiB    分配失败 %u 次","P99 %.1f ms    Mapped %u MiB    Allocation failures %u"),last_p99_ms,
                fg::vamm_mib.load(),fg::dmem_failures.load());
            ImGui::Text(tr("管线缓存    %s","Pipeline cache    %s"),local_status(fg::cache_status.load()));
            if (focus) ImGui::SetKeyboardFocusHere();
            option(tr("记录性能日志","Log performance"),"debug_log",fg::monitor.logging);
            if (fg::monitor.logging && fg::log_failed) ImGui::TextUnformatted(tr("日志写入失败","Could not write log"));
            bool detail=detailed_log;
            if (ImGui::Checkbox(tr("详细调试日志","Detailed debug logs"),&detail) &&
                save("ps5","detailed_log",detail?"true":"false")) {
                detailed_log=detail;
                fg::live_settings.detail=int(detail);
            }
            if(ImGui::Button(tr("天空白光对照（12 秒）","Sky glare test (12 s)"),{358*ui_scale,0})) {
                xc::sky::request.store(xc::sky::now_ms(),std::memory_order_relaxed);
                visible.store(false,std::memory_order_release);
            }
            ImGui::SameLine();
            ImGui::TextDisabled("%s",tr("保持镜头不动。原画、减弱泛光、恢复各 4 秒。","Hold still. Normal, reduced bloom, normal. 4 s each."));
            group_title(tr("声音与语言","Audio and language"));
            int volume=audio_vol;
            if (percent(tr("主音量","Master volume"),&volume)) {
                if (!volume_dirty) old_volume=audio_vol;
                audio_vol=volume;
                nxrt::audio::set_master_volume(audio_vol*.01f);
                volume_dirty=true;
            }
            if (volume_dirty && !ImGui::IsItemActive()) flush_sliders();
            const char* langs[]={tr("自动","Auto"),tr("西班牙语（拉美）","Spanish (Latin America)"),tr("西班牙语（西班牙）","Spanish (Spain)"),tr("英语（美国）","English (US)"),tr("英语（英国）","English (UK)"),
                                 tr("法语","French"),tr("德语","German"),tr("意大利语","Italian"),tr("日语","Japanese"),tr("韩语","Korean"),tr("简体中文","Simplified Chinese"),tr("繁体中文","Traditional Chinese")};
            int lang=lang_idx;
            if (choices(tr("游戏语言","Game language"),&lang,langs) &&
                save("system","language",fg::game_languages[lang])) {
                lang_idx=lang;
                fg::live_settings.language=lang;
            }
            ImGui::TextDisabled("%s",tr("已载入的文字可能需要重新进入场景。","Previously loaded text may require reloading the scene."));
            ImGui::Spacing();
            ImGui::TextDisabled("PS5 Port  |  %s",legal_notice.credit_url);
            ImGui::Separator();
            const auto reset=tr("恢复默认值","Restore defaults");
            const auto button_width=(ImGui::GetContentRegionAvail().x-ImGui::GetStyle().ItemSpacing.x)*.5f;
            if (ImGui::Button(reset,{button_width,0})) ImGui::OpenPopup(reset);
            ImGui::SetNextWindowPos({w*.5f,h*.5f},ImGuiCond_Always,{.5f,.5f});
            ImGui::SetNextWindowSize({std::min(w*.93f,704*ui_scale),0},ImGuiCond_Always);
            if (ImGui::BeginPopupModal(reset,nullptr,ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
                ImGui::TextUnformatted(tr("恢复所有设置页的默认值并关闭内置金手指。","Reset all settings and disable built-in cheats."));
                ImGui::TextUnformatted(tr("存档、缓存和外部模组不受影响。","Saves, caches and external mods will be kept."));
                ImGui::Separator();
                const bool back=ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight,false);
                const bool cancel=ImGui::Button(tr("取消","Cancel"),{212*ui_scale,0});
                ImGui::SetItemDefaultFocus();
                ImGui::SameLine();
                const bool confirm=ImGui::Button(tr("确认恢复","Restore"),{212*ui_scale,0});
                if (back || cancel || confirm) {
                    if (confirm && !back && !cancel) reset_settings();
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button(tr("退出到 PS5 主画面","Exit to PS5 home screen"),{-1,0})) ImGui::OpenPopup(tr("退出游戏","Exit game"));
            if (ImGui::BeginPopupModal(tr("退出游戏","Exit game"),nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
                ImGui::TextUnformatted(tr("未保存的进度会丢失。确认退出吗？","Unsaved progress will be lost. Exit the game?"));
                if (ImGui::Button(tr("取消","Cancel")) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight,false)) ImGui::CloseCurrentPopup();
                ImGui::SetItemDefaultFocus();
                ImGui::SameLine();
                if (ImGui::Button(tr("确认退出","Exit"))) {
                    flush_sliders();
                    nxrt::nvn::be::gpu::pipeline_cache_save();
                    fg::reporter.close();
                    nxrt::log_flush();
                    sceSystemServiceLoadExec("exit",nullptr);
                    _exit(0);
                }
                ImGui::EndPopup();
            }
        }
        draw_hints(notice,pending && page!=5);
    }
    ImGui::End();
    ImGui::PopStyleColor(10);
    ImGui::PopStyleVar(7);
    ImGui::PopFont();
}
bool sharp_dirty=false,volume_dirty=false,vibration_dirty=false;
int old_sharp{},old_volume{},old_vibration{};
void flush_sliders() {
    if (!sharp_dirty && !volume_dirty && !vibration_dirty) return;
    bool ok=true;
    if (sharp_dirty && !config_write("upscale","sharpness",std::to_string(sharp_pct/100.))) {
        sharp_pct=old_sharp;
        auto es=nxrt::extras::settings();
        es.upscale.sharpness=sharp_pct/100.;
        nxrt::extras::set_settings(es);
        ok=false;
    }
    if (volume_dirty && !config_write("audio","volume",std::to_string(audio_vol/100.))) {
        audio_vol=old_volume;
        nxrt::audio::set_master_volume(audio_vol*.01f);
        ok=false;
    }
    if (vibration_dirty && !config_write("ps5","vibration",std::to_string(xc::ps5::strength.load()))) {
        xc::ps5::strength=old_vibration;
        ok=false;
    }
    status_msg=ok?tr("已保存","Saved"):tr("写入失败，已撤销更改","Save failed. Changes reverted.");
    sharp_dirty=volume_dirty=vibration_dirty=false;
}
