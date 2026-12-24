"""连接 XC2 的设备特性链、交换链、PS5 菜单与统计。"""


def device(s, once):
    s = '#include "options.hpp"\n' + s
    # 让流式纹理池按更小的连续块增长。超大纹理仍可走原来的默认分配器。
    s = once(s, "constexpr VkDeviceSize kStreamTextureBlock = 64ull << 20;",
             "constexpr VkDeviceSize kStreamTextureBlock = 32ull << 20;")
    # PS5 共用内存。缩小默认池增长粒度，保留独立分配和纹理专用池。
    s = once(s, "    aci.physicalDevice = physical_;", """
    aci.preferredLargeHeapBlockSize = 64ull << 20;
    aci.physicalDevice = physical_;""")
    s = once(s, "bool rba2 = false;", """bool rba2 = false;
    VkPhysicalDeviceRobustness2FeaturesEXT fg2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT};""")
    s = once(s, "if (x_prb && has_dext(VK_EXT_ROBUSTNESS_2_EXTENSION_NAME))",
             "if (has_dext(VK_EXT_ROBUSTNESS_2_EXTENSION_NAME))")
    s = once(s, "if (rba2) dev_exts.push_back", """fg2.nullDescriptor = r2.nullDescriptor;
        if ((x_prb && rba2) || fg2.nullDescriptor) dev_exts.push_back""")
    call = "r = vkCreateDevice(physical_, &dci, nullptr, &device_);"
    return once(s, call, """if (fg2.nullDescriptor) { fg2.pNext=en.pNext; en.pNext=&fg2; }
    """ + call + """
    xc::ps5::lsfg_enabled = r==VK_SUCCESS && fg2.nullDescriptor && a12.shaderFloat16 &&
        af.shaderStorageImageWriteWithoutFormat && af.shaderStorageImageExtendedFormats;""")


def renderer(s, once):
    s = '#include <volk.h>\n#include "present.hpp"\n' + s
    s = once(s, "bool capture_supported = true;", """bool capture_supported = true;
    xc::ps5::Present fg;
    bool fg_supported=false;
    bool fg_sampled=false;
    uint32_t fg_min=0;""")
    s = once(s, "if (capture_supported) usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;", """if (capture_supported) usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        fg_min=caps.minImageCount;
        fg_supported=capture_supported && (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT);
        if (fg_supported) usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        fg_sampled=false;
        if (fg_supported && (caps.supportedUsageFlags & VK_IMAGE_USAGE_SAMPLED_BIT) &&
            (chosen.format==VK_FORMAT_B8G8R8A8_UNORM || chosen.format==VK_FORMAT_R8G8B8A8_UNORM) &&
            nxrt::config_get_bool("gfx","fg_direct_hud",true)) {
            ImageDesc test;
            test.format=chosen.format;
            test.usage=usage | VK_IMAGE_USAGE_SAMPLED_BIT;
            std::string why;
            if (dev->image_supported(test,&why)) {
                usage=test.usage;
                fg_sampled=true;
            }
        }""")
    assert s.count("extras::framegen_swapchain_reset();") == 2
    s = s.replace("extras::framegen_swapchain_reset();", "fg.reset(vk());")
    s = once(s, "    s.info.has_scene_vp = false;",
             "    s.fg.observe(s.info.has_scene_vp ? s.info.scene_vp : nullptr);\n    s.info.has_scene_vp = false;")
    s = once(s, "    const bool capturing =", """    auto& fg=s.fg;
    fg.begin(s,slot.cmd,t.image);
    const bool capturing =""")
    s = once(s, "VkSemaphoreSubmitInfo waits[3]", "VkSemaphoreSubmitInfo waits[4]")
    s = once(s, "VkSemaphoreSubmitInfo signals[4] = {};", """VkSemaphoreSubmitInfo signals[5] = {};
    if (fg.wait) {
        waits[nwaits++] = {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,nullptr,fg.wait,0,VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT};
        signals[si.signalSemaphoreInfoCount++] = {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,nullptr,fg.signal,0,VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT};
    }""")
    s = once(s, "            const VkResult pr = vkQueuePresentKHR(s.dev->queue(), &pi);",
             """            VkResult pr;
            {
                std::lock_guard<std::mutex> lk(s.dev->queue_mutex());
                fg.present(s);
                pr = vkQueuePresentKHR(s.dev->queue(), &pi);
            }
            fg.base=xc::ps5::accepted(pr);\n            fg.pair_done();""")
    end = "    if (!s.headless && s.latency) s.latency->present_end();"
    return once(s, end, "    if (!s.headless) fg.end();\n" + end)


