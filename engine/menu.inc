// SPDX-License-Identifier: GPL-3.0-or-later
// 此段在 PS5 Overlay::Impl 中编译，沿用手柄导航及法律声明。
bool compact_hud=false;
int last_hud_pos=1;
int page=0;
bool menu_session=false,boot_captured=false;
int boot_res{},boot_rate{},boot_lang{};
bool initial_warm{};
bool detailed_log{},initial_detail{};
bool show_port_credit=true;
bool lead_one{},initial_lead{};
double last_real{},last_gen{},last_out{};
bool save_navigation(bool enabled) {
    if (!config_write("xc2","nav_overlay",enabled?"true":"false")) {
        status_msg="写入失败，请检查配置目录";
        return false;
    }
    ::xc2::nav::set_enabled(enabled);
    status_msg="已保存";
    return true;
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
    float w=float(f.extent.width),h=float(f.extent.height);
    if (!boot_captured) {
        boot_res=res_idx; boot_rate=fps_idx; boot_lang=lang_idx;
        initial_warm=boot_warm; initial_lead=lead_one; initial_detail=detailed_log; boot_captured=true;
    }
    bool focus=!menu_session;
    if (focus) {
        page=0;
        last_real=fg::monitor.real; last_gen=fg::monitor.gen; last_out=fg::monitor.out;
        menu_session=true;
    } else if (!ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup) && !ImGui::IsAnyItemActive()) {
        int dir=int(ImGui::IsKeyPressed(ImGuiKey_GamepadR1,false))-int(ImGui::IsKeyPressed(ImGuiKey_GamepadL1,false));
        if (dir) { flush_sliders(); page=(page+dir+5)%5; focus=true; }
    }
    ImGui::PushFont(nullptr,22.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{32*ui_scale,24*ui_scale});
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{12*ui_scale,7*ui_scale});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{14*ui_scale,8*ui_scale});
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding,5*ui_scale);
    ImGui::PushStyleColor(ImGuiCol_WindowBg,{.032f,.068f,.115f,.97f});
    ImGui::PushStyleColor(ImGuiCol_TextDisabled,{.68f,.77f,.84f,1.f});
    ImGui::PushStyleColor(ImGuiCol_NavCursor,{1.f,.81f,.39f,1.f});
    ImGui::PushStyleColor(ImGuiCol_CheckMark,{.50f,.88f,.88f,1.f});
    ImGui::SetNextWindowPos({w*.5f,h*.5f},ImGuiCond_Always,{.5f,.5f});
    ImGui::SetNextWindowSize({std::min(w*.94f,1040.f*ui_scale),std::min(h*.92f,850.f*ui_scale)},ImGuiCond_Always);
    if (focus) ImGui::SetNextWindowScroll({0,0});
    if (ImGui::Begin("异度之刃 2   /   PS5 设置",nullptr,ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove)) {
        auto saved=[&](bool ok,bool restart=false) {
            status_msg=ok ? (restart ? "已保存游戏启动设置" : "已保存") : "写入失败，请检查配置目录";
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
        ImGui::PushFont(nullptr,28.f);
        ImGui::TextUnformatted("异度之刃 2    /    PS5 设置");
        ImGui::PopFont();
        ImGui::SameLine(565*ui_scale);
        ImGui::TextDisabled("方向键  选择      ×  确认      ○  返回");
        ImGui::Spacing();
        ImGui::TextColored(gold,"L1");
        const char* tabs[]={"快捷设置","画面","手柄","游戏辅助","系统"};
        for (int i=0;i<5;++i) {
            ImGui::SameLine((94+i*170)*ui_scale);
            ImGui::TextColored(i==page?gold:ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled),"%s",tabs[i]);
            if (i==page) {
                auto lo=ImGui::GetItemRectMin(),hi=ImGui::GetItemRectMax();
                ImGui::GetWindowDrawList()->AddLine({lo.x,hi.y+4*ui_scale},{hi.x,hi.y+4*ui_scale},
                    ImGui::GetColorU32(gold),3*ui_scale);
            }
        }
        ImGui::SameLine(946*ui_scale);
        ImGui::TextColored(gold,"R1");
        ImGui::Separator();
        const bool pending=boot_res!=res_idx || boot_rate!=fps_idx || boot_lang!=lang_idx ||
                           initial_warm!=boot_warm || initial_lead!=lead_one || initial_detail!=detailed_log;
        ImGui::TextColored(pending?gold:aqua,"%s",pending?"有设置等待重启":"更改后自动保存");
        ImGui::SameLine(330*ui_scale);
        ImGui::TextDisabled("%s",status_msg.empty()?"按 L1 / R1 切换页面":status_msg.c_str());
        ImGui::PushItemWidth(530*ui_scale);
        if (page==0) {
        if (last_out>0)
            ImGui::TextColored(aqua,"打开前    实帧 %.1f     生成 %.1f     输出 %.1f FPS",last_real,last_gen,last_out);
        else ImGui::TextDisabled("等待游戏帧率采样");
        const auto dims=fg::render_extent.load();
        if (dims) ImGui::Text("渲染 %u × %u     输出 %u × %u",unsigned(dims>>32),unsigned(dims),f.extent.width,f.extent.height);
        ImGui::SeparatorText("帧生成");
        const char* methods[]={"关闭##fg","MihawkGen","小黄鸭 LSFG"};
        for (int i=0;i<3;i++) {
            if (i) ImGui::SameLine(0,30*ui_scale);
            if (focus && fg::method==i) ImGui::SetKeyboardFocusHere();
            if (ImGui::RadioButton(methods[i],fg::method==i) && fg::method!=i) {
                bool ok=config_write("ps5","framegen",std::to_string(i));
                if (ok) fg::method=i;
                saved(ok);
            }
            if (fg::method==i) ImGui::SetItemDefaultFocus();
        }
        ImGui::BeginDisabled(!fg::method);
        option("自适应补至 60 帧","adaptive",fg::adaptive);
        ImGui::SameLine();
        option("低延迟","low_latency",fg::low_latency);
        ImGui::SameLine();
        option("界面分离","split_hud",fg::split_hud);
        ImGui::EndDisabled();
        if (!fg::method) ImGui::TextDisabled("选择算法即可开启。关闭时只使用游戏真实帧。");
        else {
            const char* running=fg::running_method==2?"小黄鸭 LSFG":fg::running_method==1?"MihawkGen":"未启用";
            ImGui::Text("实际算法  %s    状态  %s",running,fg::status);
            ImGui::TextDisabled("%s",fg::adaptive?"实帧不足时按需补帧，已达目标时生成数可以为零。":"固定倍帧模式，建议搭配游戏 30 FPS。");
        }
        ImGui::SeparatorText("屏幕性能信息");
        const char* views[]={"关闭##hud","精简帧率","详细调试"};
        const int mode=!hud_pos ? 0 : compact_hud ? 1 : 2;
        for (int i=0;i<3;i++) {
            if (i) ImGui::SameLine(0,30*ui_scale);
            if (ImGui::RadioButton(views[i],mode==i) && mode!=i) {
                const int pos=i?last_hud_pos:0;
                const bool compact=i?i==1:compact_hud;
                bool ok=config_write_keys("ps5",{{"fps_hud_pos",std::to_string(pos)},
                                                 {"compact_hud",compact?"true":"false"}});
                if (ok) { hud_pos=pos; compact_hud=compact; }
                saved(ok);
            }
        }
        if (hud_pos) {
            const char* positions[]={"左上","顶部居中","右上","左下","右下"};
            int pos=hud_pos-1;
            ImGui::SetNextItemWidth(185.f*ui_scale);
            if (ImGui::Combo("显示位置",&pos,positions,5)) {
                bool ok=config_write("ps5","fps_hud_pos",std::to_string(pos+1));
                if (ok) last_hud_pos=hud_pos=pos+1;
                saved(ok);
            }
            if (!compact_hud) {
                ImGui::SameLine();
                option("显示帧时间","show_frametime",show_frametime);
            }
        }
        ImGui::TextDisabled("屏幕显示与文件日志独立。关闭显示不会停止记录日志。");
        ImGui::SeparatorText("任务导航    /    移植自 GitHub    weile10000/xc2-ns2-recomp");
        bool navigation=::xc2::nav::enabled();
        if (ImGui::Checkbox("显示任务导航",&navigation)) {
            if (!save_navigation(navigation)) navigation=::xc2::nav::enabled();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("游戏中按 R1 + 触摸板或 L1 + 触摸板切换");
        ImGui::BeginDisabled(!navigation);
        int nav_style=fg::route_available?fg::nav_mode.load()-1:0;
        const char* nav_styles[]={"仅目标标记","目标标记和地面引导线"};
        ImGui::SetNextItemWidth(310*ui_scale);
        if (ImGui::Combo("导航模式",&nav_style,nav_styles,fg::route_available?2:1) &&
            save("xc2","nav_mode",std::to_string(nav_style+1))) {
            fg::nav_mode=nav_style+1;
        }
        ImGui::SameLine();
        ImGui::TextDisabled(fg::route_available?"有可用路线时显示引导线":"当前仅支持目标标记");
        option("推荐传送地标","landmark_hint",fg::landmark_hint);
        ImGui::SameLine();
        ImGui::TextDisabled("在目标距离下方显示附近的传送点");
        option("顶部导航提示","nav_banner",fg::nav_banner);
        ImGui::SameLine();
        ImGui::TextDisabled("显示进场、跨地图和导航模式提示");
        ImGui::EndDisabled();
        if (ImGui::Button("返回游戏",{-1,0})) visible.store(false,std::memory_order_release);
        }
        if (page==2) {
            ImGui::SeparatorText("手柄与快捷键");
            if (focus) ImGui::SetKeyboardFocusHere();
            const char* layouts[]={"自动（沿用原配置）","PS5 位置  × 确认","任天堂位置  ○ 确认，PS 图标","任天堂位置  ○ 确认，ABXY 图标"};
            int layout=fg::layout.load();
            if (ImGui::Combo("游戏按键布局",&layout,layouts,4)) {
                bool ok=config_write("ps5","button_layout",std::to_string(layout));
                if (ok) fg::layout=layout;
                saved(ok);
            }
            if (fg::layout.load()>=2) {
                ImGui::TextColored(gold,"游戏内   ○ = A    × = B    △ = X    □ = Y");
            } else if (fg::layout.load()==1) {
                ImGui::TextColored(gold,"非战斗   × = A    ○ = B    △ = X    □ = Y");
            }
            ImGui::TextUnformatted("L1 / R1 对应 L / R，L2 / R2 对应 ZL / ZR。");
            ImGui::TextUnformatted("长按触摸板 0.65 秒打开 PS5 设置。");
            ImGui::TextUnformatted("切换任务导航    R1 + 触摸板    或    L1 + 触摸板");
            ImGui::TextUnformatted("短按触摸板打开地图（减号），Options 打开菜单（加号）。");
            ImGui::TextUnformatted("设置内固定 × 确认、○ 返回。战斗按游戏提示操作。");
            int vibration=fg::strength.load();
            if (ImGui::SliderInt("手柄振动",&vibration,0,100,"%d%%")) {
                if (!vibration_dirty) old_vibration=fg::strength.load();
                fg::strength=vibration;
                vibration_dirty=true;
            }
            if (vibration_dirty && !ImGui::IsItemActive()) flush_sliders();
            if (ImGui::Button("测试振动")) fg::pulse=true;
        }
        if (page==3) {
            auto& builtin=xc::builtin::session;
            ImGui::SeparatorText("内置金手指   /   3.0.1");
            if (focus) ImGui::SetKeyboardFocusHere();
            if (!builtin.ready.load()) {
                ImGui::TextDisabled("当前模块未就绪，内置辅助不可用。");
            } else {
                ImGui::TextColored(gold,"仅本次运行有效。已获得的经验和金钱会随游戏存档保留。");
                bool protect=builtin.protect.load();
                if (ImGui::Checkbox("战斗无敌（己方）",&protect)) builtin.protect=protect;
                ImGui::TextDisabled("仅阻止常规战斗扣血，不干预剧情和强制倒地。");
                auto multiplier=[](const char* label,std::atomic<unsigned>& factor) {
                    const char* labels[]={"1 倍（关闭）","2 倍","4 倍","8 倍","16 倍"};
                    int index=0;
                    const unsigned current=factor.load();
                    for (int i=1;i<5;i++) if (xc::builtin::factors[i]==current) index=i;
                    ImGui::SetNextItemWidth(220*ImGui::GetFontSize()/18.f);
                    if (ImGui::Combo(label,&index,labels,5)) factor=xc::builtin::factors[index];
                };
                multiplier("经验倍率",builtin.exp);
                multiplier("金钱倍率",builtin.money);
                ImGui::TextDisabled("仅放大新增的直接经验与收入，保留原上限。消费照常扣除。");
                ImGui::Text("本次生效次数    免伤 %u    经验 %u    金钱 %u",
                    builtin.protected_hits.load(),builtin.exp_hits.load(),builtin.money_hits.load());
                if (ImGui::Button("关闭全部内置金手指")) builtin.reset();
            }
            ImGui::SeparatorText("探索与队伍");
            auto assist=[&](const char* label,const char* key) {
                bool value=config_get_bool("xc2",key,false);
                if (ImGui::Checkbox(label,&value)) save("xc2",key,value?"true":"false");
            };
            assist("即时切换队伍领袖","party_switch");
            ImGui::TextDisabled("按住 L1，□ / ○ 切换御刃者，探索时 × / △ 切换异刃。");
            assist("光焰同屏","dual_aegis");
            ImGui::TextDisabled("仅在符合剧情和队伍条件的探索场景生效。");
            ImGui::SeparatorText("外部金手指");
            auto entries=nxrt::cheats::runtime_entries();
            if (entries.empty()) {
                ImGui::TextDisabled("尚未加载与本版本匹配的本地金手指。");
            } else {
                ImGui::TextWrapped("勾选表示运行。暂停仅对本次游戏有效，已改变的数值不会还原。");
                for (std::size_t i=0;i<entries.size();i++) {
                    auto& row=entries[i];
                    ImGui::PushID(int(i));
                    if (ImGui::Checkbox("##running",&row.running))
                        status_msg=nxrt::cheats::set_running(i,row)?"本次游戏生效":"列表已变化，请重试";
                    ImGui::SameLine();
                    ImGui::TextWrapped("%s / %s",row.mod.c_str(),row.title.c_str());
                    ImGui::PopID();
                }
            }
        }
        if (page==1) {
            ImGui::SeparatorText("时域重建    /    即时生效");
            if (focus) ImGui::SetKeyboardFocusHere();
            const char* modes[]={"关闭（双线性）","TAAU","FSR 3.1.4"};
            const char* levels[]={"原版","低","中","高"};
            int mode=fg::temporal_mode.load(),level=fg::anti_ghost.load();
            if (ImGui::Combo("时域重建",&mode,modes,IM_ARRAYSIZE(modes))) {
                bool ok=config_write("ps5","temporal_mode",std::to_string(mode));
                if (ok) fg::select_temporal(mode,level);
                else mode=fg::temporal_mode.load();
                saved(ok);
            }
            if (mode==1 && ImGui::Combo("抗重影",&level,levels,IM_ARRAYSIZE(levels))) {
                bool ok=config_write("ps5","anti_ghost",std::to_string(level));
                if (ok) fg::select_temporal(mode,level);
                saved(ok);
            }
            int active=fg::temporal_active.load();
            if (fg::temporal_dirty || active<0) ImGui::TextDisabled("等待下一帧场景更新");
            else if (active!=mode) ImGui::TextColored(gold,"已回退到 %s",modes[active]);
            else ImGui::TextDisabled("实际运行  %s    时域重建可即时切换",modes[active]);
            ImGui::SeparatorText("游戏渲染    /    重启生效");
            const auto current=fg::render_extent.load();
            if (current) ImGui::TextDisabled("当前渲染 %u × %u     输出 %u × %u",unsigned(current>>32),unsigned(current),f.extent.width,f.extent.height);
            const char* dims[]={"1440p (2560 × 1440)","1800p (3200 × 1800)","原生 4K (3840 × 2160)","自动"};
            static_assert(IM_ARRAYSIZE(dims)==fg::automatic+1);
            int selected=res_idx;
            if (ImGui::Combo("内部分辨率",&selected,dims,IM_ARRAYSIZE(dims))) {
                bool ok=fg::save_resolution(selected);
                if (ok) res_idx=selected;
                saved(ok,true);
            }
            const char* rates[]={"30 FPS","60 FPS","默认"};
            int fps=fps_idx;
            if (ImGui::Combo("游戏帧率",&fps,rates,3) &&
                save("xc2","fps",fps==2?"0":fps?"60":"30",true)) fps_idx=fps;
            bool lead=lead_one;
            if (ImGui::Checkbox("提前提交一帧（实验）",&lead)) {
                bool ok=lead ? config_write_keys("nvn",{{"present_ahead","1"},{"acquire_wait","true"},{"snapshot_instances","true"}})
                             : config_write("nvn","present_ahead","0");
                if (ok) lead_one=lead;
                saved(ok,true);
            }
            ImGui::TextDisabled("重启后生效。可减少渲染等待，出现闪烁或模型错乱时请关闭。");
            ImGui::SeparatorText("空间放大    /    即时生效");
            const char* scales[]={"关闭","FSR 1"};
            int spatial=upscale_idx;
            if (ImGui::Combo("空间放大",&spatial,scales,2) &&
                save("upscale","mode",spatial?"fsr1":"off")) {
                upscale_idx=spatial;
                auto es=nxrt::extras::settings();
                es.upscale.mode=upscale_idx?nxrt::extras::UpscaleMode::Fsr1:nxrt::extras::UpscaleMode::Off;
                nxrt::extras::set_settings(es);
            }
            if (upscale_idx)
                ImGui::TextDisabled(fg::clock_ms()-fg::spatial_last_ms.load()<1000
                    ? "FSR 1 正在放大画面" : "FSR 1 待命，仅在需要放大时运行");
            int sharp=sharp_pct;
            ImGui::BeginDisabled(!upscale_idx);
            if (ImGui::SliderInt("FSR 1 锐化",&sharp,0,100,"%d%%")) {
                if (!sharp_dirty) old_sharp=sharp_pct;
                sharp_pct=sharp;
                auto es=nxrt::extras::settings();
                es.upscale.sharpness=sharp_pct/100.;
                nxrt::extras::set_settings(es);
                sharp_dirty=true;
            }
            ImGui::EndDisabled();
            if (sharp_dirty && !ImGui::IsItemActive()) flush_sliders();
        }
        if (page==4) {
            ImGui::SeparatorText("启动与调试日志");
            ImGui::Text("P99 %.1f ms    游戏映射 %u MiB    分配失败 %u 次",fg::monitor.times.summarize().p99_us/1000.,
                fg::vamm_mib.load(),fg::dmem_failures.load());
            if (focus) ImGui::SetKeyboardFocusHere();
            bool warm=boot_warm;
            if (ImGui::Checkbox("启动时预热已记录的管线",&warm) &&
                save("nvn","prewarm_boot",warm?"true":"false",true)) boot_warm=warm;
            ImGui::Text("管线缓存  %s",fg::cache_status.load());
            option("写入性能日志文件","debug_log",fg::monitor.logging);
            if (fg::monitor.logging && fg::log_failed) ImGui::TextUnformatted("日志写入失败");
            bool detail=detailed_log;
            if (ImGui::Checkbox("详细调试日志",&detail) &&
                save("ps5","detailed_log",detail?"true":"false",true)) detailed_log=detail;
            ImGui::TextDisabled("预热、详细日志与游戏语言在重启后生效。");
            ImGui::SeparatorText("声音与语言");
            int volume=audio_vol;
            if (ImGui::SliderInt("主音量",&volume,0,100,"%d%%")) {
                if (!volume_dirty) old_volume=audio_vol;
                audio_vol=volume;
                nxrt::audio::set_master_volume(audio_vol*.01f);
                volume_dirty=true;
            }
            if (volume_dirty && !ImGui::IsItemActive()) flush_sliders();
            const char* langs[]={"自动","西班牙语（拉美）","西班牙语（西班牙）","英语（美国）","英语（英国）",
                                 "法语","德语","意大利语","日语","韩语","简体中文","繁体中文"};
            int lang=lang_idx;
            if (ImGui::Combo("游戏语言",&lang,langs,12) &&
                save("system","language",language_keys[lang],true)) lang_idx=lang;
        if (show_port_credit) ImGui::TextDisabled("PS5 Port  |  %s",legal_notice.credit_url);
        ImGui::Separator();
        if (ImGui::Button("退出到 PS5 桌面",{-1,0})) ImGui::OpenPopup("退出游戏");
        if (ImGui::BeginPopupModal("退出游戏",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted("未保存的进度会丢失。确认退出吗？");
            if (ImGui::Button("取消") || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight,false)) ImGui::CloseCurrentPopup();
            ImGui::SetItemDefaultFocus();
            ImGui::SameLine();
            if (ImGui::Button("确认退出")) {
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
        ImGui::PopItemWidth();
    }
    ImGui::End();
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar(4);
    ImGui::PopFont();
}
static constexpr const char* language_keys[12]={"auto","es-419","es","en-US","en-GB","fr","de","it","ja","ko","zh-Hans","zh-Hant"};
bool boot_warm=true;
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
    status_msg=ok?"已保存":"写入失败，已还原未保存项";
    sharp_dirty=volume_dirty=vibration_dirty=false;
}
