"""复用 XC2 上游的 HUD 绘制与纹理上传，保留 PS5 平台的手柄菜单。"""


def overlay(ps5, nx, once):
    ps5 = '#include "story_draw.hpp"\n#include "package.hpp"\n' + ps5
    ps5 = once(ps5, '    const bool show_hud = (s.hud_pos > 0);',
               '    const bool show_hud = (s.hud_pos > 0) && !xc::pack::preparing.load();')
    ps5 = once(ps5, '    att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;',
               '    att.loadOp = xc::pack::preparing.load() ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;')
    # 启动署名沿用原文字与时长，作为底部居中的一行文字，不创建右下角浮窗。
    start = ps5.index("        const float pad = 24.0f * ui_scale;", ps5.index("    void draw_boot_toast("))
    end = ps5.index("    void update_scale(", start)
    ps5 = once(ps5, ps5[start:end], """        const auto text=legal_notice.toast_text;
        const auto size=ImGui::CalcTextSize(text);
        const float x=std::max(0.f,(float(f.extent.width)-size.x)*.5f);
        const float y=std::max(0.f,float(f.extent.height)-size.y-24.f*ui_scale);
        auto* draw=ImGui::GetBackgroundDrawList();
        draw->AddText({x+ui_scale,y+ui_scale},ImGui::GetColorU32(ImVec4(0.f,0.f,0.f,alpha)),text);
        draw->AddText({x,y},ImGui::GetColorU32(ImVec4(.93f,.87f,.70f,alpha)),text);
    }

""")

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
    ps5 = once(ps5, "    ImGui::Render();", draw + """
    if (s.has_hud_cb.load() && !show_menu && !show_kbd && !xc::pack::preparing.load())
        xc::story::draw(float(f.extent.width),float(f.extent.height));
    ImGui::Render();""")
    return ps5 + "\nnamespace nxrt::gfx {\n" + part("void Overlay::set_hud_callback(", "void Overlay::set_picker(") + """
// 桌面资源选择器和 PBR 编辑器依赖鼠标，不在手柄菜单中注册。
void Overlay::set_picker(PickerCallbacks) {}
void Overlay::toggle_picker() {}
bool Overlay::picker_open() const { return false; }
void Overlay::set_pbr_panel_open(bool) {}
bool Overlay::wants_cursor() const { return false; }
bool Overlay::wants_text_input() const { return keyboard_open(); }
""" + nx[nx.index("uint64_t Overlay::create_hud_texture_bc("):]