def menu(s, once, section):
    # 保留首帧确认，周期落盘交给性能日志线程，避免在绘制结束时等待文件系统。
    s = once(s, "bs.dispatches));\n        nxrt::log_flush();",
             "bs.dispatches));\n        if (n == 1) nxrt::log_flush();")
    s = 'namespace xc2::nav { bool enabled(); void set_enabled(bool); }\n' + s
    s = '#include "setup_text.hpp"\n#include "menu_pad.hpp"\n#include "runtime_entries.hpp"\n#include "builtin.hpp"\n' + s
    # 设置入口限定为实体触摸板长按，不再识别手柄位组合或外部打开请求。
    s = section(s, "    const uint64_t chord1 =", "    s.prev_buttons = buttons;", "")
    s = once(s, "if (impl_) impl_->visible.store(v, std::memory_order_release);",
             "if (impl_ && !v) impl_->visible.store(false, std::memory_order_release);")
    s = once(s, "if (impl_) impl_->visible.store(!visible(), std::memory_order_release);", "request_hide();")
    s = once(s, "    const bool show_menu = s.visible.load(std::memory_order_acquire);",
             """    s.handle_shortcuts(keyboard_open() || xc::pack::preparing.load());
    const bool show_menu = s.visible.load(std::memory_order_acquire);""")
    s = once(s, "    s.prev_buttons = buttons;", """    const bool back=(buttons & hid::btn(hid::kBtnB)) && !(s.prev_buttons & hid::btn(hid::kBtnB));
    s.prev_buttons = buttons;""")
    s = once(s, "    if ((buttons & hid::btn(hid::kBtnB)) && !(s.swallow_mask & hid::btn(hid::kBtnB))) {",
             "    if (back && !ImGui::IsAnyItemActive()) {")
    s = once(s, "ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)",
             "ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)")
    s = once(s, "    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;",
             "    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;\n    io.ConfigNavCursorVisibleAlways=true;")
    s = '#include "options.hpp"\n' + s
    s = '#include "defaults.hpp"\n#include "nxrt/audio_sink.h"\n#include "menu_font.inc"\n' + s
    s = section(s, "    void draw_ps5_menu(", "\n};", '#include "menu.inc"\n')
    s = once(s, "io.Fonts->AddFontDefaultVector();", """ImFontConfig font_config{};
    font_config.FontDataOwnedByAtlas=false;
    io.Fonts->AddFontFromMemoryTTF(xc_font,sizeof xc_font,18.f,&font_config);""")
    s = once(s, "    if (!show_menu &&", "    xc::ps5::ui_paused=show_menu || show_kbd;\n    if (!show_menu) { s.flush_sliders(); s.menu_session=false; }\n    if (!show_menu &&")
    s = section(s, "    static constexpr int kMap[4]", "\n}", "    (void)c;")
    s = section(s, '        const std::string ren = config_get_str("xc3n2"', '        const std::string um =',
                """        s.res_idx=xc::ps5::resolution_index();
        auto fps=config_get_int("xc2","fps",0);
        s.fps_idx=fps==60 ? 1 : fps==30 ? 0 : 2;
        s.audio_vol=static_cast<int>(nxrt::audio::master_volume()*100.f+0.5f);
        s.boot_warm=config_get_bool("nvn","prewarm_boot",true);
        s.lead_one=config_get_str("nvn","present_ahead","auto")=="1";
        s.show_port_credit=config_get_bool("ps5","show_boot_credit",true);
        s.toast_done=!s.show_port_credit;
        xc::ps5::monitor.logging=config_get_bool("ps5","debug_log",false);
        s.detailed_log=config_get_bool("ps5","detailed_log",false);
        s.show_frametime=config_get_bool("ps5","show_frametime",true);
        xc::ps5::layout=std::clamp<int64_t>(config_get_int("ps5","button_layout",0),0,3);

        s.compact_hud=config_get_bool("ps5","compact_hud",false);
        if (s.hud_pos) s.last_hud_pos=s.hud_pos;
        xc::ps5::method=std::clamp<int64_t>(config_get_int("ps5","framegen",0),0,2);
        xc::ps5::split_hud=config_get_bool("ps5","split_hud",true);
        xc::ps5::landmark_hint=config_get_bool("ps5","landmark_hint",false);
        xc::ps5::nav_banner=config_get_bool("ps5","nav_banner",false);
        xc::ps5::adaptive=config_get_bool("ps5","adaptive",true);
        xc::ps5::low_latency=config_get_bool("ps5","low_latency",true);
""")
    s = section(s, '            ImGui::TextColored(gold, "%4.1f FPS"', '\n        }\n        ImGui::End();', '#include "counter.inc"\n')
    s = section(s, "constexpr const char *kResNames", "/* Apply Fire Emblem", """
constexpr const char *kResShort[4] = {"1440p", "1800p", "4K", "Auto"};
""")
    s = once(s, 'config_get_str("system", "language", "auto")', 'config_get_str("system", "language", "zh-Hans")')
    s = s.replace("kResShort[std::clamp(res_idx, 0, 1)]", "kResShort[std::clamp(res_idx, 0, 3)]")
    s = s.replace('else if (um == "nis") s.upscale_idx = 2;', '')
    return s
