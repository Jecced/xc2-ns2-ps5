"""让首次进场和从菜单返回使用相同的导航绘制路径。"""


def menu_probe(s, once):
    # 限定到菜单探测，避免影响真正的切队操作。每次宿主发起的独立调用都按音频桥的约定进入。
    start = s.index("bool ui_window_alive(")
    end = s.index("void update_lb_hud(", start)
    probe = s[start:end]
    probe = once(probe, """    c->x[0] = kind;
    nxrt::dispatch_call(c, g_main_base + 0x3e1300ull);  // getUiWindowId(kind)
    const uint32_t win_id = static_cast<uint32_t>(c->x[0]);""", """    // 查询、打开和关闭是三个并列的宿主调用，不能继承中断现场或上次调用的返回状态。
    const auto query = [&](uint64_t offset, uint64_t arg0, uint64_t arg1 = 0) {
        ::Ctx local = *c;
        local.x[0] = arg0;
        local.x[1] = arg1;
        local.x[30] = 0;
        local.x[31] = scratch_buf;
        nxrt::dispatch_call(&local, g_main_base + offset);
        return local.x[0];
    };
    const uint32_t win_id = static_cast<uint32_t>(query(0x3e1300ull, kind));""")
    probe = once(probe, """    c->x[0] = handle_buf;
    c->x[1] = win_id;
    nxrt::dispatch_call(c, g_main_base + 0x7891c0ull);""",
                 "    query(0x7891c0ull, handle_buf, win_id);")
    probe = once(probe, """    c->x[0] = handle_buf;
    nxrt::dispatch_call(c, g_main_base + 0x7892a0ull);""",
                 "    query(0x7892a0ull, handle_buf);")
    probe = once(probe, "bool ui_window_alive(::Ctx* c,", "bool ui_window_alive(const ::Ctx* c,")
    probe = once(probe, "    const ::Ctx saved = *c;\n    c->x[31] = scratch;\n", "")
    probe = once(probe, "    *c = saved;", """    if (!g_probe_reported) {
        NXLOG_I("nav", "menu probe completed open=%d", int(open));
        g_probe_reported = true;
    }""")
    s = s[:start] + probe + s[end:]
    anchor = "std::atomic<bool> g_game_menu_open{false};"
    s = once(s, anchor, anchor + "\nbool g_probe_reported = false;  // 仅游戏线程读写")
    return once(s, "    const bool ready = feature_on && is_cycle_state_ready(false);",
                "    else { g_probe_reported = false; }\n    const bool ready = feature_on && is_cycle_state_ready(false);")


