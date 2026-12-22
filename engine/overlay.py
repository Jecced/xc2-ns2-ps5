"""复用 XC2 上游的 HUD 绘制与纹理上传，保留 PS5 平台的手柄菜单。"""


def overlay(ps5, nx, once):
    def part(a, b):
        i = nx.index(a)
        return nx[i:nx.index(b, i)]

    canvas = part("inline ImU32 rgba_to_imu32", "\n}\n}") + "\n}\n"
    canvas += part("void HudCanvas::rect_filled(", "struct Overlay::Impl")
    members = part("    std::mutex hud_mu;", "    std::mutex picker_mu;")
    ps5 = once(ps5, "struct Overlay::Impl {", canvas + "struct Overlay::Impl {\n" + members)
    ps5 = once(ps5, "    if (impl_->backend_ready) ImGui_ImplVulkan_Shutdown();",
               part("    {\n        std::lock_guard<std::mutex> tlk(impl_->hud_tex_mu);",
                    "    impl_->nav_ribbon.shutdown();") +
               "    if (impl_->backend_ready) ImGui_ImplVulkan_Shutdown();")
    ps5 = once(ps5, "&& !show_kbd) return;", "&& !show_kbd && !s.has_hud_cb.load()) return;")
    draw = part("    if (hud_on && !kb_on) {", "    if (show_counter) s.draw_counter")
    draw = draw.replace("hud_on && !kb_on", "s.has_hud_cb.load() && !show_kbd && !show_menu")
    draw = draw.replace("&s.ribbon_sink", "nullptr")
    ps5 = once(ps5, "    ImGui::Render();", draw + "    ImGui::Render();")
    return ps5 + "\nnamespace nxrt::gfx {\n" + part("void Overlay::set_hud_callback(", "void Overlay::set_picker(") + """
// 桌面资源选择器和 PBR 编辑器依赖鼠标，不在手柄菜单中注册。
void Overlay::set_picker(PickerCallbacks) {}
void Overlay::toggle_picker() {}
bool Overlay::picker_open() const { return false; }
void Overlay::set_pbr_panel_open(bool) {}
bool Overlay::wants_cursor() const { return false; }
bool Overlay::wants_text_input() const { return keyboard_open(); }
""" + nx[nx.index("uint64_t Overlay::create_hud_texture_bc("):]
