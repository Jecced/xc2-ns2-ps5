// SPDX-License-Identifier: GPL-3.0-or-later
// 此段在 PS5 Overlay::Impl 中编译，沿用手柄导航及法律声明。
void draw_ps5_menu(const FrameInfo& f) {
    namespace fg=xc::ps5;
    float w=float(f.extent.width),h=float(f.extent.height);
    ImGui::SetNextWindowPos({w*.5f,h*.5f},ImGuiCond_Always,{.5f,.5f});
    ImGui::SetNextWindowSize({std::min(w*.93f,730.f*ui_scale),std::min(h*.89f,780.f*ui_scale)},ImGuiCond_Always);
    if (ImGui::Begin("异度之刃 2   /   PS5 设置",nullptr,ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove)) {
        auto saved=[&](bool ok,bool restart=false) {
            status_msg=ok ? (restart ? "已保存，重启游戏后生效" : "已保存") : "写入失败，请检查配置目录";
        };
        auto save=[&](const char* group,const char* key,const std::string& value,bool restart=false) {
            saved(config_write(group,key,value),restart);
        };
        auto option=[&](const char* label,const char* key,bool& v) {
            if (ImGui::Checkbox(label,&v)) save("ps5",key,v?"true":"false");
        };
        ensure_legal_notice();
        ImGui::TextDisabled("PS5 Port  |  %s",legal_notice.credit_url);
        if (!status_msg.empty()) ImGui::TextUnformatted(status_msg.c_str());
        ImGui::SeparatorText("画面与性能");
        const char* dims[]={"1440p (2560 x 1440)","4K (3840 x 2160)","自动"};
        int selected=res_idx;
        if (ImGui::Combo("内部分辨率",&selected,dims,3)) {
            bool ok=fg::save_resolution(selected);
            if (ok) res_idx=selected;
            saved(ok,true);
        }
        const char* rates[]={"30 FPS","60 FPS","默认"};
        if (ImGui::Combo("游戏帧率",&fps_idx,rates,3))
            save("xc2","fps",fps_idx==2?"0":fps_idx?"60":"30",true);
        const char* methods[]={"关闭","MihawkGen","小黄鸭 LSFG Performance"};
        if (ImGui::Combo("帧生成",&fg::method,methods,3)) save("ps5","framegen",std::to_string(fg::method));
        option("自适应补至 60 帧","adaptive",fg::adaptive);
        ImGui::SameLine();
        option("低延迟插帧","low_latency",fg::low_latency);
        option("界面分离","split_hud",fg::split_hud);
        ImGui::Text("插帧状态  %s   |   P99 %.1f ms",fg::status,fg::monitor.times.summarize().p99_us/1000.);
        const char* scales[]={"关闭","FSR 1"};
        if (ImGui::Combo("空间放大",&upscale_idx,scales,2)) {
            auto es=nxrt::extras::settings();
            es.upscale.mode=upscale_idx?nxrt::extras::UpscaleMode::Fsr1:nxrt::extras::UpscaleMode::Off;
            nxrt::extras::set_settings(es);
            save("upscale","mode",upscale_idx?"fsr1":"off");
        }
        if (ImGui::SliderInt("FSR 锐化",&sharp_pct,0,100,"%d%%")) {
            auto es=nxrt::extras::settings();
            es.upscale.sharpness=sharp_pct/100.;
            nxrt::extras::set_settings(es);
            sharp_dirty=true;
        }
        if (sharp_dirty && !ImGui::IsItemActive()) flush_sliders();
        ImGui::SeparatorText("性能监控");
        const char* positions[]={"关闭","左上","顶部居中","右上","左下","右下"};
        if (ImGui::Combo("帧率显示位置",&hud_pos,positions,6)) save("ps5","fps_hud_pos",std::to_string(hud_pos));
        option("显示帧时间","show_frametime",show_frametime);
        ImGui::SeparatorText("启动和诊断");
        if (ImGui::Checkbox("启动时预热着色器",&boot_warm))
            save("nvn","prewarm_boot",boot_warm?"true":"false",true);
        ImGui::Text("管线缓存  %s",fg::cache_status.load());
        option("调试日志","debug_log",fg::monitor.logging);
        if (fg::monitor.logging && fg::log_failed) ImGui::TextUnformatted("日志写入失败");
        ImGui::SeparatorText("声音与语言");
        if (ImGui::SliderInt("主音量",&audio_vol,0,100,"%d%%")) {
            nxrt::audio::set_master_volume(audio_vol*.01f);
            volume_dirty=true;
        }
        if (volume_dirty && !ImGui::IsItemActive()) flush_sliders();
        int vibration=fg::strength.load();
        if (ImGui::SliderInt("手柄振动",&vibration,0,100,"%d%%")) {
            fg::strength=vibration;
            vibration_dirty=true;
        }
        if (vibration_dirty && !ImGui::IsItemActive()) flush_sliders();
        if (ImGui::Button("测试振动")) fg::pulse=true;
        const char* langs[]={"自动","西班牙语（拉美）","西班牙语（西班牙）","英语（美国）","英语（英国）",
                             "法语","德语","意大利语","日语","韩语","简体中文","繁体中文"};
        if (ImGui::Combo("游戏语言",&lang_idx,langs,12)) save("system","language",language_keys[lang_idx],true);
        ImGui::Separator();
        if (ImGui::Button("返回游戏",{-1,0})) visible.store(false,std::memory_order_release);
        if (ImGui::Button("退出到 PS5 桌面",{-1,0})) ImGui::OpenPopup("退出游戏");
        if (ImGui::BeginPopupModal("退出游戏",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted("未保存的进度会丢失。确认退出吗？");
            if (ImGui::Button("取消")) ImGui::CloseCurrentPopup();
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
    ImGui::End();
}
static constexpr const char* language_keys[12]={"auto","es-419","es","en-US","en-GB","fr","de","it","ja","ko","zh-Hans","zh-Hant"};
bool boot_warm=true;
bool sharp_dirty=false,volume_dirty=false,vibration_dirty=false;
void flush_sliders() {
    if (!sharp_dirty && !volume_dirty && !vibration_dirty) return;
    bool ok=true;
    if (sharp_dirty) ok &= config_write("upscale","sharpness",std::to_string(sharp_pct/100.));
    if (volume_dirty) ok &= config_write("audio","volume",std::to_string(audio_vol/100.));
    if (vibration_dirty) ok &= config_write("ps5","vibration",std::to_string(xc::ps5::strength.load()));
    status_msg=ok?"已保存":"保存失败";
    sharp_dirty=volume_dirty=vibration_dirty=false;
}