def apply(s, once, section):
    s = '#include "detail_log.hpp"\n#include "imgui.h"\n#include "scene.hpp"\n' + s
    s = section(s, "void toggle() {", "void cycle_color() {", "")
    s = once(s, ", toggle=F3, color=Shift+F3", "")
    s = once(s, "const char* nav_key_hint = S.key_hint;", 'const char* nav_key_hint = "";')
    s = once(s, "    g_mode.store(en ? 2 : 0, std::memory_order_relaxed);",
             """    ::xc::ps5::nav_mode=nxrt::config_get_int("xc2","nav_mode",1)==2 ? 2 : 1;
    g_mode.store(en ? ::xc::ps5::nav_mode.load() : 0, std::memory_order_relaxed);""")
    s = once(s, "static_cast<unsigned long long>(main_base), en ? 2 : 0,", "static_cast<unsigned long long>(main_base), g_mode.load(),")
    # 只在导航已经启用时读取样式，改样式不能反向打开总开关。
    s = once(s, "    const int mode = g_mode.load(std::memory_order_relaxed);\n    const bool menu_open =",
             "    const int mode = g_mode.load(std::memory_order_relaxed) ? ::xc::ps5::nav_mode.load() : 0;\n    const bool menu_open =")

    s = once(s, "bool enabled() {", """void set_enabled(bool on) {
    g_mode.store(on ? ::xc::ps5::nav_mode.load() : 0, std::memory_order_relaxed);
    NXLOG_I(kTag, "guidance enabled=%d mode=%d", int(on), g_mode.load());
}

bool enabled() {""")
    s = once(s, "        if (g_mode.load(std::memory_order_relaxed) == 0) g_mode.store(2, std::memory_order_relaxed);", "")
    # 关闭时跳过建议用的地标扫描和地名读取，主目标距离及独立的传送列表不受影响。
    s = once(s, "    const bool need_lm = g_debug.load(std::memory_order_relaxed) || (!markers.empty() && markers[0].dist > 100.f);",
             "    const bool need_lm = ::xc::ps5::landmark_hint && !markers.empty() && markers[0].dist > 100.f;")
    s = once(s, "    if (!markers.empty() && markers[0].dist > 100.f && !landmarks.empty()) {",
             "    if (!landmarks.empty()) {")
    # 顶部横幅与距离下方的地标提示分开控制。独立调试条仍可读取跨区地名。
    s = once(s, "    draw_toast(c, scale);\n    if (mode <= 0) return;",
             "    if (mode <= 0) return;\n    if (::xc::ps5::nav_banner) draw_toast(c, scale);")
    s = once(s, "    if (using_custom_pin && s_vis_alpha > 0.02f) {", """    const bool show_banner = ::xc::ps5::nav_banner;
    if (using_custom_pin && s_vis_alpha > 0.02f) {""")
    s = once(s, "    } else if (markers.empty() && offmap.valid && s_vis_alpha > 0.02f) {",
             """    } else if (markers.empty() && offmap.valid && s_vis_alpha > 0.02f &&
               (show_banner || g_debug.load(std::memory_order_relaxed))) {""")
    for label in ("lbl_custom", "lbl_skip"):
        call = f"draw_cross_map_banner(c, scale, s_vis_alpha, {label},"
        s = once(s, call, "if (show_banner) " + call)
    s = once(s, "    } else if (s_vis_alpha > 0.02f && s_hint_start_ms > 0) {",
             "    } else if (show_banner && s_vis_alpha > 0.02f && s_hint_start_ms > 0) {")
    # 主目标在镜头外也要保留菱形。方向箭头放在外侧，距离文字只画一次。
    s = section(s, '    char label[48];\n    const int idy =', '\n}\n\n// Every string the overlay', """
    draw_beacon(c, ex - dx * (sz * 3.f), ey - dy_s * (sz * (dy_s > 0.f ? 6.f : 3.f)),
                scale, col, dist, dy, true, extra_line);
""")
    # 游戏镜头和渲染镜头可能在场景切换的第一帧不同步。保留有效的游戏侧投影。
    s = once(s, "    if (c.has_scene_vp) {", """    float game_vp[16];
    std::memcpy(game_vp, vp, sizeof vp);
    if (c.has_scene_vp) {""")
    s = once(s, "    if (s_vis_alpha > 0.05f) {", """    // 战斗与过场沿用淡出，首次可操作帧直接恢复目标。
    if (!hide_now || s_vis_alpha > 0.05f) {""")
    s = once(s, "            const Projected pr = project_world(vp, lifted, W, H);\n            const uint32_t col = kind_color(m.kind);", """
            Projected pr = project_world(vp, lifted, W, H);
            bool fallback = false;
            if (is_primary && !pr.on_screen && c.has_scene_vp) {
                const Projected other = project_world(game_vp, lifted, W, H);
                if (other.on_screen) { pr = other; fallback = true; }
            }
            const uint32_t col = kind_color(m.kind);""")
    s = once(s, "    const bool menu_open = xc2::party::main_menu_open();",
             """    static uint32_t last_draw_map = 0;
    static int last_draw_kind = -1;
    static int64_t next_trace_ms = 0;
    const bool menu_open = xc2::party::main_menu_open();""")
    s = once(s, "        was_hidden = menu_open;", """        was_hidden = menu_open;
        last_draw_kind = -1;""")
    s = once(s, 'NXLOG_I(kTag, "menu visibility:', 'XC_DETAIL_I(kTag, "menu visibility:')
    # 同一帧记录主目标增加的顶点，避免将寻路成功或菜单标志误当成已经绘制。
    s = once(s, "            if (pr.on_screen) {\n                draw_beacon(c, pr.sx,", """            auto* list = is_primary && ::xc::ps5::detailed_log() ? static_cast<ImDrawList*>(c.draw_list) : nullptr;
            const int before = list ? list->VtxBuffer.Size : 0;
            if (pr.on_screen) {
                draw_beacon(c, pr.sx,""")
    anchor = "                draw_edge_arrow(c, pr.sx, pr.sy, scale, col, m.dist, m.dy, lm_hint);\n            }"
    s = once(s, anchor, anchor + """
            if (list) {
                const int added = list->VtxBuffer.Size - before;
                const int kind = !added ? 0 : !pr.on_screen ? 1 : fallback ? 2 : 3;
                if (last_draw_map != map_id || last_draw_kind < 0 ||
                    (kind != last_draw_kind && cur_ms >= next_trace_ms)) {
                    const auto pos = added ? list->VtxBuffer[before].pos : ImVec2(-1.f,-1.f);
                    NXLOG_I(kTag, "primary draw: map=%u kind=%s dist=%.1f vertices=%d first_xy=%.0f,%.0f",
                            map_id, !added ? "empty" : !pr.on_screen ? "edge" :
                            fallback ? "game-camera" : "screen", m.dist, added, pos.x, pos.y);
                    last_draw_map = map_id;
                    last_draw_kind = kind;
                    next_trace_ms = cur_ms + 1000;
                }
            }""")
    return s
