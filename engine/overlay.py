"""复用 XC2 上游的 HUD 绘制与纹理上传，保留 PS5 平台的手柄菜单。"""


def overlay(ps5, nx, once, section):
    ps5 = '#include "package.hpp"\n#include "home_art.hpp"\n' + ps5
    # 只移除启动浮字。保留设置页使用的 legal_notice 和两处启动日志。
    ps5 = once(ps5, "/* Rolling FPS stats & Golden Rules 4.5s boot toast */", "/* Rolling FPS stats */")
    ps5 = section(ps5, "    bool toast_started =", "    PortLegalToastState legal_notice", "")
    ps5 = section(ps5, "    void draw_boot_toast(", "    void update_scale(", "")
    ps5 = section(ps5, "    float toast_alpha =", "    const bool show_menu =", "")
    ps5 = once(ps5, "    const bool show_toast = (toast_alpha > 0.005f);\n", "")
    ps5 = once(ps5, " && !show_toast && !show_kbd", " && !show_kbd")
    ps5 = once(ps5, "    if (show_toast) s.draw_boot_toast(f, toast_alpha);\n", "")
    ps5 = once(ps5, '    const bool show_hud = (s.hud_pos > 0);',
               '    const bool show_hud = (s.hud_pos > 0) && !xc::pack::preparing.load();')
    ps5 = once(ps5, '    att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;',
               '    att.loadOp = xc::pack::preparing.load() ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;')
    ps5 = '#include "extras/nav_ribbon.h"\n#include "scene.hpp"\n' + ps5

    def part(a, b):
        i = nx.index(a)
        return nx[i:nx.index(b, i)]

    canvas = part("inline ImU32 rgba_to_imu32", "\n}\n}") + "\n}\n"
    canvas += part("void HudCanvas::rect_filled(", "struct Overlay::Impl")
    members = part("    std::mutex hud_mu;", "    std::mutex picker_mu;")
    members += """
    extras::NavRibbonPass nav_ribbon;
    RibbonSink ribbon_sink;
"""
    ps5 = once(ps5, "    s.backend_ready = true;", """    s.backend_ready = true;
    ::xc::ps5::route_available=ctx.renderer->frames_in_flight() <= 3 && s.nav_ribbon.init(*ctx.device);""")
    ps5 = once(ps5, "struct Overlay::Impl {", canvas + "struct Overlay::Impl {\n" + members)
    ps5 = once(ps5, "    if (impl_->backend_ready) ImGui_ImplVulkan_Shutdown();",
               part("    {\n        std::lock_guard<std::mutex> tlk(impl_->hud_tex_mu);",
                    "    impl_->nav_ribbon.shutdown();") +
               "    impl_->nav_ribbon.shutdown();\n    ::xc::ps5::route_available=false;\n    if (impl_->backend_ready) ImGui_ImplVulkan_Shutdown();")
    ps5 = once(ps5, "&& !show_kbd) return;", "&& !show_kbd && !s.has_hud_cb.load()) return;")
    draw = part("    s.ribbon_sink.active = false;", "    if (show_counter) s.draw_counter")
    draw = draw.replace("hud_on && !kb_on", "s.has_hud_cb.load() && !show_kbd && !show_menu")
    # 沿用上游的场景深度、逐帧槽位和目标格式。每帧先清空，避免导航关闭后残留。
    draw = draw.replace("&s.ribbon_sink", "::xc::ps5::route_available ? &s.ribbon_sink : nullptr")
    render = part("        if (s.nav_ribbon_ok &&", "        ImGui_ImplVulkan_RenderDrawData(")
    render = render.replace("s.nav_ribbon_ok", "::xc::ps5::route_available").replace("target_fmt", "f.format")
    ps5 = once(ps5, "    if (!dd || dd->TotalVtxCount == 0) return;",
               "    if (!dd || (!dd->TotalVtxCount && !s.ribbon_sink.active)) return;")
    ps5 = once(ps5, "    ImGui_ImplVulkan_RenderDrawData(dd, f.cmd);",
               render + "    if (dd->TotalVtxCount) ImGui_ImplVulkan_RenderDrawData(dd, f.cmd);")
    ps5 = once(ps5, "    ImGui::Render();", draw + "    ImGui::Render();")
    ps5 = ps5 + "\nnamespace nxrt::gfx {\n" + part("void Overlay::set_hud_callback(", "void Overlay::set_picker(") + """
// 桌面资源选择器和 PBR 编辑器依赖鼠标，不在手柄菜单中注册。
void Overlay::set_picker(PickerCallbacks) {}
void Overlay::toggle_picker() {}
bool Overlay::picker_open() const { return false; }
void Overlay::set_pbr_panel_open(bool) {}
bool Overlay::wants_cursor() const { return false; }
bool Overlay::wants_text_input() const { return keyboard_open(); }
""" + nx[nx.index("uint64_t Overlay::create_hud_texture_bc("):]
    # 上传之前预留所有权记录，分配失败时不会遗留纹理。退出加载页后再等最后一帧使用完。
    ps5 = once(ps5, "    if (!s.hud_tex_sampler) {", """    if (::xc::pack::preparing.load())
        s.hud_textures.reserve(s.hud_textures.size()+1);
    if (!s.hud_tex_sampler) {""")
    return once(ps5, "    impl_->hud_cb = std::move(fn);", """    impl_->hud_cb = std::move(fn);
    if (!impl_->hud_cb && ::xc::pack::preparing.load()) {
        const auto id=::xc::art::loading_texture.exchange(0);
        if(id && impl_->ctx.device) {
            std::lock_guard<std::mutex> tlk(impl_->hud_tex_mu);
            auto& textures=impl_->hud_textures;
            for(auto it=textures.begin();it!=textures.end();++it) {
                if(reinterpret_cast<uint64_t>(it->ds)!=id) continue;
                impl_->ctx.device->wait_idle();
                if(impl_->backend_ready) ImGui_ImplVulkan_RemoveTexture(it->ds);
                if(it->img) impl_->ctx.device->destroy_image(it->img);
                textures.erase(it);
                NXLOG_I(kTag,"released loading cover");
                break;
            }
        }
    }""")
