"""连接 XC2 的设备特性链、交换链、PS5 菜单与统计。"""


def device(s, once):
    s = '#include "options.hpp"\n' + s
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
    uint32_t fg_min=0;""")
    s = once(s, "if (capture_supported) usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;", """if (capture_supported) usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        fg_min=caps.minImageCount;
        fg_supported=capture_supported && (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT);
        if (fg_supported) usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;""")
    assert s.count("extras::framegen_swapchain_reset();") == 2
    s = s.replace("extras::framegen_swapchain_reset();", "fg.reset(vk());")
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
            fg.base=xc::ps5::accepted(pr);""")
    end = "    if (!s.headless && s.latency) s.latency->present_end();"
    return once(s, end, "    if (!s.headless) fg.end();\n" + end)


def menu(s, once, section):
    s = '#include "options.hpp"\n' + s
    s = section(s, "            static constexpr const char *kRenderDims",
                "            static constexpr const char *kUpscaleLabels", """            if (ImGui::Combo("3D resolution (restart)", &res_idx, kResNames, 3)) {
                if (!config_write_keys("xc2",{{"native_res",res_idx==2 ? "0" : "1"},
                    {"native_w",res_idx==1 ? "3840" : "2560"},{"native_h",res_idx==1 ? "2160" : "1440"}}))
                    status_msg="Cannot save 3D settings";
            }
            if (ImGui::Combo("Game FPS (restart)", &fps_idx, kFpsLabels, 3))
                config_write("xc2","fps", fps_idx==2 ? "0" : fps_idx ? "60" : "30");
            namespace fg=xc::ps5;
            const char* methods[]={"Off","MihawkGen","LSFG Performance"};
            if (ImGui::Combo("Frame generation",&fg::method,methods,3))
                config_write("ps5","framegen",std::to_string(fg::method));
            if (ImGui::Checkbox("Adaptive 60 Hz",&fg::adaptive))
                config_write("ps5","adaptive",fg::adaptive ? "true" : "false");
            if (ImGui::Checkbox("Low latency",&fg::low_latency))
                config_write("ps5","low_latency",fg::low_latency ? "true" : "false");
            ImGui::Text("FG: %s  |  Real p99 %.1f ms",fg::status,fg::timing.summarize().p99_us/1000.0);

""")
    s = section(s, '        const std::string ren = config_get_str("xc3n2"', '        const std::string um =',
                """        s.res_idx=config_get_int("xc2","native_res",0)==0 ? 2 : config_get_int("xc2","native_w",2560)>=3840;
        auto fps=config_get_int("xc2","fps",0);
        s.fps_idx=fps==60 ? 1 : fps==30 ? 0 : 2;
        xc::ps5::method=std::clamp<int64_t>(config_get_int("ps5","framegen",0),0,2);
        xc::ps5::adaptive=config_get_bool("ps5","adaptive",true);
        xc::ps5::low_latency=config_get_bool("ps5","low_latency",true);
""")
    s = once(s, 'ImGui::TextColored(gold, "%4.1f FPS", fps_ema);',
             'ImGui::TextColored(gold,"Real %.1f  Gen %.1f  Out %.1f",xc::ps5::real_fps,xc::ps5::gen_fps,xc::ps5::out_fps);')
    s = s.replace("kUpscaleLabels, 3", "kUpscaleLabels, 2")
    s = section(s, "constexpr const char *kResNames", "constexpr double kFpsTargets", """
constexpr const char *kResNames[3] = {"1440p", "2160p", "Auto"};
constexpr const char *kResShort[3] = {"1440p", "2160p", "Auto"};
""")
    s = s.replace('kFpsLabels[2] = {"30 FPS", "60 FPS"}', 'kFpsLabels[3] = {"30 FPS", "60 FPS", "Default"}')
    s = s.replace("kResShort[std::clamp(res_idx, 0, 1)]", "kResShort[std::clamp(res_idx, 0, 2)]")
    s = s.replace('else if (um == "nis") s.upscale_idx = 2;', '').replace('FSR / NIS Sharpness','FSR Sharpness')
    return s
