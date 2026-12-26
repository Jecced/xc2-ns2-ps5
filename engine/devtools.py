# SPDX-License-Identifier: GPL-3.0-or-later
"""从正式版剔除上游自动化控制和测试采样，保留设备、队列及游戏功能。"""


def release(path, s, once, section):
    name = path.name
    if name == "xc3n2_platform_ps5.cpp":
        s = section(s, "    /* Autonomous test harness input injection", "    return hw_ok || s_cmd_seen;", "")
        s = once(s, "    return hw_ok || s_cmd_seen;", "    return hw_ok;")
        s = section(s, "    static uint64_t last_flag_check = 0;", "#endif\n    return pushed;", "")
    elif name == "xc3n2_stubs_ps5.cpp":
        # GPU 心跳在同一个线程，不能把监测器一起删掉。
        s = section(s, "        char exit_path[256];", "    }\n    return nullptr;", "")
    elif name == "xc3n2_overlay_ps5.cpp":
        s = section(s, "    if (s.ctx.renderer && (now - s.last_snap_poll)", "    float toast_alpha", "")
    elif name == "xc2_live_input.cpp":
        s = section(s, "void route_record(", "class LiveInput final", "")
        s = section(s, "        route_record(out);", "\n    }", "")
        s = section(s, "    unsigned shots = 0;", "void LiveInput::live(", "};\n\n")
        # 主机没有桌面键盘前台窗口，无须处理桌面截图、输入探针和回放按键。
        s = section(s, '    static const bool off = std::getenv("XC2_NO_INPUT")',
                    "    // gamepad: play mode", """    const bool menu_blocked = nxrt::play::overlay_blocks_game();
    constexpr int kx=0, ky=0, klx=0, kly=0;
    constexpr uint64_t kb=0;
    constexpr bool mouse_moved=false;
""")
        s = section(s, "    // XC2_PAD_DEBUG:", "    // [prompts] style = auto follows", "    const auto physical=pb;\n")
        s = section(s, "// ---- replay routes", "std::shared_ptr<nxrt::hid::ManualInputSource> create_live_input(",
                    "}  // namespace\n\n")
        s = section(s, "void start_scripted_presses(", "}  // namespace xc2::input", "")
    elif name == "xc2_boot.cpp":
        s = section(s, "        xc2::input::route_set_origin();", "        nxrt::hid::set_input_source", "")
        s = section(s, "        std::fprintf(stderr,\n                     \"input: live keyboard/gamepad",
                    '    nxrt::config_set("boot", "link",', "    }\n")
        s = section(s, "    // F11 (see LiveInput)", "    // 1+2. map and register", "")
        s = section(s, "    // Debug: log the arguments of Monolith",
                    "    nxrt::hook_add_entry(g_sdk_base + 0x8e514", "")
    elif name == "xc2_probes.cpp":
        # 上游把锁定渲染尺寸放在诊断文件中，单独保留这段正常逻辑。
        start = s.index("        nxrt::hook_add_entry(main_base + 0x844120,")
        end = s.index("            // XC2_RENDER_SIZE_PIN=", start)
        core = s[start:end]
        lock = s[s.index("            if (pin_w &&", end):s.index("            // XC2_RENDER_SIZE_WATCH=", end)]
        s = s[:s.index("namespace {")] + """namespace xc2::diag {
void arm_all(uint64_t main_base) {
    if (xc2::display::lock_render_size()) {
""" + core + "            constexpr uint32_t pin_w=1280, pin_h=720;\n" + lock + """            return 0;
        }, nullptr);
    }
}
}
"""
    elif name == "fs_romfs.cpp":
        s = section(s, '            static const bool trace=nxrt::config_get_bool("ps5","bench_enabled"',
                    "            if (ms>=100) {", "")
    elif name == "api_dlss_replay.cpp":
        s = once(s, '    static const bool probe = config_get_bool("ps5", "temporal_probe", false);\n'
                    '    if (probe) xc::ps5::probe_temporal();', "")
    return s
